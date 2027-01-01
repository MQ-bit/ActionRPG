"""The leap to a side that catches with one hand: the other slips, and the body swings on under the hand that holds (headless editor `py`). Logs "[LS]".
LEDGE_HANG_SRC: see pack_clips.py. Needs the clips of import_ledge_hang.py. Logs the times for the SideLeap* values of UARGA_LedgeHang."""
import math
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_ledge_hang import LEAPS, LEG_SIZES, OUT as HANG, RETURN, WALL, fingertip, from_root, held, leap_frames, reach, shift_body
from pack_clips import FPS, carriers, log, mix, read_clip, read_frames, retarget_clips, smooth, start as run_in_editor, write

OUT = "/Game/Parkour/LedgeHang/Swing/A_LedgeHang_Swing"
SLIPS = {"Slip%s%s" % (hand, part): "Traversal_Climb_%sHand_GripSlip_%s" % (hand, part) for hand in ("Left", "Right") for part in ("Start", "Loop", "End")}
# The leap starts late in the pack's clip, past most of its crouch (s).
START = 0.47
MIX_IN = 8
# Both hands pull for so many frames before the one that catches lets go.
PULLS = 2
# Of the slip (frames): where its start begins, how much of its loop and end play, and over how many the leap goes over into it and it into the idle.
SLIP_FROM, SLIP_LOOP, SLIP_END = 6, 12, 4
MIX_SLIP, MIX_IDLE = 12, 15
# The hips go on as a pendulum under the hand: seconds there and back, and how much of its speed it loses a second, while the arm takes the landing up and after that.
PERIOD, TAKE_UP, TAKES_UP, DAMPING = 2.1, 0.5, 0.9, 2.6
# How much more the legs swing than the body, and how much later (s).
LEGS, LEGS_LATE = 0.7, 0.13
SETTLED = 2.1
# A hand stays flat on the edge while the body turns under it, except for this part.
WRIST = 0.25


def turn_about(at, pivot, degrees):
    """at, turned around the line through pivot that goes into the wall."""
    half = math.radians(degrees) / 2
    turn = unreal.Transform(unreal.Vector(0, 0, 0), unreal.Quat(0, math.sin(half), 0, math.cos(half)).rotator())
    return at.multiply(unreal.Transform(pivot * -1.0)).multiply(turn).multiply(unreal.Transform(pivot))


def lean(frame, hand):
    """How far (degrees) the hips are to the right of where they would be straight under the hand, and how far away (cm)."""
    way = from_root(frame, "pelvis").translation - fingertip(frame, hand)
    return math.degrees(math.atan2(-way.x, -way.z)), math.hypot(way.x, way.z)


def pendulum(begins, speed, rests):
    """The lean (degrees) in every frame of a body that catches at begins with speed (degrees/s) and comes to rest at rests."""
    steps, at, out = 16, begins - rests, []
    for index in range(round(SETTLED * FPS) + 1):
        fades = smooth((SETTLED - index / FPS) / 0.6)
        out.append(rests + at * fades)
        for _ in range(steps):
            loss = TAKES_UP if index / FPS < TAKE_UP else DAMPING
            speed -= ((2 * math.pi / PERIOD) ** 2 * at + loss * speed) / FPS / steps
            at += speed / FPS / steps
    return out


def swing(frame, idle, hand, to, legs, both):
    """Turns the body under the hand until it leans as far as to, and the legs by legs on top (degrees); both: how much (0 to 1) the other hand holds as well."""
    other = "l" if hand == "r" else "r"
    turn = to - lean(frame, hand)[0]
    flat = {h: from_root(frame, "hand_" + h) for h in "lr"}
    pivot = fingertip(idle, hand) + (fingertip(idle, other) - fingertip(idle, hand)) * (0.5 * both)
    for bone in carriers(frame):
        frame[bone] = turn_about(frame[bone], pivot, turn)
    pelvis = frame["pelvis"]
    for thigh in ("thigh_l", "thigh_r"):
        at = from_root(frame, thigh)
        frame[thigh] = turn_about(at, at.translation, legs).multiply(pelvis.inverse())
    for h, holds in ((hand, 1.0), (other, both)):
        now = from_root(frame, "hand_" + h)
        keep = unreal.MathLibrary.t_lerp(now, flat[h], holds * (1 - WRIST), unreal.LerpInterpolationMode.QUAT_INTERP)
        keep.translation = now.translation
        frame["hand_" + h] = keep.multiply(from_root(frame, "lowerarm_" + h).inverse())


def hold_on(frame, idle, hands):
    """Keeps the fingers of each (hand, how much it holds) on the edge. Where an arm is too short for that, it pulls the body along the wall."""
    for hand, holds in hands:
        upper, lower, palm = (from_root(frame, bone + hand).translation for bone in ("upperarm_", "lowerarm_", "hand_"))
        way = palm + fingertip(idle, hand) - fingertip(frame, hand) - upper
        arm = ((lower - upper).length() + (palm - lower).length()) * 0.99
        along = unreal.Vector(way.x, 0, way.z)
        short = along.length() - math.sqrt(max(0.0, arm * arm - way.y * way.y))
        if short > 0:
            shift_body(frame, along.normal() * (short * holds))
    for hand, holds in hands:
        now = fingertip(frame, hand)
        reach(frame, hand, now + (fingertip(idle, hand) - now) * holds)


def bake(side, idle):
    name, slips = ("Right", "SlipLeft") if side > 0 else ("Left", "SlipRight")
    (_, off, on, end), before, after, way, turn, air, _, mix_out = LEAPS["Leap" + name]
    slip = read_frames(slips + "Start")[SLIP_FROM:] + read_frames(slips + "Loop")[1:SLIP_LOOP + 1] + read_frames(slips + "End")[1:SLIP_END + 1]
    # The free hand is back once the idle has taken over enough to bring it up.
    hand_off = len(slip) + 2

    def settle(body, landing):
        begins, arm = lean(held(body(0.0), after, idle), after)
        rests = lean(idle, after)[0]
        along = -landing.x * math.cos(math.radians(begins)) + landing.z * math.sin(math.radians(begins))
        leans = pendulum(begins, math.degrees(along / arm), rests)
        log("%s leans at the catch %.0f, farthest %.0f, back to %.0f, rests at %.0f degrees" % (name, begins, *((max(leans), min(leans[15:])) if side > 0 else (min(leans), max(leans[15:]))), rests))
        frames = []
        for index, to in enumerate(leans):
            frame = mix(slip[min(index, len(slip) - 1)], idle, smooth((index - len(slip) + 4) / MIX_IDLE))
            if index < MIX_SLIP:
                frame = mix(body(index / FPS), frame, smooth(index / MIX_SLIP))
            frame = held(frame, after, idle)
            late = leans[max(0, index - round(LEGS_LATE * FPS))]
            swing(frame, idle, after, to, LEGS * (late - rests) * smooth(index / 8), smooth((index - hand_off) / RETURN))
            frames.append(frame)
        return frames, hand_off

    frames = leap_frames("Leap" + name, ((START, off, on, end), before, after, way, turn, air, MIX_IN, mix_out), idle, settle, PULLS)
    other = "l" if after == "r" else "r"
    for index, frame in enumerate(frames[-round(SETTLED * FPS) - 1:]):
        hold_on(frame, idle, ((other, smooth((index - hand_off) / RETURN)), (after, 1.0)))
    write(OUT + name, "Leap" + name, frames)
    report(name, frames, idle, after, other, hand_off)


def report(name, frames, idle, after, other, hand_off):
    world = lambda frame, bone: from_root(frame, bone).multiply(frame["root"]).translation
    comes = len(frames) - 1 - round(SETTLED * FPS)
    speed = [(world(b, "pelvis") - world(a, "pelvis")) * FPS for a, b in zip(frames, frames[1:])]
    log("%s catches at %.3f s, the other hand at %.3f s" % (name, comes / FPS, (comes + hand_off + RETURN) / FPS))
    log("%s hips aside cm/s: %s" % (name, " ".join("%.0f" % v.x for v in speed)))
    log("%s hips up cm/s: %s" % (name, " ".join("%.0f" % v.z for v in speed)))
    off = lambda frame, hand: (fingertip(frame, hand) - fingertip(idle, hand)).length()
    for hand, since in ((after, comes), (other, comes + hand_off + RETURN)):
        log("%s hand_%s off its hold from frame %d on, worst %.1f cm at frame %d" % (name, hand, since, *max((off(f, hand), i) for i, f in enumerate(frames) if i >= since)))
    deep = [(max((from_root(f, bone).translation.y + size - WALL, bone) for bone, size in LEG_SIZES.items()), i) for i, f in enumerate(frames)]
    log("%s legs in the wall: %s" % (name, ", ".join("%s %.1f cm at frame %d" % (d[1], d[0], i) for d, i in sorted(deep, reverse=True)[:5])))
    local = lambda frame, bone: from_root(frame, bone).translation - from_root(frame, "pelvis").translation
    steps = [(max(((local(b, bone) - local(a, bone)).length(), bone) for bone in ("hand_l", "hand_r", "foot_l", "foot_r", "head")), i) for i, (a, b) in enumerate(zip(frames, frames[1:]))]
    log("%s largest joint steps against the hips: %s" % (name, ", ".join("%s %.0f cm at frame %d" % (s[1], s[0], i) for s, i in sorted(steps, reverse=True)[:4])))


def run():
    retarget_clips(SLIPS)
    idle = read_clip(HANG + "Idle")[0]
    for side in (1, -1):
        bake(side, idle)
    log("DONE")


if __name__ == "__main__":
    run_in_editor("LS", run)
