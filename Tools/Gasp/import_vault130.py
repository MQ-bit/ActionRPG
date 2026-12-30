"""The traversal pack's 130 cm fence vault as a GASP traversal move of the player: clip, mirrored twin, montages, pose search database and the
rows in the player's chooser table (ADR-46; headless editor `py`, editor closed). Logs "[V130]", ends with "ALL DONE".
VAULT130_FBX: the pack's RootMotion/Traversal_Fence_130cm_JumpOver_FromRunToRun.fbx. Run import_ledge_hang.py first (it imports the pack's
skeleton and retargeter). Everything it writes is git-ignored. An existing clip is kept: delete both A_Vault130_Run* to redo them. Safe to run again."""
import os
import traceback

import unreal as u

FBX = os.environ.get("VAULT130_FBX", "")
# Read here: the editor drops __file__ before the tick callback runs.
ATTACH_TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bake_traversal_attach.py")
OUT = "/Game/Parkour/Vault130"
PACK = "/Game/Parkour/LedgeHang/Ultimate/"
GASP = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Animations/"
HURDLE = GASP + "Traversal/Hurdle/AM_M_Neutral_Traversal_Hurdle_1_0_run_F_Lfoot"
DATABASE = GASP + "MotionMatchingData/Databases/PSD_Traversal"
MIRROR_TABLE = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Rigs/MDT_UEFN_Mannequin"
CHOOSER = "/Game/GASP_Manny/Player/Blueprints/Character/CHT_Traversal_Player"
BODY = "/Game/Survival_Character/Meshes/SK_Survival_Character"

# Seconds of the clip: the right foot leaves the ground at 0.43, the left foot and hand are on the wall at 0.50, the hand leaves at 0.87, landing at 1.07.
START_UNTIL = 0.30
WARP_WINDOWS = {"FrontLedge": (0.0, 0.50), "BackFloor": (0.70, 1.07)}
LEAVE_FROM = 1.17
HEIGHTS = (125.0, 145.0)
# From here (cm) up to those heights anything slower than a run takes the standing hurdle: GASP's walking one for the right foot drags its left leg through a wall of 103 cm and up.
SLOW_FROM = 100.0
# The run clip starts at this speed (cm/s) like GASP's run hurdles; below it the standing hurdle plays.
RUN_SPEED = 250.0
# The wall's front top edge in the clip (cm): the left foot's ball stands on its face at y 115, the resting wrist is at z 131. estimate_attach
# cannot see it: it takes the root's highest point for the top, and this clip's root stays 43 cm below it.
EDGE = (0.0, 121.0, 127.0)
# How far the right thigh is raised: the pack's fence is thinner, on a 40 cm wall the knee went 9 cm into the edge.
KNEE_DEGREES = 38.0

# Bones that keep their place in the world when the root is moved, and the two that go with the root (foot placement takes ik_foot_root for the ground).
KEPT = ("pelvis", "ik_foot_l", "ik_foot_r", "ik_hand_gun", "interaction", "center_of_mass")
WITH_ROOT = ("ik_foot_root", "ik_hand_root")

EAL = u.EditorAssetLibrary
AL = u.AnimationLibrary
LIB = u.ARAnimAssetLibrary
FLOAT = u.RawCurveTrackTypes.RCT_FLOAT
TOOLS = u.AssetToolsHelpers.get_asset_tools()
_handle, _ticks = None, 0


def log(m):
    for line in str(m).split("\n"):
        u.log("[V130] " + line)


def need(ok, what):
    if not ok:
        raise RuntimeError("failed: " + what)
    return ok


def save(asset):
    need(EAL.save_loaded_asset(asset, False), "save " + asset.get_name())


def path(name):
    return OUT + "/" + name


def fresh_copy(source, name):
    if EAL.does_asset_exist(path(name)):
        return u.load_asset(path(name))
    return need(EAL.duplicate_asset(source, path(name)), "copy " + source)


def build_clip():
    if EAL.does_asset_exist(path("A_Vault130_Run")):
        return u.load_asset(path("A_Vault130_Run"))
    need(os.path.isfile(FBX), "VAULT130_FBX is not a file: %r" % FBX)
    pipeline = u.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property("import_materials", False)
    common = pipeline.common_skeletal_meshes_and_animations_properties
    mesh = u.load_asset(PACK + "SKM_UnityMan")
    common.set_editor_property("skeleton", mesh.get_editor_property("skeleton"))
    common.set_editor_property("import_only_animations", True)
    task = u.AssetImportTask()
    for key, value in (("filename", FBX), ("destination_path", OUT), ("destination_name", "Raw_Vault130"), ("automated", True), ("save", False),
                       ("replace_existing", True), ("options", pipeline)):
        task.set_editor_property(key, value)
    TOOLS.import_asset_tasks([task])
    raw = next(a for a in (u.load_asset(str(p)) for p in task.get_editor_property("imported_object_paths")) if isinstance(a, u.AnimSequence))
    save(raw)
    u.IKRetargetBatchOperation.duplicate_and_retarget([EAL.find_asset_data(raw.get_path_name())], mesh, u.load_asset(BODY),
        u.load_asset(PACK + "RTG_UnityMan_To_Manny"), raw.get_name(), "A_Vault130_Run", "", "", OUT, False, False, True)
    clip = need(u.load_asset(path("A_Vault130_Run")), "retargeted clip")
    clip.set_editor_property("enable_root_motion", True)
    log("clip %.3f s on %s" % (clip.get_play_length(), clip.get_editor_property("skeleton").get_name()))
    straighten_root(clip)
    bake_attach(clip)
    return clip


def smooth(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3.0 - 2.0 * x)


def root_height(time, now):
    """GASP's clips carry the root over the top of the obstacle. Lower than that, foot placement takes the top for raised ground and lifts the body."""
    over = EDGE[2] * smooth((time - 0.40) / 0.36) * (1.0 - smooth((time - 0.82) / 0.25))
    return max(now, over)


def knee_angle(time):
    return KNEE_DEGREES * smooth((time - 0.42) / 0.20) * (1.0 - smooth((time - 0.66) / 0.18))


def straighten_root(clip):
    """The root swings 33 cm to the side with the body and back; the capsule and the camera should go straight. The body stays where it was."""
    count = AL.get_num_frames(clip)
    keys = {}
    still = u.Transform()
    for frame in range(count + 1):
        time = min(frame * clip.get_play_length() / count, clip.get_play_length())
        pose = u.AnimPoseExtensions.get_anim_pose_at_time(clip, time, u.AnimPoseEvaluationOptions())
        world = {b: u.AnimPoseExtensions.get_bone_pose(pose, b, u.AnimPoseSpaces.WORLD) for b in ("root", "thigh_r", "calf_r", "foot_r") + KEPT}
        root, thigh = world["root"], world["thigh_r"]
        moved = u.Transform(u.Vector(0, root.translation.y, root_height(time, root.translation.z)), root.rotation.rotator(), root.scale3d)
        # Turned about the clip's sideways axis (x), at the hip.
        turned = u.Transform(u.Vector(0, 0, 0), thigh.rotation.rotator(), thigh.scale3d).multiply(u.Transform(u.Vector(0, 0, 0), u.Rotator(-knee_angle(time), 0, 0), u.Vector(1, 1, 1)))
        turned.translation = thigh.translation
        after = lambda bone: world[bone].multiply(thigh.inverse()).multiply(turned)
        world["ik_foot_r"] = after("foot_r")
        keys.setdefault("root", []).append(moved)
        for bone in KEPT:
            keys.setdefault(bone, []).append(world[bone].multiply(moved.inverse()))
        for bone in WITH_ROOT:
            keys.setdefault(bone, []).append(still)
        keys.setdefault("thigh_r", []).append(turned.multiply(world["pelvis"].inverse()))
    tracks = [str(t) for t in AL.get_animation_track_names(clip)]
    clip.controller.open_bracket("straighten root")
    for bone, values in keys.items():
        if bone not in tracks:
            clip.controller.add_bone_curve(bone)
        need(clip.controller.set_bone_track_keys(bone, [k.translation for k in values], [k.rotation for k in values], [k.scale3d for k in values]), "keys of " + bone)
    clip.controller.close_bracket()


def bake_attach(clip):
    """The project's own tool (ADR-32), without the part that starts it by itself and quits the editor."""
    source = open(ATTACH_TOOL, encoding="utf-8").read().rsplit("\nimport unreal\n_handle", 1)[0]
    space = {"__file__": ATTACH_TOOL, "__name__": "bake_traversal_attach"}
    exec(compile(source, ATTACH_TOOL, "exec"), space)
    space["estimate_attach"] = lambda frames, fps: {"location": EDGE, "source": "measured by hand", "contact": [0.5, 0.83]}
    space["bake"](clip.get_path_name(), False, True)
    samples = []
    count = AL.get_num_frames(clip)
    for frame in range(count + 1):
        time = min(frame * clip.get_play_length() / count, clip.get_play_length())
        pose = u.AnimPoseExtensions.get_anim_pose_at_time(clip, time, u.AnimPoseEvaluationOptions())
        at = lambda bone: u.AnimPoseExtensions.get_bone_pose(pose, bone, u.AnimPoseSpaces.WORLD).translation
        samples.append((time, at("root").y - at("attach").y))
    curves = {"Distance_From_Ledge": samples}
    for name in ("DisablePelvisAdjustment", "DisableLeftFootIK", "DisableRightFootIK"):
        curves[name] = [(0.0, 1.0)]
    present = [str(c) for c in AL.get_animation_curve_names(clip, FLOAT)]
    for name, keys in curves.items():
        if name in present:
            AL.remove_curve(clip, name)
        AL.add_curve(clip, name, FLOAT, False)
        AL.add_float_curve_keys(clip, name, [k[0] for k in keys], [k[1] for k in keys])
    save(clip)


def build_mirror(clip):
    """The same vault off the other foot, like the Lfoot and Rfoot pairs of GASP."""
    if EAL.does_asset_exist(path("A_Vault130_Run_Mirror")):
        return u.load_asset(path("A_Vault130_Run_Mirror"))
    mirror = need(EAL.duplicate_asset(clip.get_path_name(), path("A_Vault130_Run_Mirror")), "copy for the mirror")
    table = u.load_asset(MIRROR_TABLE)
    modifier = u.new_object(u.MirrorModifier, mirror)
    modifier.set_editor_property("mirror_data_table", table)
    modifier.on_apply(mirror)
    # The ledge point and its direction are the same for both.
    bake_attach(mirror)
    worst = {}
    for time in [i / 10.0 for i in range(18)]:
        a, b = (u.AnimPoseExtensions.get_anim_pose_at_time(c, time, u.AnimPoseEvaluationOptions()) for c in (clip, mirror))
        at = lambda pose, bone: u.AnimPoseExtensions.get_bone_pose(pose, bone, u.AnimPoseSpaces.WORLD)
        for one, other in (("root", "root"), ("pelvis", "pelvis"), ("head", "head"), ("attach", "attach"), ("ball_l", "ball_r"), ("ball_r", "ball_l"), ("hand_l", "hand_r"), ("hand_r", "hand_l"),
                           ("calf_l", "calf_r"), ("ik_foot_l", "ik_foot_r"), ("ik_foot_r", "ik_foot_l"), ("ik_foot_root", "ik_foot_root")):
            p, q = at(a, one).translation, at(b, other).translation
            worst[one] = max(worst.get(one, 0.0), (u.Vector(-p.x, p.y, p.z) - q).length())
        for bone in ("root", "attach"):
            turn = u.MathLibrary.normalized_delta_rotator(at(a, bone).rotation.rotator(), at(b, bone).rotation.rotator())
            worst[bone + " turn"] = max(worst.get(bone + " turn", 0.0), abs(turn.yaw), abs(turn.pitch), abs(turn.roll))
    log("mirror error (cm, degrees): " + ", ".join("%s %.2f" % w for w in worst.items()))
    return mirror


def build_montage(clip, name):
    montage = fresh_copy(HURDLE, name)
    length = clip.get_play_length()
    need(LIB.set_montage_segments(montage, [clip], [0.0], [length]), "montage segment")
    states = []
    for event in AL.get_animation_notify_events(montage):
        state = event.get_editor_property("notify_state_class")
        kind = state.get_class().get_name()
        if kind == "AnimNotifyState_PoseSearchBranchIn":
            states.append((state, 0.0, START_UNTIL))
        elif kind == "AnimNotifyState_MotionWarping":
            states.append((state,) + WARP_WINDOWS[str(state.get_editor_property("root_motion_modifier").get_editor_property("warp_target_name"))])
        else:
            states.append((state, LEAVE_FROM, length))
    tracks = [str(t) for t in AL.get_animation_notify_track_names(montage)]
    for track in tracks:
        AL.remove_animation_notify_events_by_track(montage, track)
    for state, start, end in states:
        AL.add_animation_notify_state_event_object(montage, start, end - start, state, tracks[0])
    return montage


def build_database(montages):
    source = u.load_asset(DATABASE)
    database = fresh_copy(DATABASE, "PSD_Vault130")
    norm = path("PSN_Vault130")
    if not EAL.does_asset_exist(norm):
        factory = u.DataAssetFactory()
        factory.set_editor_property("data_asset_class", u.PoseSearchNormalizationSet)
        TOOLS.create_asset("PSN_Vault130", OUT, u.PoseSearchNormalizationSet, factory)
    norm = u.load_asset(norm)
    # One clip alone has no spread to scale the costs by: share the scale of the clips it stands beside.
    norm.set_editor_property("databases", [source, database])
    save(norm)
    database.set_editor_property("normalization_set", norm)
    for montage in montages:
        for event in AL.get_animation_notify_events(montage):
            state = event.get_editor_property("notify_state_class")
            if state.get_class().get_name() == "AnimNotifyState_PoseSearchBranchIn":
                state.set_editor_property("database", database)
        save(montage)
    need(LIB.set_pose_search_animations(database, montages, [0.0] * len(montages), [START_UNTIL] * len(montages)), "database rows")
    save(database)


def add_chooser_rows(montages):
    """Adds rows for the walls that had no hurdle before, and gives the walking hurdle's higher walls to the standing one."""
    table = need(u.load_asset(CHOOSER), "load " + CHOOSER)
    api = u.ChooserTableEditorLibrary
    hurdles = next(t for t in api.get_nested_choosers(table) if t.get_name() == "Hurdles")
    rows_of = lambda name: [r for r in range(api.get_num_rows(hurdles)) if name in api.get_row_result_property(hurdles, r, "Asset")]
    for montage in montages:
        rows = rows_of("/%s." % montage.get_name())
        row = rows[0] if rows else api.duplicate_rows(hurdles, rows_of("Hurdle_1_0_run_F_Lfoot")[:1])
        need(api.set_row_result_property(hurdles, row, "Asset", montage.get_path_name()), "row result")
        need(LIB.set_chooser_float_range(table, "Hurdles", 1, row, *HEIGHTS), "row height")
    is_slow = lambda row: "Max=%f" % RUN_SPEED in api.get_cell_value(hurdles, 2, row)
    standing = rows_of("Hurdle_1_0_stand_F_V2_")
    if not any(is_slow(row) for row in standing):
        for source in reversed(standing):
            row = api.duplicate_rows(hurdles, [source])
            need(LIB.set_chooser_float_range(table, "Hurdles", 2, row, 0.0, RUN_SPEED), "slow rows")
    for row in rows_of("Hurdle_1_0_stand_F_V2_"):
        need(LIB.set_chooser_float_range(table, "Hurdles", 1, row, *((SLOW_FROM, HEIGHTS[1]) if is_slow(row) else (0.0, SLOW_FROM))), "standing rows")
    for row in rows_of("Hurdle_1_0_walk_F_Lfoot") + rows_of("Hurdle_1_0_walk_F_Rfoot"):
        need(LIB.set_chooser_float_range(table, "Hurdles", 1, row, 0.0, SLOW_FROM), "walking rows")
    for row in range(api.get_num_rows(hurdles)):
        log("row %d: %s <- %s" % (row, api.get_row_result_property(hurdles, row, "Asset").split(".")[-1], " ; ".join(api.get_cell_value(hurdles, c, row) for c in range(3))))
    save(table)


def run():
    clip = build_clip()
    montages = [build_montage(clip, "AM_Vault130_Run"), build_montage(build_mirror(clip), "AM_Vault130_Run_Mirror")]
    build_database(montages)
    add_chooser_rows(montages)
    log("ALL DONE")


def tick(_delta):
    global _ticks
    _ticks += 1
    if _ticks < 30:
        return
    u.unregister_slate_post_tick_callback(_handle)
    try:
        run()
    except Exception:
        log("FAIL " + traceback.format_exc()[-1800:])
    u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


_handle = u.register_slate_post_tick_callback(tick)
