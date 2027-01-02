"""Clips of the trial hold wall (ADR-99) from the traversal pack: the pack's own poses, with the hands pinned to the holds and the leaps shortened (headless editor `py`).
Logs "[HW]", with the values for the clip lists of UARGA_HoldWall. LEDGE_HANG_SRC: see pack_clips.py."""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_leap_swing import READY_IN, READY_MIX_IN, ready
from import_ledge_hang import LEG_SIZES, bend_limb, fingertip, from_root, held, leap_frames, reach, sample, shift_body
from pack_clips import FPS, log, mix, put_root, read_clip, read_frames, retarget_clips, smooth, start as run_in_editor, write, write_mirror

OUT = "/Game/Parkour/HoldWall/A_HoldWall_"
WALL_CLIMB = "Traversal_Wall_Climb_"
# The clip of the pack, and how far it goes right and up (cm).
STEPS = {
    "Up_LeftHand": (0, 67), "Up_RightHand": (0, 67), "Down_LeftHand": (0, -67), "Down_RightHand": (0, -67),
    "Left": (-103, 0), "Right": (103, 0), "Left_HalfDistance": (-51, 0), "Right_HalfDistance": (51, 0),
    "UpLeft": (-51, 51), "UpRight": (51, 51), "DownLeft": (-51, -51), "DownRight": (51, -51),
}
CLIPS = {"Wall" + name.replace("_", ""): WALL_CLIMB + name for name in STEPS}
CLIPS.update({
    "BracedIdle": WALL_CLIMB + "4Limbs_Hold_Idle",
    "BracedClimb": "Traversal_Climb_End_toCliffTop",
    "WallStartfromStanding": WALL_CLIMB + "Start_fromStanding",
    "WallEndtoStanding": WALL_CLIMB + "End_toStanding",
    "WallJumpInPlace": "Traversal_Movement_Jump_InPlace_to_Wall_Climb_4Limbs_Hold_Idle",
    "WallStartJumpfromRunning": WALL_CLIMB + "Start_Jump_fromRunning",
    "LeapUp": "Traversal_Climb_Leap_Up",
    "LeapDown": "Traversal_Climb_ReleaseGrip_Recover_Hold",
    "LeapLeft": "Traversal_Climb_Leap_Left",
    "LeapRight": "Traversal_Climb_Leap_Right",
})
# The wall behind the holds, in front of the root (cm): ARHoldWall::HoldDistance + HoldDepth.
WALL = 43.0
# See LEAPS in import_ledge_hang.py.
LEAPS = {
    "LeapUp": ((0.0, 0.3, 0.6, 1.0), "b", "l", (0, 0, 134), 0, 11, 3, 6),
    "LeapDown": ((0.2, 0.2, 0.4, 0.55), "b", "b", (0, 0, -134), 0, 12, 9, 11),
    "LeapLeft": ((0.2, 0.767, 1.033, 1.333), "r", "l", (180, 0, 0), 0, 11, 9, 6),
    "LeapRight": ((0.2, 0.767, 1.033, 1.333), "l", "r", (-180, 0, 0), 0, 11, 9, 6),
}
# After a side leap the hips swing on past the hold and come back over so many frames.
SWING = 11
# A hand counts as on its hold while it is this near (cm); it leaves and comes over so many frames.
ON_HOLD, EASE = 4.0, 3
# The jump onto the wall: its last frame on the floor, and the first with both hands on the hold.
TAKEOFF, CAUGHT = 13, 20
# The same for the run up the wall, whose hands come in more slowly.
RUN_TAKEOFF, RUN_CAUGHT, RUN_ON_HOLD = 12, 26, 9.0
# The run to a hold that a stand reaches too is the run up to its take-off and then the grab from a stand, from this frame of it on; they mix over so many frames, and the body is at the hold after so many.
LOW_FROM, LOW_MIX, LOW_CAUGHT = 6, 5, 8
# A foot this near (cm) to where it starts or ends stands there, and so does one that stays within STANDS of a place for so many frames on the way.
FOOT_ON, STANDS, STANDS_FOR = 8.0, 3.0, 4
# The next step starts so many frames before the end of one (ChainSeconds in ARGA_HoldWall.cpp); the root eases to its end over so many before that.
CHAIN, SETTLE = 3, 6
# In a full side step the feet of the pack cross a metre in a tenth of a second. When each leaves and stands instead (frames): one after the other, all through the step.
SIDE_FEET = {"Left": {"l": (5, 13), "r": (11, 19)}, "Right": {"r": (5, 13), "l": (11, 19)}}


def world(frame, bone):
    return from_root(frame, bone).multiply(frame["root"]).translation


def pin_hands(frames, idle, first, last, near=ON_HOLD):
    """Keeps each hand where the idle has it at the root first until it leaves, and at the root last once it has come. None: no hold there."""
    for hand in "lr":
        at = [world(frame, "middle_03_" + hand) for frame in frames]
        holds = [root and root.transform_location(fingertip(idle, hand)) for root in (first, last)]
        # The pack's own hold, which may be a little off: how far the hand is from where it starts and ends.
        leaves = next((i for i, p in enumerate(at) if (p - at[0]).length() > near), len(at))
        comes = next((len(at) - i for i, p in enumerate(reversed(at)) if (p - at[-1]).length() > near), 0)
        for index, frame in enumerate(frames):
            old = 1.0 - smooth((index - leaves + EASE) / EASE) if holds[0] else 0.0
            new = smooth((index - comes + EASE) / EASE) if holds[1] else 0.0
            hold, weight = (holds[1], new) if new > old else (holds[0], old)
            if weight > 0:
                target = frame["root"].inverse_transform_location(hold)
                now = fingertip(frame, hand)
                reach(frame, hand, now + (target - now) * weight)
    return frames


def report(name, frames):
    speed = [(world(b, "pelvis") - world(a, "pelvis")).length() * FPS for a, b in zip(frames, frames[1:])]
    deep = max((world(f, bone).y - frames[0]["root"].translation.y + size - WALL, bone, i) for i, f in enumerate(frames) for bone, size in LEG_SIZES.items())
    go = frames[-1]["root"].translation - frames[0]["root"].translation
    log("%s %.3f s goes %.0f right %.0f in %.0f up, legs in the wall %.1f cm (%s, frame %d), hips at most %.0f cm/s" % (name, (len(frames) - 1) / FPS, -go.x, go.y, go.z, *deep, max(speed)))


def foot_times(frames):
    """For FARHoldMove, per foot: (when it leaves, when it stays) in s, and where it stands in between: [(from, to, (inward, right, up) of its ball)], up from the floor and the others from the last root."""
    last, out = frames[-1]["root"].translation, {}
    for side in "lr":
        at = [world(frame, "ball_" + side) for frame in frames]
        leaves = next(i for i, p in enumerate(at) if (p - at[0]).length() > FOOT_ON) - 1
        stays = len(at) - next(i for i, p in enumerate(reversed(at)) if (p - at[-1]).length() > FOOT_ON)
        stands, index = [], leaves + 1
        while index < stays:
            end = index
            while end + 1 < stays and (at[end + 1] - at[index]).length() <= STANDS:
                end += 1
            if end - index >= STANDS_FOR:
                stands.append((index, end))
                index = end
            index += 1
        places = [(a / FPS, b / FPS, (at[(a + b) // 2].y - last.y, last.x - at[(a + b) // 2].x, at[(a + b) // 2].z)) for a, b in stands]
        out[side] = ((leaves / FPS, stays / FPS), places)
    return out


def slow_feet(frames, times):
    """Each foot takes the pack's own way, but leaves and stands at times; the body goes as before."""
    for side, (leaves, stays) in times.items():
        (begins, ends), _ = foot_times(frames)[side]
        foot, places = "foot_" + side, []
        for index in range(len(frames)):
            marks = ((0, 0), (leaves, begins * FPS), (stays, ends * FPS), (len(frames) - 1, len(frames) - 1))
            (a, was_a), (b, was_b) = next(pair for pair in zip(marks, marks[1:]) if index <= pair[1][0])
            there = sample(frames, (was_a + (was_b - was_a) * (index - a) / (b - a)) / FPS)
            places.append((from_root(there, foot).multiply(there["root"]), from_root(there, "calf_" + side).translation - from_root(there, "thigh_" + side).translation))
        for frame, (place, knee) in zip(frames, places):
            put_foot(frame, side, place.multiply(frame["root"].inverse()), knee)
    return frames


def put_foot(frame, side, place, knee=None):
    """Bends the leg so that the foot is at place, seen from the root. knee: see side of bend_limb."""
    foot, ground = "foot_" + side, frame["ik_foot_root"]
    target = frame["ik_foot_" + side].multiply(ground).multiply(from_root(frame, foot).inverse())
    bend_limb(frame, ["pelvis", "thigh_" + side, "calf_" + side, foot], place.translation, place.rotation, knee)
    frame["ik_foot_" + side] = target.multiply(from_root(frame, foot)).multiply(ground.inverse())


def ground_at_root(frames):
    """Foot placement takes ik_foot_root for the ground: it goes with the root, and the feet stay where they are."""
    for frame in frames:
        ground = frame["ik_foot_root"]
        for bone in ("ik_foot_l", "ik_foot_r"):
            frame[bone] = frame[bone].multiply(ground)
        frame["ik_foot_root"] = unreal.Transform()


def save(name, like, frames, mirrored=False):
    ground_at_root(frames)
    write(OUT + name, like, frames)
    report(name, frames)
    if mirrored:
        write_mirror(OUT + name)


def settle_root(frames, there):
    """The capsule stands against the wall, so the root goes straight in y and only the body nears it in the middle of a step.
    It is at its end from the frame there on: what the game leaves over after the warp would carry the hands past the hold."""
    first, last = frames[0]["root"].translation, frames[-1]["root"].translation
    for index, frame in enumerate(frames):
        root, done = frame["root"], smooth((index - there + SETTLE) / SETTLE)
        at = root.translation + (last - root.translation) * done
        at.y = first.y + (last.y - first.y) * min(index / there, 1.0)
        put_root(frame, unreal.Transform(at, root.rotation.rotator(), root.scale3d))
    return frames


def still_root(frames, idle, rise):
    """The root stays on the floor; the body rises by rise (cm) as the hands take over, so that the pose at the hold is the idle's."""
    first = frames[0]["root"]
    for index, frame in enumerate(frames):
        put_root(frame, first)
        shift_body(frame, unreal.Vector(0, 0, rise * smooth(index / (len(frames) - 1))))
    return frames


def low_run(run, grab):
    """Off the floor with one foot and onto the holds with the other. grab: the grab from a stand whose foot on the floor is the one that the run takes off from."""
    last = run[RUN_TAKEOFF]["root"].translation.copy()
    speed = last - run[RUN_TAKEOFF - 1]["root"].translation
    way = run[-1]["root"].translation.y - last.y
    frames = run[:RUN_TAKEOFF + 1]
    for index in range(1, len(grab) - LOW_FROM):
        part = min(index / LOW_CAUGHT, 1.0)
        root = run[-1]["root"]
        at = unreal.Vector(root.translation.x, last.y + speed.y * LOW_CAUGHT * part * (1 - part) ** 2 + way * part * part * (3 - 2 * part), last.z)
        frame = mix(run[RUN_TAKEOFF + index], grab[LOW_FROM + index], smooth(index / LOW_MIX)) if index < LOW_MIX else grab[LOW_FROM + index]
        frame["root"] = unreal.Transform(at, root.rotation.rotator(), root.scale3d)
        frames.append(frame)
    return frames


def swing_on(after, idle):
    """What the body does from the catch of a side leap on (settle of leap_frames): in the shortened leap the pack's own end stops it within two frames."""
    def settle(body, landing):
        caught, rests = held(body(0.0), after, idle)["pelvis"].translation.copy(), idle["pelvis"].translation.copy()
        frames = []
        for index in range(SWING + 1):
            part = index / SWING
            frame = mix(body(index / FPS), idle, smooth(part))
            at = caught + (rests - caught) * smooth(part) + landing * (SWING / FPS * part * (1 - part) ** 2)
            shift_body(frame, at - frame["pelvis"].translation)
            frames.append(frame)
        return frames, 0
    return settle


def wait_for_leap(name, idle):
    """The pose before a side leap, with both feet where they stand, and the leap out of it."""
    times, *how, _, mix_out = LEAPS[name]
    waiting, wound_up = ready(name, LEAPS[name], idle, WALL)
    for side in "lr":
        for frame in waiting:
            put_foot(frame, side, from_root(idle, "foot_" + side))
    leap = leap_frames(name, ((wound_up, *times[1:]), *how, READY_MIX_IN, mix_out), idle, swing_on(how[1], idle), out_of=waiting[READY_IN], wall=WALL)
    in_air = next(i for i, frame in enumerate(leap) if (frame["root"].translation - leap[0]["root"].translation).length() > 0.1)
    for side in "lr":
        for frame in leap[:in_air]:
            put_foot(frame, side, from_root(idle, "foot_" + side))
    save("Ready" + name[len("Leap"):], name, waiting)
    save("Ready" + name, name, leap)


def bake():
    idle = read_frames("BracedIdle")
    save("Idle", "BracedIdle", idle)
    idle = idle[0]
    for name in STEPS:
        like = "Wall" + name.replace("_", "")
        frames = read_frames(like)
        settle_root(frames, len(frames) - 1 - CHAIN)
        slow_feet(frames, SIDE_FEET.get(name, {}))
        save(name.replace("_", ""), like, pin_hands(frames, idle, frames[0]["root"], frames[-1]["root"]))

    frames = read_frames("WallStartfromStanding")
    low = frames[-1]["root"].translation.z - frames[0]["root"].translation.z
    still_root(frames, idle, -low)
    save("Start", "WallStartfromStanding", pin_hands(frames, idle, None, frames[-1]["root"]), True)
    frames = read_frames("WallEndtoStanding")
    low = frames[-1]["root"].translation.z - frames[0]["root"].translation.z
    still_root(frames, idle, -low)
    save("End", "WallEndtoStanding", pin_hands(frames, idle, frames[0]["root"], None), True)

    frames = read_frames("WallJumpInPlace")
    first, last = frames[0]["root"], frames[-1]["root"]
    settle_root(frames, CAUGHT)
    for index, frame in enumerate(frames):
        # The root crouches with the body, and the capsule cannot go into the floor. A copy: written through the frame, the body would rise with the root.
        at = frame["root"].translation.copy()
        at.z = min(max(at.z, first.translation.z), last.translation.z) if index > TAKEOFF else first.translation.z
        put_root(frame, unreal.Transform(at, first.rotation.rotator(), first.scale3d))
    save("Jump", "WallJumpInPlace", pin_hands(frames, idle, None, last), True)

    frames = read_frames("WallStartJumpfromRunning")
    last = frames[-1]["root"]
    for index, frame in enumerate(frames):
        # The capsule runs on along the floor while the body sinks and sways, and goes up evenly after the take-off.
        at, up = frame["root"].translation.copy(), (index - RUN_TAKEOFF - 1) / (RUN_CAUGHT - RUN_TAKEOFF - 1)
        at.x, at.z = last.translation.x, last.translation.z * smooth(up)
        at.y += (last.translation.y - at.y) * smooth((index - RUN_CAUGHT + SETTLE) / SETTLE)
        put_root(frame, unreal.Transform(at, last.rotation.rotator(), last.scale3d))
    save("Run", "WallStartJumpfromRunning", pin_hands(frames, idle, None, last, RUN_ON_HOLD), True)
    frames = low_run(frames, read_clip(OUT + "Start_Mirror"))
    save("RunLow", "WallStartJumpfromRunning", pin_hands(frames, idle, None, frames[-1]["root"]), True)

    frames = read_frames("BracedClimb")
    save("Top", "BracedClimb", frames, True)

    for name, how in LEAPS.items():
        up_down = name in ("LeapUp", "LeapDown")
        save(name, name, leap_frames(name, how, idle, None if up_down else swing_on(how[2], idle), wall=WALL), up_down)
        if not up_down:
            wait_for_leap(name, idle)


def run():
    retarget_clips(CLIPS)
    bake()
    log("DONE")


if __name__ == "__main__":
    run_in_editor("HW", run)
