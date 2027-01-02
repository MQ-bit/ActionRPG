"""Clips of the trial bar swing (ADR-108) from the traversal pack, both hands pinned to the bar (headless editor `py`). Logs "[BS]", with the places for ARBarSwing. LEDGE_HANG_SRC: see pack_clips.py."""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_ledge_hang import bend_limb, from_root, sample, shift_body
from pack_clips import FPS, log, mix, read_frames, retarget_clips, save as save_asset, smooth, start as run_in_editor, write, write_mirror

OUT = "/Game/Parkour/BarSwing/A_BarSwing_"
PACK = "Traversal_BarSwing_ForwardAcross_"
CLIPS = {"Bar" + name.replace("_", ""): PACK + name for name in
         ("WholeSequence", "SwingLoop", "HangingIdle", "Hanging_To_SwingJump", "KipUpIdle_JumpUpTo_NextBar")}
# Frames of the whole sequence: the arms come up, both hands hold, the hands open, and the legs reach for a floor that may not be there yet.
REACH, HOLD, OPEN, LAND = 18, 30, 42, 57
# The clip of the catch ends here, and the next one starts so many frames earlier: both show the same pose while they mix.
DECIDE, CHAIN = 39, 3
# The same place in the swing that goes back and forth is so many frames earlier than in the whole; it takes over from DECIDE on and dies down in SETTLE.
LOOP_BEHIND, SETTLE = 31, 78
# Out of the hang: the clip starts here; at the back of the swing it jumps to full speed, so the frames from there to the bottom take so many; the hands open at the pose OPEN of the whole.
OFF_FROM, OFF_BACK, OFF_BOTTOM, OFF_TAKES, OFF_OPEN = 4, 18, 24, 12, 29
# The pack gains and loses up to five times gravity from one frame to the next: each frame is mixed with those around it so often.
SOFT = 4
# The jump up to a bar overhead: from here on, and both hands hold.
STILL_FROM, STILL_HOLD = 12, 20
# After the hands open the clip goes on for so many frames under the next one.
TAIL = 3
# The body comes to the bar and leaves it over so many, and the fingers close and open.
EASE, CLOSE = 6, 3
FINGERS = ("thumb_", "index_", "middle_", "ring_", "pinky_")


def world(frame, bone):
    return from_root(frame, bone).multiply(frame["root"])


def center(a, b, c):
    """Of the circle through three joints of a finger."""
    u, v = b - a, c - a
    n = u.cross(v)
    return a + (n.cross(u) * v.dot(v) + v.cross(n) * u.dot(u)) / (2.0 * n.dot(n))


def grips(idle):
    """{hand: what the curled middle finger goes around, from the hand}, the pose of the fingers, and the bar there."""
    inside, at = {}, []
    for hand in "lr":
        joints = [world(idle, "middle_0%d_%s" % (i, hand)).translation for i in (1, 2, 3)]
        middle = center(*joints)
        inside[hand] = world(idle, "hand_" + hand).inverse_transform_location(middle)
        at.append(middle)
        log("hand %s goes around (%.1f %.1f %.1f), %.1f cm from its joints" % (hand, middle.x, middle.y, middle.z, (joints[0] - middle).length()))
    return (inside, {bone: pose for bone, pose in idle.items() if bone.startswith(FINGERS)}), (at[0] + at[1]) * 0.5


def soften(frames, loops=False):
    for _ in range(SOFT):
        around = lambda i: frames[i % len(frames)] if loops else frames[min(max(i, 0), len(frames) - 1)]
        frames = [mix(mix(around(i - 1), around(i + 1), 0.5), frames[i], 0.5) for i in range(len(frames))]
    return frames


def pin(frames, grip, bar, first, last):
    """Both hands closed on the bar from the frame first to last; they keep their angle and their place along it. The body goes with them, and eases in and out of it: a straight arm reaches no farther."""
    inside, fingers = grip

    def to_bar(frame, hand):
        now = world(frame, "hand_" + hand).transform_location(inside[hand])
        return frame["root"].rotation.unrotate_vector(unreal.Vector(0, bar.y - now.y, bar.z - now.z))

    first, last, off = max(first, 0), min(last, len(frames) - 1), 0.0
    shifts = [(to_bar(frame, "l") + to_bar(frame, "r")) * 0.5 for frame in frames[first:last + 1]]
    for index, frame in enumerate(frames):
        outside = max(first - index, index - last, 0)
        shift_body(frame, shifts[min(max(index, first), last) - first] * smooth(1.0 - outside / EASE))
        frame.update(mix({bone: frame[bone] for bone in fingers}, fingers, smooth(1.0 - outside / CLOSE)))
        for hand in "lr" if first <= index <= last else "":
            palm = from_root(frame, "hand_" + hand)
            bend_limb(frame, [bone + "_" + hand for bone in ("clavicle", "upperarm", "lowerarm", "hand")], palm.translation + to_bar(frame, hand), palm.rotation)
            off = max(off, to_bar(frame, hand).length())
    return off


def save(name, like, frames, off=0.0):
    for frame in frames:
        # Foot placement takes ik_foot_root for the ground: it goes with the root, and the feet stay where they are.
        ground = frame["ik_foot_root"]
        for bone in ("ik_foot_l", "ik_foot_r"):
            frame[bone] = frame[bone].multiply(ground)
        frame["ik_foot_root"] = unreal.Transform()
    clip = write(OUT + name, like, frames)
    write_mirror(OUT + name)
    hips = [world(frame, "pelvis").translation for frame in frames]
    steps = [(b - a).length() * FPS for a, b in zip(hips, hips[1:])]
    jerks = [((c - b) - (b - a)).length() * FPS for a, b, c in zip(hips, hips[1:], hips[2:])]
    log("%s %.3f s, hands off the bar %.1f cm, hips at most %.0f cm/s and %.0f more in a frame (frame %d)" % (name, (len(frames) - 1) / FPS, off, max(steps), max(jerks), jerks.index(max(jerks)) + 1))
    return clip


def places(name, frames, bar, first):
    for index, frame in enumerate(frames[first:], first):
        root = frame["root"].translation - bar
        log("   %s %2d %.3f s: feet %.1f ahead of the bar, %.1f over it" % (name, index, index / FPS, root.y, root.z))


def bake():
    idle = read_frames("BarHangingIdle")
    grip, bar = grips(idle[0])
    log("bar at y %.1f z %.1f, feet of the hang %.1f ahead, %.1f over it" % (bar.y, bar.z, idle[0]["root"].translation.y - bar.y, idle[0]["root"].translation.z - bar.z))
    save("Idle", "BarHangingIdle", idle, pin(idle, grip, bar, 0, len(idle)))

    whole = lambda: soften(read_frames("BarWholeSequence"))
    catch = whole()[REACH:DECIDE + 1]
    save("Catch", "BarWholeSequence", catch, pin(catch, grip, bar, HOLD - REACH, len(catch)))
    places("Catch", catch, bar, HOLD - REACH - 3)
    release = whole()[DECIDE - CHAIN:OPEN + TAIL + 1]
    save("Release", "BarWholeSequence", release, pin(release, grip, bar, 0, OPEN - 1 - DECIDE + CHAIN))
    places("Release", release, bar, OPEN - DECIDE + CHAIN)

    swing, first = soften(read_frames("BarSwingLoop")[:-1], True), DECIDE - CHAIN
    settle = [mix(swing[(first - LOOP_BEHIND + i) % len(swing)], idle[0], smooth(i / SETTLE)) for i in range(SETTLE + 1)]
    settle[:2 * CHAIN] = [mix(a, b, smooth((i - CHAIN) / CHAIN)) for i, (a, b) in enumerate(zip(whole()[first:], settle[:2 * CHAIN]))]
    save("Settle", "BarSwingLoop", settle, pin(settle, grip, bar, 0, len(settle)))

    off = read_frames("BarHangingToSwingJump")
    down = [sample(off, (OFF_BACK + (OFF_BOTTOM - OFF_BACK) * (i / OFF_TAKES) ** 2) / FPS) for i in range(OFF_TAKES)]
    opens = OFF_BACK - OFF_FROM + OFF_TAKES + OFF_OPEN - OFF_BOTTOM
    off = soften(off[OFF_FROM:OFF_BACK] + down + off[OFF_BOTTOM:])[:opens + TAIL + 1]
    save("SwingOff", "BarHangingToSwingJump", off, pin(off, grip, bar, 0, opens - 1))
    places("SwingOff", off, bar, opens)

    still = read_frames("BarKipUpIdleJumpUpToNextBar")[STILL_FROM:]
    lift = bar.z + still[-1]["root"].translation.z - idle[0]["root"].translation.z
    above = unreal.Vector(bar.x, bar.y, lift)
    save("CatchStill", "BarKipUpIdleJumpUpToNextBar", still, pin(still, grip, above, STILL_HOLD - STILL_FROM, len(still)))
    places("CatchStill", still, above, STILL_HOLD - STILL_FROM)

    # The body flies on its own: only the pose is the clip's.
    flight = whole()[OPEN:LAND + 1]
    for frame in flight:
        frame["root"] = unreal.Transform(unreal.Vector(0, 0, 0), frame["root"].rotation.rotator(), frame["root"].scale3d)
    save("Flight", "BarWholeSequence", flight)
    for path in (OUT + "Flight", OUT + "Flight_Mirror"):
        clip = unreal.load_asset(path)
        clip.set_editor_property("enable_root_motion", False)
        save_asset(clip)


def run():
    retarget_clips(CLIPS)
    bake()
    log("DONE")


if __name__ == "__main__":
    run_in_editor("BS", run)
