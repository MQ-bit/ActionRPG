"""Jump sweep (headless editor, PIE on L_Parkour): one press of the jump key in 300 situations, the body recorded frame by frame.

The motion regression judges chosen moves and the shape test where the body ends up. This one looks for moves that look wrong anywhere:
wall height and depth, gaps, drops, angles, gaits and press distances are gone through, and judge_jump_sweep.py goes over the records.

Run: Tools/MotionRegression/run_jump_sweep.ps1 (editor must be closed). For looking closer:
SWEEP_ONLY=<names, separated by ;> runs only those, SWEEP_FILM=1 also saves a picture from the side every second frame.
"""
import builtins, json, math, os, traceback
import unreal as u

OUT = os.environ["SWEEP_OUT"]
PART, PARTS = (int(number) for number in os.environ.get("SWEEP_PART", "0/1").split("/"))
ONLY = [name for name in os.environ.get("SWEEP_ONLY", "").split(";") if name]
FILM = os.environ.get("SWEEP_FILM") == "1"
GAME_MODE = os.environ.get("MREG_GAMEMODE", "")
BASE_Z, LANE_GAP = 3000.0, 2000.0  # above everything the level has
BONES = ["pelvis", "spine_03", "head", "lowerarm_l", "lowerarm_r", "hand_l", "hand_r", "calf_l", "calf_r", "foot_l", "foot_r", "ball_l", "ball_r"]
PRESS = {"stand": (70,), "walk": (60, 150, 300), "jog": (100, 250, 450), "sprint": (150, 350, 600)}  # cm before the wall
RUN_UP = {"stand": 0, "walk": 300, "jog": 380, "sprint": 480}  # cm before the press
MOVING = ("walk", "jog", "sprint")


def situations():
    found = []

    def add(kind, gait, press, height=0, depth=900, gap=0, angle=0):
        name = "%s h%d%s%s%s %s %d" % (kind, height, " thin" if depth < 100 else "", " gap%d" % gap if gap else "", " ang%d" % angle if angle else "", gait, press)
        found.append({"name": name, "kind": kind, "gait": gait, "press": press, "h": height, "depth": depth, "gap": gap, "ang": angle})

    for height, depth in [(h, 900) for h in (60, 90, 120, 150, 180, 220, 260, 300, 350, 400)] + [(h, 30) for h in (60, 90, 120, 140)]:
        for gait, distances in PRESS.items():
            for press in distances:
                add("wall", gait, press, height, depth)
    for gap in (200, 350):
        for height in (0, 60, 120, 180, 250, 300, 350, 400):
            for gait in MOVING:
                if gait != "walk" or gap < 350:
                    for press in (100, 15, -25):  # below 0: just past the edge
                        add("gap", gait, press, height, 900, gap)
    for height in (-150, -300):
        for gait in MOVING:
            for press in (40, -25):
                add("drop", gait, press, height)
    for gait in MOVING:
        for press in (300, 330, 360, 390):  # another foot in front at each
            add("flat", gait, press)
    for height in (90, 150, 220, 300):
        for angle in (25, 45):
            for gait, press in (("walk", 120), ("jog", 220)):
                add("wall", gait, press, height, 900, 0, angle)
    return [case for case in found if not ONLY or case["name"] in ONLY][PART::PARTS]


def boxes(case):
    """y0, y1, z0, z1 of what stands in the lane. The wall's face (gap: the end of the floor) is at y 0."""
    if case["kind"] == "flat":
        return [(-1300, 1500, -300, 0)]
    if case["kind"] == "drop":
        return [(-1300, 0, -600, 0), (0, 1800, -900, case["h"])]
    if case["kind"] == "gap":
        return [(-1300, 0, -600, 0), (case["gap"], case["gap"] + case["depth"], -600, case["h"])]
    return [(-1300, 1800, -300, 0), (0, case["depth"], 0, case["h"])]


CASES = situations()
S = {"state": "load", "ticks": 0, "run": 0, "frame": 0, "walks": False, "records": []}


def log(message):
    u.log("[SWEEP] " + message)


def finish(message):
    with open(OUT + ".json", "w") as file:
        json.dump(S["records"], file, separators=(",", ":"))
    log(message)
    u.unregister_slate_post_tick_callback(builtins.MREG_SWEEP)
    u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


def place(world):
    cube = u.load_asset("/Engine/BasicShapes/Cube")
    for index, case in enumerate(CASES):
        for y0, y1, z0, z1 in boxes(case):
            actor = u.EditorLevelLibrary.spawn_actor_from_class(u.StaticMeshActor, u.Vector(LANE_GAP * index, (y0 + y1) / 2, BASE_Z + (z0 + z1) / 2))
            actor.static_mesh_component.set_static_mesh(cube)
            actor.set_actor_scale3d(u.Vector(16 if case["ang"] else 6, (y1 - y0) / 100, (z1 - z0) / 100))
    if FILM:
        capture = u.EditorLevelLibrary.spawn_actor_from_class(u.SceneCapture2D, u.Vector(0, 0, BASE_Z)).get_component_by_class(u.SceneCaptureComponent2D)
        for name, value in (("capture_every_frame", False), ("capture_on_movement", False), ("always_persist_rendering_state", True), ("fov_angle", 50.0),
                            ("capture_source", u.SceneCaptureSource.SCS_FINAL_COLOR_LDR),
                            ("texture_target", u.RenderingLibrary.create_render_target2d(world, 640, 480, u.TextureRenderTargetFormat.RTF_RGBA8))):
            capture.set_editor_property(name, value)
    if GAME_MODE:
        world.get_world_settings().set_editor_property("default_game_mode", u.load_class(None, GAME_MODE))


def film(world, case, frame, at):
    camera = u.GameplayStatics.get_actor_of_class(world, u.SceneCapture2D)
    capture = camera.get_component_by_class(u.SceneCaptureComponent2D)
    # From the side, the near end of a high wall hides the ledge that the hands hold.
    offset, turn = (u.Vector(-370, -330, 190), u.Rotator(0, -17, 45)) if case["h"] > 200 else (u.Vector(-520, 30, 20), u.Rotator(0, -2, 0))
    camera.set_actor_location_and_rotation(at + offset, turn, False, True)
    capture.capture_scene()
    u.RenderingLibrary.export_render_target(world, capture.texture_target, OUT + "_film", "%s_%03d.png" % (case["name"].replace(" ", "_"), frame // 2))


def step(world):
    pawn, now = u.GameplayStatics.get_player_pawn(world, 0), u.GameplayStatics.get_time_seconds(world)
    if not pawn or now == S.get("now"):
        return
    S["now"] = now
    case, frame = CASES[S["run"]], S["frame"]
    S["frame"] += 1
    if frame == 0 and S["run"] > 0:
        # A new body: the pose left from one jump shows in the start of the next, so a fix in one situation would change its neighbours.
        player = pawn.get_controller()
        pawn.destroy_actor()
        u.GameplayStatics.get_game_mode(world).restart_player(player)
        pawn, S["walks"] = u.GameplayStatics.get_player_pawn(world, 0), False
    controller, movement, anim = pawn.get_controller(), pawn.get_movement_component(), pawn.mesh.get_anim_instance()
    gait, press, angle, lane = case["gait"], case["press"], math.radians(case["ang"]), LANE_GAP * S["run"]
    settle = 240 if S["run"] == 0 else 45
    start = 1100 if case["kind"] == "flat" else press + RUN_UP[gait]

    def key(command):
        u.SystemLibrary.execute_console_command(world, command, controller)

    if frame == 0:
        S.update(frames=[], pressed=None, busy=0)
        pawn.mesh.set_editor_property("visibility_based_anim_tick_option", u.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        key("ARSprint 0")
        key("ARCancelAbilities")
        anim.montage_stop(0.0)
        if (gait == "walk") != S["walks"]:
            key("ARToggleWalk")
            S["walks"] = gait == "walk"
    if frame in (0, 12):
        movement.set_movement_mode(u.MovementMode.MOVE_WALKING)
        movement.stop_movement_immediately()
        pawn.set_actor_location(u.Vector(lane - math.sin(angle) * start, -math.cos(angle) * start, BASE_Z + 99), False, True)
        pawn.set_actor_rotation(u.Rotator(0, 0, 90 - case["ang"]), False)
    controller.set_control_rotation(u.Rotator(0, -10, 90 - case["ang"]))
    if frame < settle:
        return
    time, at, velocity = frame - settle, pawn.get_actor_location(), pawn.get_velocity()
    if gait != "stand" or S["pressed"] is not None:
        key("ARMove 0 1")
    if time == 0 and gait == "sprint":
        key("ARSprint 1")
    left = -at.y / math.cos(angle)
    if S["pressed"] is None and (time > 5 if gait == "stand" else start - left >= press if case["kind"] == "flat" else left <= press):
        S["pressed"] = time
        key("ARJump")
    montage, clip = anim.get_current_active_montage(), anim.get_editor_property("blend_stack").get_editor_property("anim_asset")
    mode = str(movement.movement_mode).split(".")[-1].split(":")[0].replace("MOVE_", "").strip("<> ")
    if montage:
        S["busy"] = time
    feet = at.z - pawn.capsule_component.get_scaled_capsule_half_height()
    S["frames"].append([time, mode, montage.get_name() if montage else "", clip.get_name() if clip else "",
                        [round(at.x - lane, 1), round(at.y, 1), round(feet - BASE_Z, 1)], [round(velocity.x), round(velocity.y), round(velocity.z)]]
                       + [[round(bone.x - lane, 1), round(bone.y, 1), round(bone.z - BASE_Z, 1)] for bone in map(pawn.mesh.get_socket_location, BONES)])
    if FILM and time % 2 == 0:
        film(world, case, time, at)
    since = time - S["pressed"] if S["pressed"] is not None else 0
    rests = since > 75 and not montage and mode == "WALKING" and time - S["busy"] > 25
    if since > 230 or rests or at.z < BASE_Z - 700 or time > 420:
        S["records"].append(dict(case, pressed=S["pressed"], boxes=boxes(case), frames=S["frames"]))
        S["run"], S["frame"] = S["run"] + 1, 0
        if S["run"] == len(CASES):
            S["state"] = "stop"
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_end_play()


def tick(_delta):
    S["ticks"] += 1
    try:
        world = u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world()
        if S["state"] == "load" and S["ticks"] > 60:
            place(u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world())
            S["state"] = "play"
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_begin_play()
        elif S["state"] == "play" and world:
            step(world)
        elif S["state"] == "stop" and not world:
            finish("SUMMARY done %d of %d" % (len(S["records"]), len(CASES)))
        elif S["ticks"] > 120000:
            finish("SUMMARY could-not-run: timed out")
    except Exception:
        log(" ".join(traceback.format_exc().split()))
        finish("SUMMARY could-not-run: script error")


builtins.MREG_SWEEP = u.register_slate_post_tick_callback(tick)
