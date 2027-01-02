"""Records the game's camera frame by frame while the player goes through view_cases.py (headless editor, PIE on L_Parkour).

Run: Tools/FirstPerson/run_view_check.ps1 (editor must be closed). For looking closer: FPV_ONLY=<names, separated by ;> runs only those,
FPV_FILM=<n> saves what the camera sees every nth frame, FPV_MOTION=<0 to 1> sets ar.FirstPerson.Motion, FPV_THIRD=1 records the third-person view for comparison, FPV_TRIAL=1 adds the moves of the trial player.
"""
import builtins, json, os, sys, traceback
import unreal as u

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from view_cases import CASES, TRIAL

OUT = os.environ["FPV_OUT"]
PART, PARTS = (int(number) for number in os.environ.get("FPV_PART", "0/1").split("/"))
ONLY = [name for name in os.environ.get("FPV_ONLY", "").split(";") if name]
FILM = int(os.environ.get("FPV_FILM", "0"))
THIRD = os.environ.get("FPV_THIRD") == "1"
MOTION = os.environ.get("FPV_MOTION", "")
BASE_Z, LANE_GAP, WARM_UP = 3000.0, 1000.0, 30
# Past the corners of the near plane (3 cm) at the widest view.
NEAR_RADIUS = 5.0
BONES = ["head", "neck_01", "spine_05", "clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "hand_l", "hand_r"]
ALL = CASES + (TRIAL if os.environ.get("FPV_TRIAL") == "1" else [])
CASES = [case for case in ALL if not ONLY or case["name"] in ONLY][PART::PARTS]
S = {"state": "load", "ticks": 0, "run": 0, "frame": 0, "records": [], "time": -1.0}


def log(message):
    u.log("[FPV] " + message)


def finish(message):
    with open(OUT + ".json", "w") as file:
        json.dump(S["records"], file, separators=(",", ":"))
    log(message)
    u.unregister_slate_post_tick_callback(builtins.FPV_TICK)
    u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


def xyz(vector):
    return [round(vector.x, 2), round(vector.y, 2), round(vector.z, 2)]


def block(y, x0, depth, z0, z1, side0=-300.0, side1=300.0):
    actor = u.EditorLevelLibrary.spawn_actor_from_class(u.StaticMeshActor, u.Vector(x0 + depth / 2, y + (side0 + side1) / 2, BASE_Z + (z0 + z1) / 2))
    actor.static_mesh_component.set_static_mesh(u.load_asset("/Engine/BasicShapes/Cube"))
    actor.set_actor_scale3d(u.Vector(depth / 100, (side1 - side0) / 100, (z1 - z0) / 100))
    return actor.static_mesh_component


def narrow_path(y, kind, points):
    at = [u.Vector(x, y + side, BASE_Z + z) for x, side, z in points]
    path = u.EditorLevelLibrary.spawn_actor_from_class(u.ARNarrowPath, at[0])
    path.get_component_by_class(u.SplineComponent).set_spline_points(at, u.SplineCoordinateSpace.WORLD)
    path.set_editor_property("kind", getattr(u.ARNarrowPathKind, kind))
    # A change runs OnConstruction, which puts the zones at the new ends.
    path.set_editor_property("wall_on_right", False)
    path.set_editor_property("wall_on_right", True)


def place(world):
    for index, case in enumerate(CASES):
        y = LANE_GAP * index
        block(y, -4000, 10000, -50, 0)
        for shape in case["blocks"]:
            block(y, *shape)
        for top in case["holds"]:
            strip = block(y, case["blocks"][0][0] - 8, 8, top - 12, top)
            strip.set_editor_property("component_tags", ["LedgeHold"])
            strip.set_collision_profile_name("IgnoreOnlyPawn")
        for right, top in case["climb_holds"]:
            hold = block(y, case["blocks"][0][0] - 14, 14, top - 8, top, right - 20, right + 20)
            hold.set_editor_property("component_tags", ["ClimbHold"])
            hold.set_collision_profile_name("IgnoreOnlyPawn")
        for front, top in case["bars"]:
            bar = block(y, front - 3, 6, top - 3, top + 3, -150.0, 150.0)
            bar.set_editor_property("component_tags", ["SwingBar"])
            bar.set_editor_property("use_default_collision", False)
            bar.set_collision_enabled(u.CollisionEnabled.QUERY_ONLY)
            bar.set_collision_response_to_all_channels(u.CollisionResponseType.ECR_IGNORE)
        if case["path"]:
            narrow_path(y, *case["path"])
    if FILM:
        capture = u.EditorLevelLibrary.spawn_actor_from_class(u.SceneCapture2D, u.Vector(0, 0, BASE_Z)).get_component_by_class(u.SceneCaptureComponent2D)
        for name, value in (("capture_every_frame", False), ("capture_on_movement", False), ("always_persist_rendering_state", True),
                            ("override_custom_near_clipping_plane", True), ("custom_near_clipping_plane", 3.0), ("capture_source", u.SceneCaptureSource.SCS_FINAL_COLOR_LDR),
                            ("texture_target", u.RenderingLibrary.create_render_target2d(world, 640, 360, u.TextureRenderTargetFormat.RTF_RGBA8))):
            capture.set_editor_property(name, value)
    mode = os.environ.get("MREG_GAMEMODE", "")
    if mode:
        world.get_world_settings().set_editor_property("default_game_mode", u.load_class(None, mode))


def finger_bend(mesh):
    """The most any finger is bent at its root, off the line from the wrist (deg)."""
    at, most = mesh.get_socket_location, 0.0
    for side in "lr":
        for finger in ("index", "middle", "ring", "pinky"):
            wrist, root, joint = at("hand_" + side), at("%s_01_%s" % (finger, side)), at("%s_02_%s" % (finger, side))
            most = max(most, u.MathLibrary.deg_acos((root - wrist).normal().dot((joint - root).normal())))
    return round(most, 1)


def thumb_off(mesh, side):
    """How far the thumb stands off the first finger at its root (deg)."""
    at = lambda bone: mesh.get_socket_location("%s_%s" % (bone, side))
    return round(u.MathLibrary.deg_acos((at("thumb_02") - at("thumb_01")).normal().dot((at("index_02") - at("index_01")).normal())), 1)


def film(world, case, frame, manager):
    camera = u.GameplayStatics.get_actor_of_class(world, u.SceneCapture2D)
    capture = camera.get_component_by_class(u.SceneCaptureComponent2D)
    capture.set_editor_property("fov_angle", manager.get_fov_angle())
    camera.set_actor_location_and_rotation(manager.get_camera_location(), manager.get_camera_rotation(), False, True)
    capture.capture_scene()
    u.RenderingLibrary.export_render_target(world, capture.texture_target, OUT + "_film", "%s_%03d.png" % (case["name"].replace(" ", "_"), frame))


def start(world, case, player, controller, command):
    y = LANE_GAP * S["run"]
    half = player.capsule_component.get_scaled_capsule_half_height()
    player.get_movement_component().stop_movement_immediately()
    player.set_actor_location(u.Vector(case["at"], y, BASE_Z + case["height"] + half + 2), False, True)
    player.set_actor_rotation(u.Rotator(0, 0, case["view"][1]), False)
    controller.set_control_rotation(u.Rotator(0, case["view"][0], case["view"][1]))


def step(world):
    player = u.GameplayStatics.get_player_pawn(world, 0)
    now = u.GameplayStatics.get_time_seconds(world)
    if not player or now == S["time"]:
        return
    S["time"] = now
    case, frame, controller = CASES[S["run"]], S["frame"] - WARM_UP, player.get_controller()
    command = lambda text: u.SystemLibrary.execute_console_command(world, text, controller)
    if S["frame"] == 0:
        if S["run"] == 0:
            log("player %s, %s" % (player.get_class().get_name(), player.mesh.get_editor_property("visibility_based_anim_tick_option")))
            player.mesh.set_editor_property("visibility_based_anim_tick_option", u.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            command("ar.FirstPerson %d" % (0 if THIRD else 1))
            if MOTION:
                command("ar.FirstPerson.Motion " + MOTION)
        S.update(frames=[], done=set())
    S["frame"] += 1
    if frame < 0:
        if S["frame"] in (1, 10):
            start(world, case, player, controller, command)
        return
    time, feet = frame / 60.0, player.get_actor_location().z - player.capsule_component.get_scaled_capsule_half_height()
    place_x = player.get_actor_location().x
    manager, mesh = u.GameplayStatics.get_player_camera_manager(world, 0), player.mesh
    camera, montage = manager.get_camera_location(), mesh.get_anim_instance().get_current_active_montage()
    view, control = manager.get_camera_rotation(), controller.get_control_rotation()
    touched = u.SystemLibrary.sphere_overlap_components(world, camera, NEAR_RADIUS, [u.ObjectTypeQuery.OBJECT_TYPE_QUERY1, u.ObjectTypeQuery.OBJECT_TYPE_QUERY2], None, [player])
    # Flat and level: how close a wall is in front of the face, wherever the player looks.
    ahead = u.SystemLibrary.line_trace_single(world, camera, camera + player.get_actor_forward_vector() * 200.0, u.TraceTypeQuery.TRACE_TYPE_QUERY2, False, [player], u.DrawDebugTrace.NONE, True)
    hands = [controller.project_world_location_to_screen(mesh.get_socket_location(bone), False) for bone in ("hand_l", "hand_r", "middle_03_l", "middle_03_r")]
    size = controller.get_viewport_size()
    S["frames"].append({
        "cam": xyz(camera), "view": [round(view.pitch, 2), round(view.yaw, 2), round(view.roll, 2)], "control": [round(control.pitch, 2), round(control.yaw, 2)],
        "body": round(player.get_actor_rotation().yaw, 1), "feet": [round(place_x, 2), round(player.get_actor_location().y, 2), round(feet, 2)],
        "speed": round(player.get_velocity().length(), 1), "clip": montage.get_name() if montage else "", "in_wall": bool(touched), "shown": mesh.is_visible(), "fov": round(manager.get_fov_angle(), 2),
        "ahead": round(ahead.to_tuple()[3], 1) if ahead else 999.0,
        "bones": [xyz(mesh.get_socket_location(bone)) for bone in BONES],
        "fingers": finger_bend(mesh), "thumbs": [thumb_off(mesh, side) for side in "lr"], "hands": [bool(at) and 0 <= at.x <= size[0] and 0 <= at.y <= size[1] for at in hands]})
    if FILM and frame % FILM == 0:
        film(world, case, frame, manager)
    if case["look"]:
        pitch, yaw = case["look"](time)
        controller.set_control_rotation(u.Rotator(0, pitch, yaw))
    for index, (begin, end, text) in enumerate(case["keys"]):
        if end is None:
            if index not in S["done"] and case["blocks"][0][0] - place_x <= begin:
                S["done"].add(index)
                command(text)
        elif begin == end:
            if index not in S["done"] and time >= begin:
                S["done"].add(index)
                command(text)
        elif begin <= time < end:
            command(text)
    if time >= case["seconds"]:
        for text in ("ARSprint 0", "ARCancelAbilities"):
            command(text)
        for _, _, text in case["keys"]:
            if text == "ARToggleWalk" or (text == "ARCrouch" and player.get_editor_property("is_crouched")):
                command(text)
        S["records"].append({"name": case["name"], "kind": case["kind"], "looks": bool(case["look"]), "lane": LANE_GAP * S["run"], "frames": S["frames"]})
        S["run"], S["frame"] = S["run"] + 1, 0
        if S["run"] == len(CASES):
            S["state"] = "stop"
            command("ar.FirstPerson 0")
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_end_play()


def tick(_):
    S["ticks"] += 1
    try:
        editor = u.get_editor_subsystem(u.UnrealEditorSubsystem)
        world = editor.get_game_world()
        if S["state"] == "load" and S["ticks"] > 30:
            place(editor.get_editor_world())
            S["state"] = "play"
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_begin_play()
        elif S["state"] == "play" and world:
            step(world)
        elif S["state"] == "stop" and not world:
            finish("SUMMARY recorded %d of %d" % (len(S["records"]), len(CASES)))
        elif S["ticks"] > 40000:
            finish("SUMMARY could-not-run: timed out")
    except Exception:
        log("FAIL " + " ".join(traceback.format_exc().split())[-900:])
        finish("SUMMARY could-not-run: script error")


builtins.FPV_TICK = u.register_slate_post_tick_callback(tick)
