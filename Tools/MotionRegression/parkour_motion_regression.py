"""Parkour motion regression test (headless editor, PIE on L_Parkour).

Runs a fixed list of vault/mantle cases once, measures what the numbers can judge and prints one PASS/FAIL line per case:
  - the move starts,
  - bone segments do not go into the obstacle deeper than the limits (mannequin bone radii, so feet show ~5-7 cm at rest),
  - hands stay on the ledge during the clip's hand IK window (windows are read from BP_GA_Parkour, ramps excluded),
  - a mantle ends standing on the top, without a height pop when the montage ends.
Reported without a limit (2026-12-11, for before/after comparisons of the clip seams):
  - entry drop: capsule speed before the move minus the lowest speed in its first ENTRY_WINDOW s,
  - max speed step: the largest change of capsule ground speed in one tick (cm/s),
  - foot slip: the largest horizontal travel of one foot during one plant, in the entry window and in the exit (from the end
    of the root-motion move to EXIT_WINDOW s later), in cm. A foot is planted while its ball bone is within PLANT_MARGIN_CM of
    its standing height above the ground under it and moves up or down slower than PLANT_MAX_VZ (a lifting or swinging foot
    is not a plant).
How natural the motion looks is NOT judged here; that stays a developer PIE check.

Run: Tools/MotionRegression/run_parkour_motion_regression.ps1 (editor must be closed).
Needs the gitignored parkour assets (Survival_Character, Content/Animations/Parkour); without them the cases do not start.
"""
import os
import unreal, builtins

V = unreal.Vector

# Limits (cm). Set 2026-11-27 from the measured baseline after the parkour work, with a small margin. Change only with the
# developer's approval: a failing case means the motion got worse, not that the limit is wrong.
LIMITS = {
    "feet": 8.0,      # foot/ball segments (metric floor is ~5-7 cm with the bone radius)
    "legs": 9.0,      # thigh/calf
    "arms": 5.0,      # upper/lower arm
    "torso": 3.0,     # pelvis-spine, spine, neck-head
    "hand_gap_mean": 2.0,
    "hand_gap_max": 6.0,
    "mantle_end_height": 4.0,  # capsule bottom vs the top surface after the move
    "end_pop": 3.0,            # largest capsule z change in one tick during the 0.5 s after the montage ends
}
# label, block height, block depth, entry speed (0 = stand), distance from the front face when the move starts,
# optional: how much further back the run-up starts (cm; shifts the foot phase at the start, so the other foot's clip can be picked)
CASES = [
    ("vault h80 stand", 80.0, 40.0, 0.0, 90.0),
    ("vault h80 walk150", 80.0, 40.0, 150.0, 120.0),
    ("mantle h110 stand", 110.0, 300.0, 0.0, 90.0),
    ("mantle h100 walk150", 100.0, 300.0, 150.0, 120.0),
    ("mantle h115 run400", 115.0, 300.0, 400.0, 120.0),
    ("mantle h130 stand", 130.0, 300.0, 0.0, 90.0),  # L_Demo Alley_Cover; the low and high clips meet near this height
    ("mantle h150 stand", 150.0, 300.0, 0.0, 90.0),
    ("mantle h200 stand", 200.0, 300.0, 0.0, 90.0),
    ("mantle h240 stand", 240.0, 300.0, 0.0, 90.0),
    ("mantle h240 walk150", 240.0, 300.0, 150.0, 120.0),
    ("mantle h240 run400", 240.0, 300.0, 400.0, 90.0),
    ("vault h80 sprint650", 80.0, 40.0, 650.0, 120.0),
    # Standard heights of the level spec (ADR-10): vault 90, cover 120, high mantle 250.
    ("vault h90 stand", 90.0, 40.0, 0.0, 90.0),
    ("vault h90 walk150", 90.0, 40.0, 150.0, 120.0),
    ("mantle h120 stand", 120.0, 300.0, 0.0, 90.0),
    ("mantle h120 walk150", 120.0, 300.0, 150.0, 120.0),
    ("mantle h250 stand", 250.0, 300.0, 0.0, 90.0),
    ("mantle h250 run400", 250.0, 300.0, 400.0, 90.0),
    ("mantle h115 sprint650", 115.0, 300.0, 650.0, 120.0),
    # The run vault takes off about 1.3 m before the wall: started from 3 m, as when the jump is pressed early.
    ("vault h80 run450 far", 80.0, 40.0, 450.0, 300.0),
    ("vault h80 sprint650 far", 80.0, 40.0, 650.0, 300.0),
    ("vault h90 sprint650 far", 90.0, 40.0, 650.0, 300.0),
    # The right-foot run clips: picked only from these foot phases (the run-up starts further back / the move starts closer).
    ("vault h80 sprint650 far rfoot", 80.0, 40.0, 650.0, 300.0, 180.0),
    ("mantle h110 sprint650 rfoot", 110.0, 300.0, 650.0, 133.0),
    # Run and sprint mantles in the 140-235 cm band.
    ("mantle h150 run400", 150.0, 300.0, 400.0, 120.0),
    ("mantle h150 sprint650", 150.0, 300.0, 650.0, 120.0),
    ("mantle h140 sprint650", 140.0, 300.0, 650.0, 120.0),
    ("mantle h200 run400", 200.0, 300.0, 400.0, 120.0),
    ("mantle h200 sprint650", 200.0, 300.0, 650.0, 120.0),
    ("mantle h150 walk150", 150.0, 300.0, 150.0, 120.0),
    ("mantle h200 walk150", 200.0, 300.0, 150.0, 120.0),
    # Tops with no room for the run clip (OFF_FAR_SIDE): too short for the landing and the stop exit's run-out (89 cm), and too short
    # even for the clip up to its early end (84 cm in).
    ("mantle h115 run400 narrow top", 115.0, 110.0, 400.0, 120.0),
    ("mantle h115 run400 short top", 115.0, 70.0, 400.0, 120.0),
    # A top too short for the walk clip to coast to a stop on, too deep for it to walk off: the standing clip is played instead (EXPECT_MONTAGE).
    ("mantle h100 walk150 mid top", 100.0, 140.0, 150.0, 120.0),
    # Room for the run clip's stop (188 cm) but not for the GASP pawn's sprint coast (219): off the far side for that pawn, a coast for the original one.
    ("mantle h115 sprint650 mid top", 115.0, 200.0, 650.0, 120.0),
    # The higher hurdles (ADR-46): the pack's fence vault at a run from 125 cm, GASP's standing hurdle at a walk from 100 cm.
    ("vault h110 walk150", 110.0, 40.0, 150.0, 120.0),
    ("vault h130 stand", 130.0, 40.0, 0.0, 90.0),
    ("vault h130 walk150", 130.0, 40.0, 150.0, 120.0),
    ("vault h130 run400", 130.0, 40.0, 400.0, 120.0),
    ("vault h130 sprint650", 130.0, 40.0, 650.0, 120.0),
    ("vault h140 run400", 140.0, 40.0, 400.0, 120.0),
    ("vault h140 sprint650", 140.0, 40.0, 650.0, 120.0),
    # With the sprint key held (720 cm/s): the entry that eases into the clip's speed (ADR-47).
    ("vault h90 sprint720 far", 90.0, 40.0, 720.0, 340.0, 400.0),
    ("vault h130 sprint720 far", 130.0, 40.0, 720.0, 340.0, 400.0),
    ("mantle h140 sprint720 far", 140.0, 300.0, 720.0, 340.0, 400.0),
    ("mantle h200 sprint720 far", 200.0, 300.0, 720.0, 340.0, 400.0),
]
# The braking distance differs per pawn, so either end is right: stopped on the top, or on the floor behind (each with its own checks).
TOP_OR_FAR_SIDE = ("mantle h115 sprint650 mid top",)
# Cases that must play this montage: where the ability replaces the clip of the pace by another one.
EXPECT_MONTAGE = {"mantle h100 walk150 mid top": "AM_Parkour_MantleLow_Stand"}
# These are not squeezed onto the top: the clip plays on as made and the character lands on the floor behind (GASP's way, ADR-7 2026-12-13).
OFF_FAR_SIDE = ("mantle h115 run400 narrow top", "mantle h115 run400 short top")
# The run-up caps the movement component at this speed or at the case speed when faster, and scales the
# input to reach the case speed, so the cases above keep the run-up they were measured with.
RUNUP_MAX_SPEED = 600.0
# The GASP pawn sets its own speed cap, so the sprint650 cases enter at its jog (515); from this speed on a case holds the sprint key.
SPRINT_KEY_SPEED = 700.0
LANE_Y = -700.0
FRONT_X = 1000.0
RUNUP_X = 300.0
BP = "/Game/Blueprints/Abilities/BP_GA_Parkour"
SEGS = [("thigh_l", "calf_l", 9.0, "legs"), ("calf_l", "foot_l", 6.5, "legs"), ("foot_l", "ball_l", 5.0, "feet"),
        ("thigh_r", "calf_r", 9.0, "legs"), ("calf_r", "foot_r", 6.5, "legs"), ("foot_r", "ball_r", 5.0, "feet"),
        ("upperarm_l", "lowerarm_l", 5.0, "arms"), ("lowerarm_l", "hand_l", 4.0, "arms"),
        ("upperarm_r", "lowerarm_r", 5.0, "arms"), ("lowerarm_r", "hand_r", 4.0, "arms"),
        ("pelvis", "spine_02", 12.0, "torso"), ("spine_02", "spine_03", 12.0, "torso"), ("neck_01", "head", 9.0, "torso")]
SEG_BONES = sorted(set([x for sg in SEGS for x in sg[:2]]))
TRACE = [part for part in os.environ.get("MREG_TRACE", "").split(";") if part]
# For measuring, not the regression: MREG_ONLY=<parts of case labels, separated by ;> runs only those cases, and MREG_HOLD_MOVE holds
# a move key by the game's own input path (console command ARMove): "1" forward through the move, "side" the right key through the
# move, "gap" forward only between the end of the montage and the return of walking. MREG_EXTRA=<label:height:depth:speed:distance;...>
# adds cases of other heights (the label starts with "mantle" or "vault").
ONLY = [part for part in os.environ.get("MREG_ONLY", "").split(";") if part]
if ONLY:
    CASES = [case for case in CASES if any(part in case[0] for part in ONLY)]
for extra in [part.split(":") for part in os.environ.get("MREG_EXTRA", "").split(";") if part]:
    CASES.append((extra[0],) + tuple(float(value) for value in extra[1:]))
HOLD_MOVE = os.environ.get("MREG_HOLD_MOVE", "")
# MREG_JUMP=<seconds>: presses jump (console command ARJump) that long after the capsule is on the top of a mantle, and reports whether a jump
# followed. MREG_JUMP=start presses 0.3 s into the move instead (a second press while still climbing).
JUMP_AFTER_TOP = os.environ.get("MREG_JUMP", "")
# MREG_AIR=1: a standing case jumps first and starts the move at the top of the jump (GASP's mid-air catch clips).
AIR = os.environ.get("MREG_AIR", "") == "1"
# The game's player is the GASP pawn: moves go through GASP's traversal component. The clip plays as made, so a mantle may end on the
# top or on the floor behind it: the end found is reported and checked for its height. MREG_TRAVERSAL=0 activates the parkour ability
# directly instead (no pawn in the game uses it since 2026-12-15).
GASP_TRAVERSAL = os.environ.get("MREG_TRAVERSAL", "1") == "1"
CASE_TIMEOUT = 90.0
ENTRY_WINDOW = 0.3
EXIT_WINDOW = 0.6
PLANT_MARGIN_CM = 2.0
PLANT_MAX_VZ = 15.0  # cm/s
# An editor that does not draw the character (-nullrhi, a tiny window) keeps its bones still, and every penetration check would pass.
FROZEN_CM = 1.0
builtins.MREG = {"t": 0.0, "phase": "boot", "i": 0, "pt": 0.0, "tries": 0, "pass": 0, "fail": 0}


def log(m):
    unreal.log("[MREG] " + m)


def world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()


def signed_dist(p, box):
    x0, x1, y0, y1, z0, z1 = box
    dx = max(x0 - p.x, 0, p.x - x1)
    dy = max(y0 - p.y, 0, p.y - y1)
    dz = max(z0 - p.z, 0, p.z - z1)
    if dx or dy or dz:
        return (dx * dx + dy * dy + dz * dz) ** 0.5
    return -min(p.x - x0, x1 - p.x, p.y - y0, y1 - p.y, p.z - z0, z1 - p.z)


def hand_windows():
    """montage name -> ((left start, left end), (right start, right end)) without the ramps, from BP_GA_Parkour."""
    cdo = unreal.get_default_object(unreal.load_class(None, BP + ".BP_GA_Parkour_C"))
    out = {}
    for c in cdo.get_editor_property("clips"):
        m = c.get_editor_property("montage")
        if m is None:
            continue
        ramp = c.get_editor_property("hand_ramp")
        win = []
        for a, b in (("left_hand_start", "left_hand_end"), ("right_hand_start", "right_hand_end")):
            s_, e_ = c.get_editor_property(a), c.get_editor_property(b)
            win.append((s_ + ramp, e_ - ramp) if e_ - s_ > 2 * ramp else (0.0, 0.0))
        out.setdefault(m.get_name(), tuple(win))
    return out


def finish_case(s, label, ok, msg):
    s["pass" if ok else "fail"] += 1
    log("CASE %s | %s | %s" % ("PASS" if ok else "FAIL", label, msg))


def could_not_run(s, why):
    log("SUMMARY could-not-run: " + why)
    s["phase"] = "done"
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


def evaluate(s, label, top, far_x, is_mantle, pawn, mesh):
    fails = []
    worst = s["seg"]
    parts = []
    for group in ("feet", "legs", "arms", "torso"):
        e, at, bone = worst.get(group, (0.0, -1.0, "-"))
        parts.append("%s %.1f (%s@%.2f)" % (group, e, bone, at))
        if e > LIMITS[group]:
            fails.append("%s %.1f > %.1f" % (group, e, LIMITS[group]))
    win = s["windows"].get(s.get("mname", ""), None)
    hand_txt = "no hand IK window"
    if win:
        hand_parts = []
        for side, idx, (ws, we) in (("L", 1, win[0]), ("R", 2, win[1])):
            inw = [r for r in s["hrec"] if ws <= r[0] <= we]
            if we <= ws or not inw:
                continue
            gaps = [max(0.0, r[idx]) for r in inw]
            mean, mx = sum(gaps) / len(gaps), max(gaps)
            hand_parts.append("%s mean %.1f max %.1f" % (side, mean, mx))
            if mean > LIMITS["hand_gap_mean"] or mx > LIMITS["hand_gap_max"]:
                fails.append("hand %s gap mean %.1f max %.1f" % (side, mean, mx))
        hand_txt = ", ".join(hand_parts) or hand_txt
    elif GASP_TRAVERSAL and is_mantle:
        # No windows exist for the plugin's montages. Reported without a limit: from the end of the montage's last warp window (the hands
        # are on the edge) until the capsule stands on the top; "in" is how deep the hand bone itself went into the block.
        hang = [r for r in s["hrec"] if r[0] >= s.get("warp_end", 0.0) and r[3] < top - 3.0]
        if hang:
            hand_parts = []
            for side, idx in (("L", 1), ("R", 2)):
                gaps = [max(0.0, r[idx]) for r in hang]
                hand_parts.append("%s gap mean %.1f max %.1f in %.1f" % (side, sum(gaps) / len(gaps), max(gaps), max(0.0, -min(r[idx] + 4.0 for r in hang))))
            hand_txt = "no limit, clip %.2f..%.2f: %s" % (hang[0][0], hang[-1][0], ", ".join(hand_parts))
    if not GASP_TRAVERSAL and label in EXPECT_MONTAGE and s.get("mname") != EXPECT_MONTAGE[label]:
        fails.append("played %s, not %s" % (s.get("mname"), EXPECT_MONTAGE[label]))
    end_txt = ""
    loc = pawn.get_actor_location()
    either_end = GASP_TRAVERSAL and is_mantle or label in TOP_OR_FAR_SIDE
    # A capsule still stands on the top with its center past the far face, up to its radius.
    off_top = loc.x >= far_x + pawn.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_radius()
    if label in OFF_FAR_SIDE and not GASP_TRAVERSAL or (either_end and off_top):
        bottom = loc.z - pawn.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
        end_txt = " | end: capsule bottom - floor %.1f, %.0f cm past the far face" % (bottom, loc.x - far_x)
        # The fall is no pop: only where the character ends up is checked.
        if abs(bottom) > LIMITS["mantle_end_height"] or loc.x < far_x:
            fails.append("did not land on the floor behind (bottom %.1f, %.0f cm past the far face)" % (bottom, loc.x - far_x))
    elif is_mantle:
        half = pawn.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
        bottom = pawn.get_actor_location().z - half
        pop = s["pop"]
        end_txt = " | end: capsule bottom - top %.1f, pop %.1f" % (bottom - top, pop)
        if abs(bottom - top) > LIMITS["mantle_end_height"]:
            fails.append("ends %.1f cm off the top" % (bottom - top))
        if pop > LIMITS["end_pop"]:
            fails.append("end pop %.1f" % pop)
    seam = " | seams: entry speed %.0f, entry drop %.0f, max speed step %.0f, foot slip max per plant entry %.1f exit %.1f, travel after the move %.0f" % (
        s["v0"], s["v0"] - s["vmin"] if s["vmin"] is not None else 0.0, s["dvmax"], s["slip_in"], s["slip_out"], s["exit_travel"])
    msg = "%s from %.2f | segments: %s | hands: %s%s%s" % (s.get("mname", "?"), s.get("mstart", 0.0), ", ".join(parts), hand_txt, end_txt, seam)
    if fails:
        msg += " | " + "; ".join(fails)
    finish_case(s, label, not fails, msg)


def tick(dt):
    import builtins as b
    import unreal as u
    s = b.MREG
    w = world()
    if w is not None:
        # The callback's own dt is real time, which differs from the game's under the runner's fixed frame rate.
        dt = u.GameplayStatics.get_world_delta_seconds(w)
    s["t"] += dt
    if s["phase"] == "boot":
        if not s.get("started"):
            s["started"] = True
            u.EditorLevelLibrary.load_level("/Game/Maps/L_Parkour")
            for _, top, depth, *_ in CASES:
                lab = "MREG_%d_%d" % (top, depth)
                if any(a.get_actor_label() == lab for a in u.EditorLevelLibrary.get_all_level_actors()):
                    continue
                ca = u.EditorLevelLibrary.spawn_actor_from_class(u.StaticMeshActor, V(5000.0, LANE_Y, -1000.0))
                ca.set_actor_label(lab)
                cc = ca.get_component_by_class(u.StaticMeshComponent)
                cc.set_mobility(u.ComponentMobility.MOVABLE)
                cc.set_static_mesh(u.load_asset("/Engine/BasicShapes/Cube"))
                ca.set_actor_scale3d(V(depth / 100.0, 4.0, (top + 1.0) / 100.0))
            s["windows"] = hand_windows()
            # Console variables for an A/B run (run_parkour_motion_regression.ps1 -Cvars "name value;name value").
            for cmd in __import__("os").environ.get("MREG_CVARS", "").split(";"):
                if cmd.strip():
                    u.SystemLibrary.execute_console_command(None, cmd.strip())
                    log("cvar " + cmd.strip())
            # MREG_GAMEMODE=<class path>: play as another game mode's pawn. Set in memory only; the map is not saved.
            game_mode = __import__("os").environ.get("MREG_GAMEMODE", "")
            if game_mode:
                u.EditorLevelLibrary.get_editor_world().get_world_settings().set_editor_property("default_game_mode", u.load_class(None, game_mode))
                log("game mode " + game_mode)
            u.get_editor_subsystem(u.LevelEditorSubsystem).editor_request_begin_play()
        pw = u.GameplayStatics.get_player_pawn(w, 0) if w is not None else None
        if pw is not None and pw.get_class().get_name().startswith("BP_PlayerCharacter") and s["t"] > 5.0:
            s["phase"] = "teleport"
        elif s["t"] > 120.0:
            could_not_run(s, "PIE did not start with BP_PlayerCharacter")
        return
    if s["phase"] == "done":
        return
    pawn = u.GameplayStatics.get_player_pawn(w, 0)
    asc = pawn.get_component_by_class(u.AbilitySystemComponent)
    cmc = pawn.get_editor_property("character_movement")
    mesh = pawn.get_editor_property("mesh")
    pc = u.GameplayStatics.get_player_controller(w, 0)
    s["pt"] += dt
    if not CASES:
        could_not_run(s, "no case matches MREG_ONLY")
        return
    if s["i"] >= len(CASES):
        log("SUMMARY pass %d fail %d of %d" % (s["pass"], s["fail"], len(CASES)))
        s["phase"] = "done"
        u.SystemLibrary.execute_console_command(w, "QUIT_EDITOR")
        return
    label, top, depth, speed, dist = CASES[s["i"]][:5]
    runup_shift = CASES[s["i"]][5] if len(CASES[s["i"]]) > 5 else 0.0
    x1 = FRONT_X + depth
    box = (FRONT_X, x1, LANE_Y - 200.0, LANE_Y + 200.0, -1.0, top)
    is_mantle = label.startswith("mantle")
    if s["phase"] == "teleport":
        lab = "MREG_%d_%d" % (top, depth)
        for ac in u.GameplayStatics.get_all_actors_of_class(w, u.StaticMeshActor):
            al = ac.get_actor_label()
            if al.startswith("MREG_"):
                here = al == lab
                ac.set_actor_location(V(FRONT_X + depth / 2.0, LANE_Y, (top - 1.0) / 2.0) if here else V(5000.0, LANE_Y, -1000.0), False, True)
        pawn.set_actor_location(V(RUNUP_X - runup_shift if speed > 0 else FRONT_X - dist, LANE_Y, 100.0), False, True)
        pawn.set_actor_rotation(u.Rotator(0, 0, 0), False)
        pc.set_control_rotation(u.Rotator(0, 0, 0))
        cmc.set_editor_property("velocity", V(0, 0, 0))
        cmc.set_editor_property("max_walk_speed", max(RUNUP_MAX_SPEED, speed))
        u.SystemLibrary.execute_console_command(w, "ARSprint %d" % (speed >= SPRINT_KEY_SPEED), pc)
        s["phase"], s["pt"], s["jumped"] = "settle", 0.0, None
    elif s["phase"] == "settle" and s["pt"] > 2.0:
        # Standing still on the floor (z 0): each ball bone's height here is its planted height.
        s["rest"] = [mesh.get_socket_location(bn).z for bn in ("ball_l", "ball_r")]
        if speed > 0:
            s["phase"], s["pt"] = "runup", 0.0
        else:
            pawn.set_actor_location(V(FRONT_X - dist, LANE_Y, 100.0), False, True)
            s["phase"], s["pt"] = "activate", 0.0
    elif s["phase"] == "runup":
        pawn.add_movement_input(V(1, 0, 0), min(1.0, speed / max(RUNUP_MAX_SPEED, speed)), False)
        if pawn.get_actor_location().x >= FRONT_X - dist or s["pt"] > 20.0:
            s["phase"], s["pt"] = "activate", 0.0
    elif s["phase"] == "activate" and (speed == 0 and s["pt"] > 1.5 or speed > 0):
        if AIR and speed == 0:
            if s["jumped"] is None:
                pawn.jump()
                s["jumped"] = s["pt"]
                return
            if pawn.get_velocity().z > 0.0 or s["pt"] - s["jumped"] < 0.05:
                return
            s["air_z"] = pawn.get_actor_location().z - pawn.get_component_by_class(u.CapsuleComponent).get_scaled_capsule_half_height()
            log("AIR %s | move tried %.2f s after the jump, capsule bottom %.1f cm" % (label, s["pt"] - s["jumped"], s["air_z"]))
        v0 = pawn.get_velocity().length()
        if GASP_TRAVERSAL:
            res = pawn.try_traversal_action()
            ok = not (res.get_editor_property("traversal_check_failed") or res.get_editor_property("montage_selection_failed"))
        else:
            ok = asc.try_activate_ability_by_class(u.load_class(None, BP + ".BP_GA_Parkour_C"))
        if not ok and speed > 0 and pawn.get_actor_location().x < FRONT_X - 30.0 and s["pt"] < 5.0:
            # A running press waits like the player's jump buffer: try again every tick until the wall.
            pawn.add_movement_input(V(1, 0, 0), min(1.0, speed / max(RUNUP_MAX_SPEED, speed)), False)
            return
        if not ok:
            s["tries"] += 1
            if s["tries"] >= 2:
                finish_case(s, label, False, "the move did not start (2 tries)")
                s["i"], s["tries"] = s["i"] + 1, 0
            s["phase"] = "teleport"
            return
        s.update({"tries": 0, "phase": "watch", "spine": [], "flying": False, "after": 0.0, "seg": {}, "hrec": [], "pt": 0.0,
                  "ended": False, "endt": 0.0, "lastz": None, "pop": 0.0, "mname": "?", "on_top": None, "jump_t": None, "jump_rise": 0.0, "jump_off": None,
                  "v0": v0, "vmin": None, "vlast": v0, "dvmax": 0.0, "slip_in": 0.0, "slip_out": 0.0, "exit_from": None, "exit_travel": 0.0, "feet": None, "plant": [None, None]})
    elif s["phase"] == "watch":
        flying = "FLYING" in str(cmc.get_editor_property("movement_mode"))
        if flying:
            s["flying"] = True
        if s["flying"] and not flying:
            s["after"] += dt
        ai = mesh.get_anim_instance()
        mt = ai.get_current_active_montage() if ai else None
        mpos = ai.montage_get_position(mt) if mt is not None else -1.0
        if HOLD_MOVE in ("1", "side") or (HOLD_MOVE == "gap" and s["flying"] and flying and mt is None):
            u.SystemLibrary.execute_console_command(w, "ARMove 1 0" if HOLD_MOVE == "side" else "ARMove 0 1", pc)
        # Only the move's own montage (the first one): the exit clips that follow it (stop, tail) have no hand windows and
        # would otherwise take the case's name, and the end pop is measured from the end of the move, not of the exit.
        if mt is not None and mpos >= 0 and s["mname"] in ("?", mt.get_name()):
            if s["mname"] == "?":
                s["warp_end"] = max([wd.get_editor_property("end_time") for wd in u.MotionWarpingUtilities.get_motion_warping_windows_from_animation(mt)] or [0.0])
                s["mstart"] = mpos
            s["mname"] = mt.get_name()
            hl, hr = mesh.get_socket_location("hand_l"), mesh.get_socket_location("hand_r")
            capsule = pawn.get_component_by_class(u.CapsuleComponent)
            s["hrec"].append((mpos, signed_dist(hl, box) - 4.0, signed_dist(hr, box) - 4.0, pawn.get_actor_location().z - capsule.get_scaled_capsule_half_height()))
        elif s["flying"] and not s["ended"]:
            s["ended"] = True
        v = pawn.get_velocity()
        v2 = (v.x * v.x + v.y * v.y) ** 0.5
        loc = pawn.get_actor_location()
        if JUMP_AFTER_TOP and is_mantle:
            bottom = loc.z - pawn.get_component_by_class(u.CapsuleComponent).get_scaled_capsule_half_height()
            if s["on_top"] is None and s["flying"] and bottom >= top - 3.0:
                s["on_top"] = s["pt"]
            due = s["pt"] >= 0.3 if JUMP_AFTER_TOP == "start" else s["on_top"] is not None and s["pt"] >= s["on_top"] + float(JUMP_AFTER_TOP)
            if due and s["jump_t"] is None:
                u.SystemLibrary.execute_console_command(w, "ARJump", pc)
                s["jump_t"], s["jump_mode"] = s["pt"], "%s, montage %s" % ("move still running" if flying else "walking again", "playing" if mt is not None else "over")
            elif s["jump_t"] is not None:
                s["jump_rise"] = max(s["jump_rise"], bottom - top)
                if s["jump_off"] is None and bottom - top > 10.0:
                    s["jump_off"] = s["pt"] - s["jump_t"]
        if s["flying"] and not flying and s["exit_from"] is None:
            s["exit_from"] = loc
        if s["exit_from"] is not None:
            s["exit_travel"] = ((loc.x - s["exit_from"].x) ** 2 + (loc.y - s["exit_from"].y) ** 2) ** 0.5
        # MREG_TRACE=<parts of case labels, separated by ;>: one line per tick, to look at a seam (the capsule's real step, not its velocity).
        if any(part in label for part in TRACE):
            log("TRACE %s | t %.3f dt %.4f x %.1f z %.1f v %.0f %s %s@%.3f y %.1f yaw %.1f" % (label, s["pt"], dt, loc.x, loc.z, v2,
                "fly" if flying else "walk", mt.get_name() if mt is not None else "-", mpos, loc.y, pawn.get_actor_rotation().yaw))
        s["dvmax"] = max(s["dvmax"], abs(v2 - s["vlast"]))
        s["vlast"] = v2
        in_entry = s["pt"] <= ENTRY_WINDOW
        in_exit = s["flying"] and not flying and s["after"] <= EXIT_WINDOW
        if in_entry:
            s["vmin"] = v2 if s["vmin"] is None else min(s["vmin"], v2)
        feet = [mesh.get_socket_location(bn) for bn in ("ball_l", "ball_r")]
        if s["feet"] is not None and dt > 0.0:
            for k, (f, pf) in enumerate(zip(feet, s["feet"])):
                ground = top if FRONT_X <= f.x <= x1 and f.z > top - 10.0 else 0.0
                planted = f.z - ground < s["rest"][k] + PLANT_MARGIN_CM and abs(f.z - pf.z) / dt < PLANT_MAX_VZ
                if planted and (in_entry or in_exit):
                    s["plant"][k] = (s["plant"][k] or 0.0) + ((f.x - pf.x) ** 2 + (f.y - pf.y) ** 2) ** 0.5
                    key = "slip_in" if in_entry else "slip_out"
                    s[key] = max(s[key], s["plant"][k])
                else:
                    s["plant"][k] = None
        s["feet"] = feet
        if s["ended"] and s["endt"] < 0.5:
            s["endt"] += dt
            z = pawn.get_actor_location().z
            if s["lastz"] is not None:
                s["pop"] = max(s["pop"], abs(z - s["lastz"]))
            s["lastz"] = z
        if flying or (s["flying"] and s["after"] < 0.3):
            sp = {bn: mesh.get_socket_location(bn) for bn in SEG_BONES}
            s["spine"].append(sp["spine_02"].z - loc.z)
            for (ba, bb, rad, group) in SEGS:
                pa, pb = sp[ba], sp[bb]
                for fr in (0.0, 0.25, 0.5, 0.75, 1.0):
                    q = V(pa.x + (pb.x - pa.x) * fr, pa.y + (pb.y - pa.y) * fr, pa.z + (pb.z - pa.z) * fr)
                    e = rad - signed_dist(q, box)
                    cur = s["seg"].get(group)
                    if e > 0.0 and mpos >= 0 and (cur is None or e > cur[0]):
                        s["seg"][group] = (e, mpos, ba)
        if s["pt"] > CASE_TIMEOUT:
            finish_case(s, label, False, "timed out after %.0f s" % CASE_TIMEOUT)
            s["i"], s["phase"], s["pt"] = s["i"] + 1, "teleport", 0.0
        elif s["flying"] and s["after"] >= 1.5 and not (ai and ai.is_any_montage_playing()):
            if s["jump_t"] is not None:
                log("JUMP %s | pressed %.2f s after the top (%s) | %s | highest %.1f cm above the top" % (label, s["jump_t"] - (s["on_top"] or 0.0), s["jump_mode"],
                    "no jump" if s["jump_off"] is None else "left the ground %.2f s after the press" % s["jump_off"], s["jump_rise"]))
            if max(s["spine"]) - min(s["spine"]) < FROZEN_CM:
                could_not_run(s, "the skeleton did not animate, so nothing was measured")
                return
            evaluate(s, label, top, x1, is_mantle, pawn, mesh)
            s["i"], s["phase"], s["pt"] = s["i"] + 1, "teleport", 0.0


builtins.MREG["handle"] = unreal.register_slate_post_tick_callback(tick)
