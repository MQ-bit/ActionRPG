"""The landing roll (ADR-107): the traversal pack's roll into a run, its mirrored twin and their montages in /Game/Parkour/LandingRoll (git-ignored).
Headless editor `py`, editor closed. Logs "[LR]", ends with "ALL DONE". LEDGE_HANG_SRC: the pack's RootMotion folder. Safe to run again."""
import os
import sys

import unreal as u

# Read here: the editor drops __file__ before the tick callback runs.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_ledge_hang import from_root, sample
from pack_clips import EAL, FPS, log, read_frames, retarget_clips, save, smooth, start, write, write_mirror

OUT = "/Game/Parkour/LandingRoll/"
# A full-body montage that already plays on landing: only its slot and its settings are taken over.
LIKE = os.environ.get("LANDING_LIKE", "")
# Moments of the pack's clip (s). FIRST: the knees already give, so the body does not stop for the landing. LAST: a full stride of the run.
FIRST, LAST = 2 / 30, 1.3
# The feet are down again from UP on, the left one until STEP and then the right one. The clip gets up slower than the player jogs: from there it plays faster.
UP, STEP, UP_RATE = 0.53, 0.97, 1.5
# ARMovement::RollClipSpeed.
SPEED = 500.0
BLEND_IN, BLEND_OUT = 0.1, 0.2
AL, LIB, FLOAT = u.AnimationLibrary, u.ARAnimAssetLibrary, u.RawCurveTrackTypes.RCT_FLOAT


def rate(t): return 1.0 + (UP_RATE - 1.0) * smooth((t - UP + 0.06) / 0.16)


def build():
    """In the air and on the back nothing stands on the floor, so the root may keep one speed there; once a foot is down that one stays where it is."""
    source = read_frames("LandingRoll")
    sign = -1.0 if source[-1]["root"].translation.y < 0 else 1.0
    ball = lambda t, side: sign * from_root(sample(source, t), "ball_" + side).translation.y
    out, t, at = [], FIRST, 0.0
    while t < LAST:
        frame = sample(source, t)
        frame["root"] = u.Transform(u.Vector(0, sign * at, 0), frame["root"].rotation.rotator(), frame["root"].scale3d)
        out.append(frame)
        after = t + rate(t) / FPS
        side = "l" if t < STEP else "r"
        own = (ball(t, side) - ball(after, side)) * FPS
        at += (SPEED + (own - SPEED) * smooth((t - UP + 0.08) / 0.12)) / FPS
        t = after
    log("root z in the pack's clip %s" % [round(f["root"].translation.z, 1) for f in source[::6]])
    return out


def report(out):
    spot = lambda f, b: from_root(f, b).multiply(f["root"]).translation
    for i in range(0, len(out), 2):
        n = min(i + 1, len(out) - 1); v = lambda b: (spot(out[n], b) - spot(out[n - 1], b)).length() * FPS
        log("%.2f root %4.0f v %4.0f | pelvis z %3.0f head z %3.0f | balls z %3.0f %3.0f v %4.0f %4.0f" % (i / FPS, abs(out[i]["root"].translation.y), v("pelvis"),
            spot(out[i], "pelvis").z, spot(out[i], "head").z, spot(out[i], "ball_l").z, spot(out[i], "ball_r").z, v("ball_l"), v("ball_r")))


def no_foot_placement(clip):
    for name in ("DisablePelvisAdjustment", "DisableLeftFootIK", "DisableRightFootIK"):
        if name in [str(c) for c in AL.get_animation_curve_names(clip, FLOAT)]: AL.remove_curve(clip, name)
        AL.add_curve(clip, name, FLOAT, False)
        AL.add_float_curve_keys(clip, name, [0.0], [1.0])
    save(clip)


def montage(clip, name):
    made = u.load_asset(OUT + name) if EAL.does_asset_exist(OUT + name) else EAL.duplicate_asset(LIKE, OUT + name)
    if not made or not LIB.set_montage_segments(made, [clip], [0.0], [clip.get_play_length()]): raise RuntimeError("no montage " + name)
    for key, seconds in (("blend_in", BLEND_IN), ("blend_out", BLEND_OUT)):
        blend = made.get_editor_property(key); blend.set_editor_property("blend_time", seconds); made.set_editor_property(key, blend)
    made.set_editor_property("blend_out_trigger_time", -1.0)
    save(made)
    log("%s %.2f s, slot %s" % (name, made.get_play_length(), [str(s) for s in AL.get_montage_slot_names(made)]))


def run():
    retarget_clips({"LandingRoll": "Traversal_Movement_Landing_Roll_toRun"})
    out = build(); report(out)
    clip = write(OUT + "A_LandingRoll", "LandingRoll", out)
    for made, name in ((clip, "AM_LandingRoll"), (write_mirror(OUT + "A_LandingRoll"), "AM_LandingRoll_Mirror")):
        no_foot_placement(made); montage(made, name)
    log("ALL DONE")


if __name__ == "__main__":
    start("LR", run)
