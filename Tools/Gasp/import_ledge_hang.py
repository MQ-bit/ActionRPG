"""Ledge hang clips from the traversal pack -> the project's Manny (headless editor `py`). Logs "[LH]".
LEDGE_HANG_SRC: the pack's RootMotion folder. The clips are git-ignored (/Content/Parkour/). Existing A_LedgeHang_* clips are kept: delete one to rebuild it."""
import os
import traceback

import unreal

SRC = os.environ.get("LEDGE_HANG_SRC", "")
SRC_DIR = "/Game/Parkour/LedgeHang/Ultimate"
OUT_DIR = "/Game/Parkour/LedgeHang"
TARGET = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
CLIPS = {
    "Traversal_Movement_Jump_InPlace_to_Wall_Climb_4Limbs_Hold_Idle": "Grab",
    "Traversal_Wall_Climb_4Limbs_Hold_Idle": "Idle",
    "Traversal_Climb_End_toCliffTop": "Climb",
    "Traversal_Wall_Climb_Left_HalfDistance": "ShimmyLeft",
    "Traversal_Wall_Climb_Right_HalfDistance": "ShimmyRight",
    "Traversal_Wall_Climb_Left": "ReachLeft",
    "Traversal_Wall_Climb_Right": "ReachRight",
    "Traversal_Wall_Climb_OutwardCorner_Left": "CornerOutLeft",
    "Traversal_Wall_Climb_OutwardCorner_Right": "CornerOutRight",
    "Traversal_Wall_Climb_InwardCorner_Left": "CornerInLeft",
    "Traversal_Wall_Climb_InwardCorner_Right": "CornerInRight",
}
EAL = unreal.EditorAssetLibrary
E = unreal.AnimPoseExtensions
W = unreal.AnimPoseSpaces.WORLD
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


def source_mesh():
    if EAL.does_asset_exist(SRC_DIR + "/SKM_UnityMan"):
        return unreal.load_asset(SRC_DIR + "/SKM_UnityMan")
    # Not Character/UnityMan.fbx: its top node is not named root, so the clips' root motion would have no bone.
    mesh = next(a for a in import_fbx("T_pose", "SKM_UnityMan") if isinstance(a, unreal.SkeletalMesh))
    EAL.save_loaded_asset(mesh.get_editor_property("skeleton"), False)
    EAL.save_loaded_asset(mesh, False)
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
        EAL.save_loaded_asset(asset, False)
    return rtg


def log_poses(sequence):
    options = unreal.AnimPoseEvaluationOptions()
    frames = round(sequence.get_play_length() * 30)
    for frame in range(0, frames + 1, 2):
        pose = E.get_anim_pose_at_time(sequence, frame / 30, options)
        at = lambda bone: "(%.0f %.0f %.0f)" % tuple(getattr(E.get_bone_pose(pose, bone, W).translation, axis) for axis in "xyz")
        log("  %.3f " % (frame / 30) + " ".join("%s %s" % (bone, at(bone)) for bone in ("root", "hand_l", "hand_r", "middle_03_l", "ball_l", "ball_r")))


def run():
    mesh = source_mesh()
    target = unreal.load_asset(TARGET)
    rtg = retargeter(mesh, target)
    for clip, short in CLIPS.items():
        if EAL.does_asset_exist(OUT_DIR + "/A_LedgeHang_" + short):
            log(short + " exists, kept")
            continue
        source = next(a for a in import_fbx(clip, "Src_" + short, mesh.get_editor_property("skeleton")) if isinstance(a, unreal.AnimSequence))
        EAL.save_loaded_asset(source, False)
        unreal.IKRetargetBatchOperation.duplicate_and_retarget([EAL.find_asset_data(source.get_path_name())], mesh, target, rtg,
            source.get_name(), "A_LedgeHang_" + short, "", "", OUT_DIR, False, False, True)
        out = unreal.load_asset(OUT_DIR + "/A_LedgeHang_" + short)
        out.set_editor_property("enable_root_motion", True)
        log("%s %.3f s root motion %s saved %s" % (out.get_path_name(), out.get_play_length(), out.get_editor_property("enable_root_motion"),
                                                   EAL.save_loaded_asset(out, False)))
        if short != "Idle":
            log_poses(out)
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
