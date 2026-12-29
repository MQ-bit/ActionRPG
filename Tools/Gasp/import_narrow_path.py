"""Narrow path clips (ledge walk, gap side step, balance beam) from the traversal pack -> the project's Manny for UARGA_NarrowPath (headless editor `py`). Logs "[NP]".
LEDGE_HANG_SRC: see pack_clips.py. The A_NarrowPath_* clips are always baked again. In the pack a ledge or gap has its wall on the right; the _Mirror twins have it on the left. On the beam the left foot is ahead at the start, in the twins the right one."""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pack_clips import E, WORLD, log, mix, pose_at, put_root, read_frames, retarget_clips, smooth, start, start_at, write, write_mirror

OUT = "/Game/Parkour/NarrowPath/A_NarrowPath_"
# The left set only gives the pose a turn ends in: its leave clip is 19 cm shorter, and its clips join less well.
CLIPS = {
    "LedgeEnter": "Traversal_LedgeWalk_Right_Start",
    "LedgeIdle": "Traversal_LedgeWalk_Right_Idle",
    "LedgeIdleLeft": "Traversal_LedgeWalk_Left_Idle",
    "LedgeStep": "Traversal_LedgeWalk_Right_Loop",
    "LedgeCornerIn": "Traversal_LedgeWalk_Right_90Degrees_InsideCorner",
    "LedgeCornerOut": "Traversal_LedgeWalk_Right_90Degrees_OutwardCorner",
    "LedgeLeave": "Traversal_LedgeWalk_Right_End",
    "GapEnter": "Traversal_NarrowSpace_SideStep_Start",
    "GapStep": "Traversal_NarrowSpace_SideStep_Loop",
    "GapStepBack": "Traversal_NarrowSpace_SideStep_BackwardLoop",
    "GapLeave": "Traversal_NarrowSpace_SideStep_End",
    "GapLeaveBack": "Traversal_NarrowSpace_SideStep_Cancel",
    "BeamEnter": "Traversal_BalanceBeam_Forward_Start",
    "BeamIdle": "Traversal_BalanceBeam_Idle",
    "BeamStep": "Traversal_BalanceBeam_Forward_LoopFast",
    "BeamTurn": "Traversal_BalanceBeam_Turn_180",
    "BeamLeave": "Traversal_BalanceBeam_Forward_End",
}
# 0.27 s; the body hardly moves, only the root turns. Then it rests: a step may take over 0.05 s before the end, and the root has to be around by then.
LEDGE_TURN_FRAMES = 8
LEDGE_REST_FRAMES = 2
GAP_IDLE_FRAMES = 30

# How far the root goes (cm forward, cm right) and turns (degrees), for the constants in ARNarrowPath.h.
EXPECTED = {
    "LedgeEnter": (97.0, 29.8, 0),
    "LedgeIdle": (0, 0, 0),
    "LedgeStep": (39.4, 0, 0),
    "LedgeTurn": (0, 0, 180),
    "LedgeCornerIn": (50.8, -45.2, -90),
    "LedgeCornerOut": (50.8, 45.2, 90),
    "LedgeLeave": (61.6, -29.8, 0),
    "GapEnter": (69.4, -1.8, 0),
    "GapIdle": (0, 0, 0),
    "GapStep": (42.5, 0, 0),
    "GapStepBack": (-42.5, 0, 0),
    "GapLeave": (46.6, 1.8, 0),
    "GapLeaveBack": (-69.4, 1.8, 0),
    "BeamEnter": (51.7, -0.8, 0),
    "BeamIdle": (0, 0, 0),
    "BeamStep": (76.7, 0, 0),
    "BeamTurn": (0, 0, 180),
    "BeamLeave": (174.1, 0.8, 0),
}
TOLERANCE_CM = 2.0
TOLERANCE_DEGREES = 1.0


def check(role, clip, side):
    """side: -1 for a mirrored twin, which goes and turns the other way."""
    root = lambda time: E.get_bone_pose(pose_at(clip, time), "root", WORLD)
    length = clip.get_play_length()
    way = root(length).multiply(root(0.0).inverse())
    # Manny faces +Y, so its right is -X.
    forward, right, yaw = way.translation.y, -way.translation.x, way.rotation.rotator().yaw
    name = role if side > 0 else role + "_Mirror"
    log("%s %.3f s, root goes %.1f forward, %.1f right, turns %.1f" % (name, length, forward, right, yaw))
    want_forward, want_right, want_yaw = EXPECTED[role]
    off = abs((yaw - want_yaw * side + 180.0) % 360.0 - 180.0)
    if abs(forward - want_forward) > TOLERANCE_CM or abs(right - want_right * side) > TOLERANCE_CM or off > TOLERANCE_DEGREES:
        log("CHECK FAIL %s should go %.1f forward, %.1f right, turn %.1f" % (name, want_forward, want_right * side, want_yaw * side))


def turned(root, degrees):
    return unreal.Transform(unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, degrees)).multiply(root)


def ledge_turn():
    """From the idle with the wall on the right to the one with it on the left: the root turns around under a body that keeps its back to the wall."""
    first = read_frames("LedgeIdle")[0]
    last = read_frames("LedgeIdleLeft")[0]
    root = first["root"]
    start_at([last], turned(root, 180))
    put_root(last, root)
    frames = []
    for index in range(LEDGE_TURN_FRAMES + 1):
        weight = index / LEDGE_TURN_FRAMES
        frame = mix(first, last, smooth(weight))
        put_root(frame, turned(root, 180 * weight))
        frames.append(frame)
    return frames + frames[-1:] * LEDGE_REST_FRAMES


def beam_turn():
    """On the spot: the warp scales the root's way, and the pack's 1.4 cm would become a jump."""
    frames = read_frames("BeamTurn")
    at = frames[0]["root"].translation
    for frame in frames:
        put_root(frame, unreal.Transform(at, frame["root"].rotation.rotator(), frame["root"].scale3d))
    return frames


def bake():
    made = {
        "LedgeTurn": ("LedgeIdle", ledge_turn),
        "BeamTurn": ("BeamTurn", beam_turn),
        # The pack has no idle for the gap: the body waits in the pose its steps start and end in.
        "GapIdle": ("GapStep", lambda: read_frames("GapStep")[:1] * (GAP_IDLE_FRAMES + 1)),
    }
    for role in EXPECTED:
        like, frames = made.get(role, (role, lambda: read_frames(role)))
        check(role, write(OUT + role, like, frames()), 1)
        check(role, write_mirror(OUT + role), -1)


def run():
    retarget_clips(CLIPS)
    bake()
    log("DONE")


start("NP", run)
