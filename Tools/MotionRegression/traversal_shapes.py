"""Shape test for the jump key (headless editor, PIE on L_Parkour): where does one press take the body?

The motion regression starts GASP's traversal directly, so it does not see what AARPlayerCharacter does around it: which obstacles the
key refuses, the catch in the air, the hang, the way out of a gap. Each case here is a shape built from boxes, a run-up with W held, one
press, and the place where the body has to be afterwards. Then the test lets go of W, presses once more and holds S: the body must get
away from wherever it is, so a case also fails when the shape traps it.

Run: Tools/MotionRegression/run_parkour_motion_regression.ps1 -Shapes (editor must be closed).
"""
import builtins, traceback
import unreal as u

FACE, LANE_Y, LANE_GAP, WIDE = 500.0, 40000.0, 1500.0, 800
GAITS = {"walk": (0.39, 170.0, 100.0), "run": (1.0, 420.0, 150.0)}  # stick, run-up, distance to the obstacle at the press (cm)
HOLD_W, PRESS_AGAIN, END = 200, 230, 420  # frames after the press, at a fixed 60 fps
LEAVES_CM = 60.0


def wall(height, depth=20, x=0, bottom=0):
    """Front from the face, y centre, bottom z, size x y z."""
    return (x, 0, bottom, depth, WIDE, height)


def gap(height, depth, width, back=300):
    return [wall(height, depth), wall(back, x=depth + width)]


# Where the body is while W is still held: "top" stands on this height, "front" and "behind" on the floor at that side of the first box,
# "between" anywhere past the front, "calm" was not thrown into the air.
CASES = {
    "wall 100": ([wall(100)], "behind", 0),
    "box 100": ([wall(100, 2400)], "top", 100),
    "wall 100, wall 40 behind": (gap(100, 20, 40), "top", 100),
    "wall 100, wall 60 behind": (gap(100, 20, 60), "top", 100),
    "wall 100, wall 70 behind": (gap(100, 20, 70), "front", 0),
    "wall 100, wall 80 behind": (gap(100, 20, 80), "front", 0),
    "wall 100, wall 84 behind": (gap(100, 20, 84), "front", 0),
    "wall 100, wall 90 behind": (gap(100, 20, 90), "behind", 0),
    "wall 60, wall 80 behind": (gap(60, 20, 80), "top", 60),
    "wall 200, wall 80 behind": (gap(200, 20, 80, 450), "front", 0),
    "box 100, wall 80 behind": (gap(100, 300, 80), "between", 0),
    "box 200, wall 80 behind": (gap(200, 300, 80, 600), "between", 0),
    "box 300": ([wall(300, 2400)], "top", 300),
    "box 150 on 150": ([wall(150, 2400), wall(150, 2400, bottom=150)], "top", 300),
    "box 100 on 200": ([wall(200, 2400), wall(100, 2400, bottom=200)], "top", 300),
    "box 300 of two, 40 in": ([wall(300, 40), wall(300, 2400, x=40)], "top", 300),
    "box 300 of 100 wide": ([(0, -350 + 100 * i, 0, 2400, 100, 300) for i in range(8)], "top", 300),
    "loose crate 100": ([(0, 0, 0, 100, 100, 100)], "calm", 0),
    "window 100 to 320": ([wall(100), wall(100, bottom=320)], "behind", 0),
    "window 100 to 230": ([wall(100), wall(170, bottom=230)], "behind", 0),
    "window 100 to 160": ([wall(100), wall(240, bottom=160)], "front", 0),
    "window 100 to 230, 80 deep": ([wall(100, 80), wall(170, 80, bottom=230)], "front", 0),
    "window 100 to 230, roof 150 behind": ([wall(100), wall(170, bottom=230), wall(50, 300, x=25, bottom=150)], "front", 0),
    "wall 100, mesh pitched 90": ([wall(100)], "behind", 0),
    "wall 100, mesh rolled 90": ([wall(100)], "behind", 0),
    "box 100, mesh pitched 90": ([wall(100, 2400)], "top", 100),
}
# The same shapes built from a mesh that lies on its side: (roll, pitch) and the box's axis each of the mesh's own axes ends up along.
TURNED = {name: ((0, 90), (2, 1, 0)) if "pitched" in name else ((90, 0), (0, 2, 1)) for name in CASES if "mesh" in name}
LOOSE = {"loose crate 100": 20.0}  # kg
# Walls whose seam is right in front of the body: how deep these joints may go into the wall as a whole (cm). In one piece: under 3.
SEAMS, SEAM_JOINTS, SEAM_LIMIT = ("box 300 of 100 wide",), ("calf_l", "calf_r", "hand_l", "hand_r"), 5.0
RUNS = [(name, gait) for name in CASES for gait in GAITS]
LANES = {name: LANE_Y + LANE_GAP * i for i, name in enumerate(CASES)}
S = {"state": "load", "ticks": 0, "run": 0, "frame": 0, "fails": 0}


def log(message):
    u.log("[MREG] " + message)


def finish(message):
    log(message)
    u.unregister_slate_post_tick_callback(builtins.MREG_SHAPES)
    u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


def place():
    def box(x, y, z, *size, turn=(0, 0), axes=(0, 1, 2)):
        actor = u.EditorLevelLibrary.spawn_actor_from_class(u.StaticMeshActor, u.Vector(x, y, z))
        actor.static_mesh_component.set_static_mesh(u.load_asset("/Engine/BasicShapes/Cube"))
        actor.set_actor_rotation(u.Rotator(*turn, 0), False)
        actor.set_actor_scale3d(u.Vector(*(size[axis] / 100 for axis in axes)))
        return actor.static_mesh_component
    box(0, LANE_Y + LANE_GAP * len(CASES) / 2, -50, 6000, LANE_GAP * (len(CASES) + 2), 100)
    for name, (boxes, _, _) in CASES.items():
        for x, y, bottom, size_x, size_y, size_z in boxes:
            turn, axes = TURNED.get(name, ((0, 0), (0, 1, 2)))
            mesh = box(FACE + x + size_x / 2, LANES[name] + y, bottom + size_z / 2, size_x, size_y, size_z, turn=turn, axes=axes)
            if name in LOOSE:
                mesh.set_mobility(u.ComponentMobility.MOVABLE)
                mesh.set_collision_profile_name("PhysicsActor")
                mesh.set_simulate_physics(True)
                mesh.set_mass_override_in_kg("None", LOOSE[name], True)


def is_there(name, x, feet, walking):
    boxes, place_name, height = CASES[name]
    if place_name == "top":
        return walking and x > -42 and abs(feet - height) < 5
    if place_name == "front":
        return walking and x < 0 and feet < 5
    if place_name == "behind":
        return walking and x > boxes[0][3] and feet < 5
    if place_name == "between":
        return x > 0
    return S["peak"] < 200


def depth_of(pawn, name):
    """The deepest of the joints: below the top and behind the front face of the case's first box."""
    joints = [pawn.mesh.get_socket_location(joint) for joint in SEAM_JOINTS]
    return max(min(at.x - FACE, CASES[name][0][0][5] - at.z) for at in joints)


def step(world):
    pawn, now = u.GameplayStatics.get_player_pawn(world, 0), u.GameplayStatics.get_time_seconds(world)
    if not pawn or now == S.get("now"):
        return
    S["now"] = now
    name, gait = RUNS[S["run"]]
    stick, run_up, press_at = GAITS[gait]
    controller, movement, frame = pawn.get_controller(), pawn.get_movement_component(), S["frame"]
    S["frame"] += 1
    settle = 300 if S["run"] == 0 else 40

    def key(command):
        u.SystemLibrary.execute_console_command(world, command, controller)

    def mode():
        return str(movement.get_editor_property("movement_mode")).upper()

    if frame == 0:
        S.update(pressed=None, peak=0.0, there=None, deep=0.0)
        if "FLYING" in mode():
            key("ARCrouch")
    if frame in (0, 10):
        movement.stop_movement_immediately()
        pawn.set_actor_location(u.Vector(FACE - press_at - run_up, LANES[name], 99), False, True)
        pawn.set_actor_rotation(u.Rotator(0, 0, 0), False)
    controller.set_control_rotation(u.Rotator(0, -10, 0))
    at = pawn.get_actor_location()
    x, feet = at.x - FACE, at.z - pawn.capsule_component.get_scaled_capsule_half_height()
    if frame < settle:
        return
    if S["pressed"] is None:
        key("ARMove 0 %.2f" % stick)
        if x >= -press_at - 0.5:
            S["pressed"] = frame
            key("ARJump")
        elif frame > settle + 400:
            finish("SUMMARY could-not-run: %s %s never reached the obstacle" % (name, gait))
        return
    since = frame - S["pressed"]
    S["peak"] = max(S["peak"], feet)
    if name in SEAMS and since < HOLD_W:
        S["deep"] = max(S["deep"], depth_of(pawn, name))
    if since < HOLD_W:
        key("ARMove 0 %.2f" % stick)
    elif since == HOLD_W:
        S["there"] = (is_there(name, x, feet, "WALKING" in mode()), x, feet, mode())
    elif since == PRESS_AGAIN:
        S["left_from"] = x
        key("ARJump")
    elif PRESS_AGAIN < since < END:
        key("ARMove 0 -1")
    elif since == END:
        there, there_x, there_feet, there_mode = S["there"]
        left = abs(x - S["left_from"])
        ok = there and left > LEAVES_CM and S["deep"] <= SEAM_LIMIT
        S["fails"] += not ok
        log("CASE %s | %s %s | %s %d: x %+.0f feet %.0f %s, peak %.0f | then moved %.0f cm%s" % ("PASS" if ok else "FAIL", name, gait,
            CASES[name][1], CASES[name][2], there_x, there_feet, there_mode.split(".")[-1].split(":")[0], S["peak"], left,
            " | joints %.1f cm in the wall" % S["deep"] if name in SEAMS else ""))
        S["run"], S["frame"] = S["run"] + 1, 0
        if S["run"] == len(RUNS):
            S["state"] = "stop"
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_end_play()


def tick(_delta):
    S["ticks"] += 1
    try:
        world = u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world()
        if S["state"] == "load" and S["ticks"] > 60:
            place()
            S["state"] = "play"
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_begin_play()
        elif S["state"] == "play" and world:
            step(world)
        elif S["state"] == "stop" and not world:
            finish("SUMMARY pass %d fail %d of %d" % (len(RUNS) - S["fails"], S["fails"], len(RUNS)))
        elif S["ticks"] > 40000:
            finish("SUMMARY could-not-run: timed out")
    except Exception:
        log(" ".join(traceback.format_exc().split()))
        finish("SUMMARY could-not-run: script error")


builtins.MREG_SHAPES = u.register_slate_post_tick_callback(tick)
