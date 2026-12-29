"""Ledge hang clips from the traversal pack -> the project's Manny, baked to the root UARGA_LedgeHang expects (ADR-39; headless editor `py`). Logs "[LH]".
LEDGE_HANG_SRC: see pack_clips.py. The A_LedgeHang_* clips are always baked again."""
import math
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pack_clips import E, FPS, WORLD, carriers, faster, hold_root, join, log, pose_at, read_frames, retarget_clips, retargeted, smooth, start, start_at
from pack_clips import write as write_clip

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
}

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
    retarget_clips(CLIPS)
    bake()
    log("DONE")


start("LH", run)
