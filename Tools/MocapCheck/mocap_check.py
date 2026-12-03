"""Mocap clip check (headless commandlet, no PIE, read-only).

Evaluates every AnimSequence in a content folder frame by frame and prints one PASS/FAIL line per clip:
  - feet do not sink under the floor (the mesh-space z = 0 plane),
  - the pose does not jump between two frames (tracking glitches),
  - the clip starts and ends near a standing pose, so a blend in/out does not pop,
  - how far the root travels (reported; limited only with MOCAP_CHECK_INPLACE=1, for clips played without root motion).
How natural the motion looks is NOT judged here; that stays a developer PIE check.

Run: Tools/MocapCheck/run_mocap_check.ps1 [-Folder /Game/RGBMoCap_Test] [-InPlace]
"""
import os
import unreal

FOLDER = os.environ.get("MOCAP_CHECK_DIR", "/Game/RGBMoCap_Test")
IN_PLACE = os.environ.get("MOCAP_CHECK_INPLACE", "0") == "1"

# Limits (cm). Set 2026-12-03 from the first measured clips and approved by the developer.
# Change only with the developer's approval: a failing clip means the capture is worse, not that the limit is wrong.
LIMITS = {
    "ball_min": -5.0,       # lowest toe bone below the floor
    "pen_pct": 5.0,         # % of frames with a toe bone more than 2 cm under the floor
    "step_max": 25.0,       # largest pelvis move relative to the root in one frame at 30 fps (scaled by the clip's frame time)
    "stand_pelvis": (80.0, 105.0),  # pelvis height on the first and the last frame (the mannequin stands at ~92-97)
    "root_end": 10.0,       # root distance from the start on the last frame, only with MOCAP_CHECK_INPLACE=1
}
BONES = ("root", "pelvis", "head", "foot_l", "foot_r", "ball_l", "ball_r")
EXT = unreal.AnimPoseExtensions


def log(m):
    unreal.log("[MOCAP] " + m)


def measure(seq):
    n = unreal.AnimationLibrary.get_num_frames(seq)
    opt = unreal.AnimPoseEvaluationOptions()
    frames = []
    for f in range(n):
        pose = EXT.get_anim_pose_at_frame(seq, f, opt)
        frames.append({b: EXT.get_bone_pose(pose, b, unreal.AnimPoseSpaces.WORLD).translation for b in BONES})
    fps_scale = (seq.get_play_length() / max(n - 1, 1)) * 30.0
    ball = [min(p["ball_l"].z, p["ball_r"].z) for p in frames]
    rel = [p["pelvis"] - p["root"] for p in frames]
    r0 = frames[0]["root"]
    travel = [((p["root"].x - r0.x) ** 2 + (p["root"].y - r0.y) ** 2) ** 0.5 for p in frames]
    return {
        "frames": n,
        "len": seq.get_play_length(),
        "ball_min": min(ball),
        "pen_pct": 100.0 * sum(1 for b in ball if b < -2.0) / n,
        "step_max": max([(rel[i] - rel[i - 1]).length() for i in range(1, n)] or [0.0]) / fps_scale,
        "pelvis_start": frames[0]["pelvis"].z,
        "pelvis_end": frames[-1]["pelvis"].z,
        "pelvis_max": max(p["pelvis"].z for p in frames),
        "foot_max": max(max(p["foot_l"].z, p["foot_r"].z) for p in frames),
        "head_min": min(p["head"].z for p in frames),
        "root_max": max(travel),
        "root_end": travel[-1],
    }


def judge(m):
    lo, hi = LIMITS["stand_pelvis"]
    bad = []
    if m["ball_min"] < LIMITS["ball_min"]: bad.append("ball_min")
    if m["pen_pct"] > LIMITS["pen_pct"]: bad.append("pen_pct")
    if m["step_max"] > LIMITS["step_max"]: bad.append("step_max")
    if not lo <= m["pelvis_start"] <= hi: bad.append("pelvis_start")
    if not lo <= m["pelvis_end"] <= hi: bad.append("pelvis_end")
    if IN_PLACE and m["root_end"] > LIMITS["root_end"]: bad.append("root_end")
    return bad


def main():
    assets = unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_path(FOLDER, recursive=True)
    names = sorted(str(a.package_name) for a in assets if str(a.asset_class_path.asset_name) == "AnimSequence")
    if not names:
        log("SUMMARY could-not-run: no AnimSequence in %s" % FOLDER)
        return
    ok = fail = 0
    for name in names:
        try:
            m = measure(unreal.load_asset(name))
        except Exception as e:
            fail += 1
            log("CASE %s FAIL error %r" % (name.split("/")[-1], e))
            continue
        bad = judge(m)
        ok, fail = (ok + 1, fail) if not bad else (ok, fail + 1)
        log("CASE %-28s %s %s | frames %d len %.2f ball_min %.1f pen %.1f%% step %.1f pelvis %.0f>%.0f max %.0f foot_max %.0f head_min %.0f root_max %.0f root_end %.0f" % (
            name.split("/")[-1], "FAIL" if bad else "PASS", ",".join(bad) or "-", m["frames"], m["len"], m["ball_min"], m["pen_pct"], m["step_max"],
            m["pelvis_start"], m["pelvis_end"], m["pelvis_max"], m["foot_max"], m["head_min"], m["root_max"], m["root_end"]))
    log("SUMMARY pass %d fail %d folder %s in_place %d" % (ok, fail, FOLDER, IN_PLACE))


try:
    main()
except Exception as e:
    log("SUMMARY could-not-run: %r" % e)
