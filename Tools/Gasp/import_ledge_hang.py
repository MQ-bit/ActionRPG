"""Ledge hang clips from the traversal pack -> the project's Manny, baked to the root UARGA_LedgeHang expects (ADR-39; headless editor `py`). Logs "[LH]".
LEDGE_HANG_SRC: see pack_clips.py. The A_LedgeHang_* clips are always baked again."""
import math
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pack_clips import E, FPS, WORLD, carriers, hold_root, join, log, mix, pose_at, put_root, read_frames, retarget_clips, retargeted, smooth, start as run_in_editor, start_at
from pack_clips import write as write_clip, write_mirror

OUT = "/Game/Parkour/LedgeHang/A_LedgeHang_"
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
    "LeapLeft": "Traversal_Climb_Leap_Left",
    "LeapRight": "Traversal_Climb_Leap_Right",
    "LeapUp": "Traversal_Climb_Leap_Up",
    "LeapDown": "Traversal_Climb_ReleaseGrip_Recover_Hold",
    "LeapBack": "Traversal_Climb_Leap_Behind",
}

# The fingers end this far (cm) in front of where the braced idle has them, clear of the wall.
FINGERS_OFF_WALL = 1.5
# Degrees around the fingers: the pack's idle has its knees in the wall.
LEAN_BACK = 3.4

GRAVITY = 980.0
# In front of the root (cm), and how thick a leg is around its joints.
WALL = 33.0
LEG_SIZES = {"calf_l": 7.0, "calf_r": 7.0, "foot_l": 6.0, "foot_r": 6.0, "ball_l": 4.0, "ball_r": 4.0}
PATHS = {}
# The leaps of the pack go twice as far as a person can jump: the hands hold as in the pack, only the way through the air is shorter, and it falls
# with gravity (ADR-49). Seconds of the pack's clip: from, last hand off, first hand on, to; the hand that holds before and after (b: both);
# where the root goes (cm: left, into the wall, up) and turns (degrees); frames in the air; frames to mix from the idle and back to it.
LEAPS = {
    "LeapLeft": ((0.30, 0.767, 1.033, 1.133), "r", "l", (155, 0, 0), 0, 11, 9, 11),
    "LeapRight": ((0.30, 0.767, 1.033, 1.133), "l", "r", (-155, 0, 0), 0, 11, 9, 11),
    "LeapUp": ((0.0, 0.367, 0.633, 0.75), "b", "l", (0, 0, 88), 0, 11, 8, 11),
    "LeapDown": ((0.2, 0.2, 0.4, 0.55), "b", "b", (0, 0, -120), 0, 11, 9, 11),
    # Between walls 265 apart.
    "LeapBack": ((0.30, 0.70, 1.0, 1.133), "l", "r", (0, 2 * WALL - 265, 0), 180, 13, 9, 11),
}
# A hand that was off for longer takes so many frames back to its hold.
RETURN = 9
# Length (s) and how far the root goes (cm: sideways, away from or into the wall, up) for the constants in ARLedgeHang.h.
EXPECTED = {
    "Idle": (None, (0, 0, 0)),
    "Grab": (None, (0, None, 85)),
    "Climb": (1.6, None),
    "Drop": (1.0, None),
    "ShimmyLeft": (1.0, (62, 0, 0)),
    "ShimmyRight": (1.0, (62, 0, 0)),
    "CornerOutLeft": (None, (82, 81, 0)),
    "CornerOutRight": (None, (82, 81, 0)),
    "CornerInLeft": (None, (33, 35, 0)),
    "CornerInRight": (None, (33, 35, 0)),
    "LeapLeft": (None, (155, 0, 0)),
    "LeapRight": (None, (155, 0, 0)),
    "LeapUp": (None, (0, 0, 88)),
    "LeapDown": (None, (0, 0, 120)),
    "LeapBack": (None, (0, 199, 0)),
}
TOLERANCE_CM = 2.0
TOLERANCE_S = 0.03


def grip(path, time=0.0):
    """Between the middle fingers, from the root and as it is turned."""
    pose = pose_at(unreal.load_asset(path), time)
    root = E.get_bone_pose(pose, "root", WORLD)
    at = lambda bone: E.get_bone_pose(pose, bone, WORLD).translation
    return root.rotation.unrotate_vector((at("middle_03_l") + at("middle_03_r")) * 0.5 - root.translation)


def always(_time):
    return 1.0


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


def write(role, like, frames):
    check(role, write_clip(OUT + role, like, frames))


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


def sample(frames, time):
    at = min(max(time * FPS, 0.0), len(frames) - 1.0)
    before = min(int(at), len(frames) - 2)
    return mix(frames[before], frames[before + 1], at - before)


def from_root(frame, bone):
    """The bone's transform in the frame of the root."""
    if bone not in PATHS:
        PATHS[bone] = [str(b) for b in unreal.AnimationLibrary.find_bone_path_to_root(unreal.load_asset(retargeted("Idle")), bone)]
    at = frame[bone]
    for parent in PATHS[bone][1:PATHS[bone].index("root")]:
        at = at.multiply(frame[parent])
    return at


def fingertip(frame, hand):
    """Where the hand's middle finger is, from the root; b: between the two."""
    if hand == "b":
        return (fingertip(frame, "l") + fingertip(frame, "r")) * 0.5
    return from_root(frame, "middle_03_" + hand).translation


def turned(at, old, new):
    """at, turned about its own place as old has to turn to point along new."""
    axis, dot = old.cross(new), old.dot(new)
    turn = unreal.Quat(axis.x, axis.y, axis.z, old.length() * new.length() + dot)
    turn.normalize()
    out = unreal.Transform(unreal.Vector(0, 0, 0), at.rotation.rotator(), at.scale3d).multiply(unreal.Transform(unreal.Vector(0, 0, 0), turn.rotator()))
    out.translation = at.translation
    return out


def reach(frame, hand, tip):
    """Bends the arm so that the fingertip is at tip; the hand keeps its angle."""
    names = [bone + "_" + hand for bone in ("clavicle", "upperarm", "lowerarm", "hand")]
    palm = from_root(frame, names[3])
    bend_limb(frame, names, palm.translation + tip - fingertip(frame, hand), palm.rotation)


def bend_limb(frame, names, target, angle, side=None):
    """Puts the last of names (parent, upper, lower, end) at target with that angle, both from the root; the middle joint goes to that side of the upper one, or stays on its own."""
    clavicle, upper, lower, palm = (from_root(frame, bone) for bone in names)
    a, b = (lower.translation - upper.translation).length(), (palm.translation - lower.translation).length()
    way = target - upper.translation
    length = min(way.length(), (a + b) * 0.995)
    way = way.normal()
    side = side or lower.translation - upper.translation
    bend = side - way * side.dot(way)
    along = (a * a + length * length - b * b) / (2 * length)
    elbow = upper.translation + way * along + bend.normal() * math.sqrt(max(0.0, a * a - along * along))
    new_upper = turned(upper, lower.translation - upper.translation, elbow - upper.translation)
    carried = lower.multiply(upper.inverse()).multiply(new_upper)
    new_lower = turned(carried, palm.multiply(upper.inverse()).multiply(new_upper).translation - carried.translation, upper.translation + way * length - carried.translation)
    new_palm = unreal.Transform(upper.translation + way * length, angle.rotator(), palm.scale3d)
    for bone, new, parent in zip(names[1:], (new_upper, new_lower, new_palm), (clavicle, new_upper, new_lower)):
        frame[bone] = new.multiply(parent.inverse())


def clear_wall(frames, hang, wall=WALL):
    """Moves the body away from the wall where a leg would be in it, evenly over the frames around. hang: the root of a body that hangs on that wall, wall: how far that is in front of it."""
    depth = lambda frame, bone: from_root(frame, bone).multiply(frame["root"]).multiply(hang.inverse()).translation.y
    deep = [max(0.0, max(depth(frame, bone) + size for bone, size in LEG_SIZES.items()) - wall) for frame in frames]
    wide = [max(deep[max(0, i - 3):i + 4]) for i in range(len(deep))]
    for index, frame in enumerate(frames):
        near = [wide[min(max(i, 0), len(wide) - 1)] for i in range(index - 3, index + 4)]
        ends = smooth(index / 4) * smooth((len(frames) - 1 - index) / 4)
        away = hang.rotation.rotate_vector(unreal.Vector(0, -sum(near) / len(near) * ends, 0))
        shift_body(frame, frame["root"].rotation.unrotate_vector(away))


def shift_body(frame, shift):
    for bone in carriers(frame):
        local = frame[bone]
        frame[bone] = unreal.Transform(local.translation + shift, local.rotation.rotator(), local.scale3d)


def held(frame, hand, idle):
    """Moves the body so that the hand is where the idle has it."""
    shift_body(frame, fingertip(idle, hand) - fingertip(frame, hand))
    return frame


def leap(role, idle):
    write(role, role, leap_frames(role, LEAPS[role], idle))


def leap_frames(role, how, idle, settle=None, pulls=None, out_of=None, wall=WALL):
    """The root stands still while a hand holds, and that hand stays where the idle has it. how: see LEAPS.
    settle(body, landing): what the body does from the catch on instead of mixing to the idle, and for how many frames the other hand stays off. body(s) is the clip so long
    after the catch, landing the speed (cm/s) of the hips at the catch. pulls: for how many frames the hand that catches still pulls at the old hold, if it does. out_of: the pose it starts in, if not the idle."""
    (start, off, on, end), before, after, way, turn, air, mix_in, mix_out = how
    first, last = read_frames(role), read_frames(role)
    hold_root(first, first[0]["root"])
    hold_root(last, last[-1]["root"])
    pelvis = lambda time: sample(first, time)["pelvis"].translation
    go = unreal.Vector(*way)
    around = lambda part: unreal.Transform(go * part, unreal.Rotator(0, 0, turn * smooth(part)))
    # What the body does after the leap, seen from where it starts.
    there = lambda at: around(1.0).transform_location(at)
    across = there(held(sample(last, on), after, idle)["pelvis"].translation) - held(sample(first, off) if off > start else dict(idle), before, idle)["pelvis"].translation
    fall = unreal.Vector(0, 0, GRAVITY * air / FPS / 2)
    take_off, landing = across / (air / FPS) + fall, across / (air / FPS) - fall

    def times(a, b, speed):
        """Clip times one frame apart from a to b, slowed down to the speed (cm/s) at that end of the flight where the body is faster."""
        played, at, out = 0.0, a, [(0.0, a)]
        while at < b - 1e-6:
            step = min(1 / 240, b - at)
            fast = (pelvis(at + step) - pelvis(at)).length() / step
            played += step / min(1.0, max(0.3, speed / max(fast, 1.0)))
            at += step
            out.append((played, at))
        count = round(played * FPS)
        return [next(at for when, at in out if when >= min(frame / count * played, played) - 1e-9) for frame in range(count + 1)] if count else [b]

    from_idle = lambda time, frame: mix(out_of or idle, sample(first, time), smooth(frame / mix_in))
    begin = times(start, off, take_off.length())
    out = [held(from_idle(time, index), before, idle) for index, time in enumerate(begin)]
    hand_off = 0
    if settle:
        rest, hand_off = settle(lambda seconds: sample(last, on + seconds), landing)
    else:
        finish = times(on, end, landing.length())
        finish += [end] * max(0, mix_out + 1 - len(finish))
        rest = [held(mix(sample(last, time), idle, smooth((index - len(finish) + 1 + mix_out) / mix_out)), after, idle) for index, time in enumerate(finish)]
    released, caught = out[-1]["pelvis"].translation, there(rest[0]["pelvis"].translation)
    begins, ends = idle["root"], around(1.0).multiply(idle["root"])
    for index in range(1, air):
        part = index / air
        rise = unreal.Vector(0, 0, GRAVITY * (air / FPS) ** 2 * part * (1 - part) / 2)
        frame = from_idle(off + (on - off) * part, len(begin) - 1 + index)
        shift_body(frame, released + (caught - released) * part + rise - frame["pelvis"].translation)
        frame["root"] = begins
        # The capsule goes straight over a gap, but up and down with the body.
        root = around(part)
        root.translation += rise if go.z else rise * 0.0
        put_root(frame, root.multiply(begins))
        out.append(frame)
    for frame in rest:
        frame["root"] = ends
    for frame in out[:len(begin)]:
        frame["root"] = begins
    out += rest
    clear_wall(out, begins, wall)
    if turn:
        clear_wall(out, ends, wall)
    # A hand is on its hold as long as it holds the body, and the other one once it is there; it leaves and comes back over a few frames.
    leaves, comes = len(begin) - 1, len(begin) - 1 + air
    for index, frame in enumerate(out):
        for hand in "lr":
            lets_go, over = (leaves, 4) if before in ("b", hand) else (pulls, 7)
            old_hold = 1.0 - smooth((index - lets_go) / over) if lets_go is not None else 0.0
            new_hold = smooth((index - comes + 4) / 4) if after in ("b", hand) else smooth((index - comes - hand_off) / (RETURN if hand_off else 5))
            weight = max(old_hold, new_hold)
            now = fingertip(frame, hand)
            if weight > 0 and start < off or index > leaves + 4:
                reach(frame, hand, now + (fingertip(idle, hand) - now) * weight)
    log("%s leaves at %.3f s, holds at %.3f s, takes off at %.0f and lands at %.0f cm/s" % (role, (len(begin) - 1) / FPS, (len(begin) - 1 + air) / FPS, take_off.length(), landing.length()))
    return out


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
    for name in ("Idle", "ShimmyLeft", "ShimmyRight", "CornerOutLeft", "CornerOutRight", "CornerInLeft", "CornerInRight"):
        write(name, name, hanging(name))

    to_wall = read_frames("ToBraced")
    move_root(to_wall, offset, always)
    hold_root(to_wall, to_wall[0]["root"])
    lean_back(to_wall, braced, lambda time: 1.0 - smooth((time - 0.15) / 0.35))
    climb = read_frames("BracedClimb")
    start_at(climb, to_wall[0]["root"])
    write("Climb", "BracedClimb", join(to_wall, climb, 18, 0, 6))

    bake_leaps(hanging("Idle")[0])


def bake_leaps(idle):
    for role in LEAPS:
        leap(role, idle)
    for role in ("LeapUp", "LeapDown", "LeapBack"):
        write_mirror(OUT + role)


def run():
    retarget_clips(CLIPS)
    bake()
    log("DONE")


if __name__ == "__main__":
    run_in_editor("LH", run)
