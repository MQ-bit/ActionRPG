"""Ledge hang clips from the traversal pack -> the project's Manny, baked to the root UARGA_LedgeHang expects (ADR-39; headless editor `py`). Logs "[LH]".
LEDGE_HANG_SRC: the pack's RootMotion folder. Everything stays git-ignored (/Content/Parkour/). Imports and retargets in Ultimate/ are kept:
delete one to redo it. The A_LedgeHang_* clips are always baked again."""
import math
import os
import traceback

import unreal

SRC = os.environ.get("LEDGE_HANG_SRC", "")
SRC_DIR = "/Game/Parkour/LedgeHang/Ultimate"
OUT = "/Game/Parkour/LedgeHang/A_LedgeHang_"
TARGET = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
CLIPS = {
    "Grab": "Traversal_Movement_Jump_InPlace_to_Ledge_Climb_HangingIdle",
    "Idle": "Traversal_Ledge_Climb_HangingIdle",
    "ShimmyLeft": "Traversal_Ledge_Climb_Left",
    "ShimmyRight": "Traversal_Ledge_Climb_Right",
    "CornerOutLeft": "Traversal_Ledge_Climb_OutwardCorner_Left",
    "CornerOutRight": "Traversal_Ledge_Climb_OutwardCorner_Right",
    "CornerInLeft": "Traversal_Ledge_Climb_InwardCorner_Left",
    "CornerInRight": "Traversal_Ledge_Climb_InwardCorner_Right",
    "Drop": "Traversal_Ledge_Climb_Standing_To_HangingIdle_Quick",
    "ToBraced": "Traversal_Ledge_Climb_HangingIdle_To_4Limbs_Hold_Idle",
    "BracedIdle": "Traversal_Wall_Climb_4Limbs_Hold_Idle",
    "BracedClimb": "Traversal_Climb_End_toCliffTop",
}
FPS = 30
# The root's children: they carry the body when the root moves alone.
CARRIERS = ("pelvis", "ik_foot_root", "ik_hand_root", "interaction", "center_of_mass")
# The fingers end this far (cm) in front of where the braced idle has them, clear of the wall.
FINGERS_OFF_WALL = 1.5
# Degrees around the fingers: the pack's idle has its knees in the wall.
LEAN_BACK = 3.4
REACH_RATE = 1.3
# Length (s) and how far the root goes (cm: sideways, away from or into the wall, up) for the constants in ARLedgeHang.h.
EXPECTED = {
    "Idle": (None, (0, 0, 0)),
    "Grab": (None, (0, None, 85)),
    "Climb": (1.6, None),
    "Drop": (1.0, None),
    "ShimmyLeft": (1.0, (62, 0, 0)),
    "ShimmyRight": (1.0, (62, 0, 0)),
    "ReachLeft": (1.4, (124, 0, 0)),
    "ReachRight": (1.4, (124, 0, 0)),
    "CornerOutLeft": (None, (82, 81, 0)),
    "CornerOutRight": (None, (82, 81, 0)),
    "CornerInLeft": (None, (33, 35, 0)),
    "CornerInRight": (None, (33, 35, 0)),
}
TOLERANCE_CM = 2.0
TOLERANCE_S = 0.03

EAL = unreal.EditorAssetLibrary
E = unreal.AnimPoseExtensions
LOCAL = unreal.AnimPoseSpaces.LOCAL
WORLD = unreal.AnimPoseSpaces.WORLD
_handle = None
_ticks = 0


def log(message):
    unreal.log("[LH] " + str(message))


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


def retarget_clips():
    """The pack's clips on Manny as they are: Ultimate/Rtg_<name>."""
    mesh = source_mesh()
    target = unreal.load_asset(TARGET)
    rtg = retargeter(mesh, target)
    for name, clip in CLIPS.items():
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


def grip(path, time=0.0):
    """Between the middle fingers, from the root and as it is turned."""
    pose = pose_at(unreal.load_asset(path), time)
    root = E.get_bone_pose(pose, "root", WORLD)
    at = lambda bone: E.get_bone_pose(pose, bone, WORLD).translation
    return root.rotation.unrotate_vector((at("middle_03_l") + at("middle_03_r")) * 0.5 - root.translation)


def smooth(w):
    w = min(1.0, max(0.0, w))
    return w * w * (3 - 2 * w)


def always(_time):
    return 1.0


def carriers(frame):
    return [bone for bone in CARRIERS if bone in frame]


def move_root(frames, offset, weight):
    """Moves the root by offset (in its own frame) times weight(time); the body stays where it is."""
    for index, frame in enumerate(frames):
        shift = offset * weight(index / FPS)
        root = frame["root"]
        frame["root"] = unreal.Transform(root.translation + root.rotation.rotate_vector(shift), root.rotation.rotator(), root.scale3d)
        for bone in carriers(frame):
            local = frame[bone]
            frame[bone] = unreal.Transform(local.translation - shift, local.rotation.rotator(), local.scale3d)


def lean_back(frames, hands, weight):
    """Turns the body around the line of the fingers so that the knees leave the wall; the root stays upright."""
    edge_z = frames[-1]["root"].translation.z + hands.z
    for index, frame in enumerate(frames):
        half = math.radians(-LEAN_BACK * weight(index / FPS)) / 2
        pivot = unreal.Vector(0, hands.y, edge_z - frame["root"].translation.z)
        lean = unreal.Transform(unreal.Vector(0, 0, 0), unreal.Quat(math.sin(half), 0, 0, math.cos(half)).rotator())
        turn = unreal.Transform(pivot * -1.0).multiply(lean).multiply(unreal.Transform(pivot))
        for bone in carriers(frame):
            frame[bone] = frame[bone].multiply(turn)


def hold_root(frames, root):
    """Stops the root at root; the body still moves as it did."""
    for frame in frames:
        for bone in carriers(frame):
            frame[bone] = frame[bone].multiply(frame["root"]).multiply(root.inverse())
        frame["root"] = root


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


def write(role, like, frames):
    path = OUT + role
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
    check(role, clip)


def check(role, clip):
    root = lambda time: E.get_bone_pose(pose_at(clip, time), "root", WORLD).translation
    length = clip.get_play_length()
    travel = root(length) - root(0.0)
    hands = grip(clip.get_path_name())
    log("%s %.3f s, root goes (%.1f %.1f %.1f), fingers from the root (%.1f %.1f %.1f)" % (role, length, travel.x, travel.y, travel.z, hands.x, hands.y, hands.z))
    want_length, want_travel = EXPECTED[role]
    if want_length and abs(length - want_length) > TOLERANCE_S:
        log("CHECK FAIL %s is %.3f s, not %.2f" % (role, length, want_length))
    for want, got in zip(want_travel or (), (travel.x, travel.y, travel.z)):
        if want is not None and abs(abs(got) - want) > TOLERANCE_CM:
            log("CHECK FAIL %s goes %.1f, not %.0f" % (role, got, want))


def bake():
    """The hanging clips with the root where the braced idle has it, and a climb that first puts the feet on the wall."""
    braced = grip(retargeted("BracedIdle"))
    offset = grip(retargeted("Idle")) - braced
    offset = unreal.Vector(0, offset.y + FINGERS_OFF_WALL, offset.z)
    log("root moved by (%.1f %.1f %.1f)" % (offset.x, offset.y, offset.z))

    def hanging(name, weight=always, still_from=None, hands_off=unreal.Vector(0, 0, 0)):
        frames = read_frames(name)
        move_root(frames, offset + hands_off, weight)
        if still_from is not None:
            hold_root(frames[still_from:], frames[-1]["root"])
        lean_back(frames, braced, weight)
        return frames

    # In the air the body is as in the pack; it is in place when the hands are on the edge (0.7 s).
    write("Grab", "Grab", hanging("Grab", lambda time: smooth((time - 0.45) / 0.25), 21))
    # Until the hands take the edge the feet are on the top. The clip ends with the idle's body but its hands farther in: they decide.
    hands_off = grip(retargeted("Drop"), 10.0) - grip(retargeted("Idle"))
    log("the hands end (%.1f %.1f %.1f) off the idle's" % (hands_off.x, hands_off.y, hands_off.z))
    write("Drop", "Drop", hanging("Drop", lambda time: smooth((time - 0.3) / 0.35), None, unreal.Vector(0, hands_off.y, hands_off.z)))
    for name in ("Idle", "CornerOutLeft", "CornerOutRight", "CornerInLeft", "CornerInRight"):
        write(name, name, hanging(name))
    for side in ("Left", "Right"):
        step = hanging("Shimmy" + side)
        write("Shimmy" + side, "Shimmy" + side, step)
        second = hanging("Shimmy" + side)
        start_at(second, step[-1]["root"])
        write("Reach" + side, "Shimmy" + side, faster(join(step, second, 26, 2, 4), REACH_RATE))

    to_wall = read_frames("ToBraced")
    move_root(to_wall, offset, always)
    hold_root(to_wall, to_wall[0]["root"])
    lean_back(to_wall, braced, lambda time: 1.0 - smooth((time - 0.15) / 0.35))
    climb = read_frames("BracedClimb")
    start_at(climb, to_wall[0]["root"])
    write("Climb", "BracedClimb", join(to_wall, climb, 18, 0, 6))


def run():
    retarget_clips()
    bake()
    log("DONE")


def tick(_delta):
    global _ticks
    _ticks += 1
    if _ticks < 30:
        return
    unreal.unregister_slate_post_tick_callback(_handle)
    try:
        run()
    except Exception as error:
        log("FAIL %r %s" % (error, traceback.format_exc()[-1500:]))
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


_handle = unreal.register_slate_post_tick_callback(tick)
