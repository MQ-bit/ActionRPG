"""Clips of the traversal pack on the project's Manny, and the tools to cut, mix and write them. For the import_*.py scripts beside it.
LEDGE_HANG_SRC: the pack's RootMotion folder. Imports and retargets in Ultimate/ are kept: delete one to redo it. All of it is git-ignored (/Content/Parkour/)."""
import os
import traceback

import unreal

SRC = os.environ.get("LEDGE_HANG_SRC", "")
SRC_DIR = "/Game/Parkour/LedgeHang/Ultimate"
TARGET = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
MIRROR_TABLE = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Rigs/MDT_UEFN_Mannequin"
FPS = 30
# The root's children: they carry the body when the root moves alone.
CARRIERS = ("pelvis", "ik_foot_root", "ik_hand_root", "interaction", "center_of_mass")

EAL = unreal.EditorAssetLibrary
E = unreal.AnimPoseExtensions
LOCAL = unreal.AnimPoseSpaces.LOCAL
WORLD = unreal.AnimPoseSpaces.WORLD
_handle = None
_run = None
_tag = "PACK"
_ticks = 0


def log(message):
    unreal.log("[%s] %s" % (_tag, message))


def import_fbx(name, dest_name, skeleton=None):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    if skeleton:
        common = pipeline.common_skeletal_meshes_and_animations_properties
        common.set_editor_property("skeleton", skeleton)
        common.set_editor_property("import_only_animations", True)
    task = unreal.AssetImportTask()
    for key, value in (("filename", os.path.join(SRC, name + ".fbx")), ("destination_path", SRC_DIR), ("destination_name", dest_name),
                       ("automated", True), ("save", False), ("replace_existing", True), ("options", pipeline)):
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return [unreal.load_asset(str(path)) for path in task.get_editor_property("imported_object_paths")]


def create(name, asset_class, factory):
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, SRC_DIR, asset_class, factory)


def save(asset):
    if not EAL.save_loaded_asset(asset, False):
        raise RuntimeError("could not save " + asset.get_path_name())


def source_mesh():
    if EAL.does_asset_exist(SRC_DIR + "/SKM_UnityMan"):
        return unreal.load_asset(SRC_DIR + "/SKM_UnityMan")
    # Not Character/UnityMan.fbx: its top node is not named root, so the clips' root motion would have no bone.
    mesh = next(a for a in import_fbx("T_pose", "SKM_UnityMan") if isinstance(a, unreal.SkeletalMesh))
    save(mesh.get_editor_property("skeleton"))
    save(mesh)
    return mesh


def retargeter(mesh, target):
    if EAL.does_asset_exist(SRC_DIR + "/RTG_UnityMan_To_Manny"):
        return unreal.load_asset(SRC_DIR + "/RTG_UnityMan_To_Manny")
    rigs = [create(name, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory()) for name in ("IK_UnityMan", "IK_Manny_FromUnityMan")]
    rtg = create("RTG_UnityMan_To_Manny", unreal.IKRetargeter, unreal.IKRetargetFactory())
    unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(mesh, target, rigs[0], rigs[1], rtg)
    controller = unreal.IKRetargeterController.get_controller(rtg)
    root_op = controller.get_op_controller(controller.get_index_of_op_by_name("Root Motion"))
    settings = root_op.get_settings()
    # The clips' root already travels with the body, up the wall included; snapping it to the ground would lose the climb.
    settings.set_editor_property("root_motion_source", unreal.RootMotionSource.COPY_FROM_SOURCE_ROOT)
    settings.set_editor_property("root_height_source", unreal.RootMotionHeightSource.COPY_HEIGHT_FROM_SOURCE)
    root_op.set_settings(settings)
    for asset in rigs + [rtg]:
        save(asset)
    return rtg


def retarget_clips(clips):
    """{name: clip of the pack} on Manny as they are: Ultimate/Rtg_<name>."""
    mesh = source_mesh()
    target = unreal.load_asset(TARGET)
    rtg = retargeter(mesh, target)
    for name, clip in clips.items():
        if EAL.does_asset_exist(retargeted(name)):
            continue
        source = next(a for a in import_fbx(clip, "Raw_" + name, mesh.get_editor_property("skeleton")) if isinstance(a, unreal.AnimSequence))
        save(source)
        unreal.IKRetargetBatchOperation.duplicate_and_retarget([EAL.find_asset_data(source.get_path_name())], mesh, target, rtg,
            source.get_name(), "Rtg_" + name, "", "", SRC_DIR, False, False, True)
        save(unreal.load_asset(retargeted(name)))
        log("retargeted " + name)


def retargeted(name):
    return SRC_DIR + "/Rtg_" + name


def pose_at(sequence, time):
    return E.get_anim_pose_at_time(sequence, min(time, sequence.get_play_length()), unreal.AnimPoseEvaluationOptions())


def read_frames(name):
    """Every frame of a retargeted clip as {bone: local transform}."""
    sequence = unreal.load_asset(retargeted(name))
    frames = []
    for frame in range(round(sequence.get_play_length() * FPS) + 1):
        pose = pose_at(sequence, frame / FPS)
        frames.append({str(bone): E.get_bone_pose(pose, bone, LOCAL) for bone in E.get_bone_names(pose)})
    return frames


def smooth(w):
    w = min(1.0, max(0.0, w))
    return w * w * (3 - 2 * w)


def carriers(frame):
    return [bone for bone in CARRIERS if bone in frame]


def put_root(frame, root):
    """Moves the root alone; the body stays where it is."""
    for bone in carriers(frame):
        frame[bone] = frame[bone].multiply(frame["root"]).multiply(root.inverse())
    frame["root"] = root


def hold_root(frames, root):
    """Stops the root at root; the body still moves as it did."""
    for frame in frames:
        put_root(frame, root)


def start_at(frames, root):
    """Moves a clip as a whole so that it starts at root."""
    shift = frames[0]["root"].inverse().multiply(root)
    for frame in frames:
        frame["root"] = frame["root"].multiply(shift)


def mix(a, b, weight):
    return {bone: unreal.MathLibrary.t_lerp(a[bone], b[bone], weight, unreal.LerpInterpolationMode.QUAT_INTERP) for bone in a}


def join(first, second, at, skip, blend):
    """first up to frame at, then second from its frame skip on, mixed over blend frames."""
    out = first[:at]
    for index, frame in enumerate(second[skip:]):
        weight = smooth(index / blend)
        out.append(mix(first[at + index], frame, weight) if weight < 1 else frame)
    return out


def faster(frames, rate):
    count = round((len(frames) - 1) / rate)
    out = []
    for index in range(count + 1):
        at = index * (len(frames) - 1) / count
        before = min(int(at), len(frames) - 2)
        out.append(mix(frames[before], frames[before + 1], at - before))
    return out


def write(path, like, frames):
    """Writes frames to the clip at path (made from the retargeted clip like when it is new) with root motion on, and returns it."""
    if not EAL.does_asset_exist(path) and not EAL.duplicate_asset(retargeted(like), path):
        raise RuntimeError("could not create " + path)
    clip = unreal.load_asset(path)
    controller = clip.controller
    controller.open_bracket("bake")
    controller.set_frame_rate(unreal.FrameRate(FPS, 1))
    controller.set_number_of_frames(unreal.FrameNumber(len(frames) - 1))
    tracks = [str(bone) for bone in unreal.AnimationLibrary.get_animation_track_names(clip)]
    for bone in frames[0]:
        if bone not in tracks:
            controller.add_bone_curve(bone)
        keys = [frame[bone] for frame in frames]
        controller.set_bone_track_keys(bone, [k.translation for k in keys], [k.rotation for k in keys], [k.scale3d for k in keys])
    controller.close_bracket()
    clip.set_editor_property("enable_root_motion", True)
    save(clip)
    return clip


def write_mirror(path):
    """The clip at path with left and right swapped: <path>_Mirror."""
    if EAL.does_asset_exist(path + "_Mirror"):
        EAL.delete_asset(path + "_Mirror")
    mirror = EAL.duplicate_asset(path, path + "_Mirror")
    modifier = unreal.new_object(unreal.MirrorModifier, mirror)
    modifier.set_editor_property("mirror_data_table", unreal.load_asset(MIRROR_TABLE))
    modifier.on_apply(mirror)
    save(mirror)
    return mirror


def tick(_delta):
    global _ticks
    _ticks += 1
    if _ticks < 30:
        return
    unreal.unregister_slate_post_tick_callback(_handle)
    try:
        _run()
    except Exception as error:
        log("FAIL %r %s" % (error, traceback.format_exc()[-1500:]))
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


def start(tag, run):
    """Runs run once the editor is up, logs with [tag], and closes the editor."""
    global _handle, _run, _tag
    _tag, _run = tag, run
    _handle = unreal.register_slate_post_tick_callback(tick)
