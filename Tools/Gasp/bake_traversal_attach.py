# Keys GASP's `attach` bone into traversal AnimSequences: the point traversal_attach.estimate_attach finds, fixed in component
# space while the root moves (Docs/features/parkour/decisions.md, ADR-32). Headless editor, editor closed:
#   UnrealEditor.exe <uproject> -RenderOffScreen -unattended -nosplash -ExecCmds="py Tools/Gasp/bake_traversal_attach.py"
# ATTACH_BAKE_SEQUENCES: AnimSequence paths, ";"-separated. ATTACH_BAKE_DRY_RUN=1 only logs the estimates.
# A clip whose attach already stays put (Epic's authored ones) is skipped unless ATTACH_BAKE_OVERWRITE=1.
# The skeleton needs an attach bone under root first (add_attach_bone.py). Logs "[attachbake]"; read the warnings.
import os
import sys
import time

# Unreal drops __file__ once the script body has run, so the post-tick callback cannot resolve it later.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from traversal_attach import BONES, estimate_attach

TIME_LIMIT = 300.0
FIXED_CM = 0.5
_handle, _ticks, _start = None, 0, time.time()


def log(m):
    import unreal
    unreal.log("[attachbake] " + m)


def key_times(seq):
    import unreal
    count = unreal.AnimationLibrary.get_num_frames(seq)+1
    length = seq.get_play_length()
    return [min(k*length/max(count-1, 1), length) for k in range(count)], (count-1)/length if length > 0 else 30.0


def sample(seq, times, bones):
    """Component-space transforms per key (AnimPose WORLD has no actor here)."""
    import unreal
    options = unreal.AnimPoseEvaluationOptions()
    poses = []
    for t in times:
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq, t, options)
        poses.append({b: unreal.AnimPoseExtensions.get_bone_pose(pose, b, unreal.AnimPoseSpaces.WORLD) for b in bones})
    return poses


def drift(poses, bone="attach"):
    first = poses[0][bone].translation
    return max((p[bone].translation-first).length() for p in poses)


def bake(path, dry, overwrite):
    import unreal
    seq = unreal.load_asset(path)
    if not isinstance(seq, unreal.AnimSequence):
        log("%s: not an AnimSequence, skipped" % path)
        return
    if len(unreal.AnimationLibrary.find_bone_path_to_root(seq, "attach") or []) < 2:
        log("%s: the skeleton has no attach bone under root, skipped (add_attach_bone.py)" % path)
        return
    times, fps = key_times(seq)
    poses = sample(seq, times, BONES+("attach",))
    if drift(poses) <= FIXED_CM and not overwrite:
        log("%s: attach already stays put, skipped (ATTACH_BAKE_OVERWRITE=1 replaces it)" % seq.get_name())
        return
    frames = [dict({"t": t}, **{b: [p[b].translation.x, p[b].translation.y, p[b].translation.z] for b in BONES})
              for t, p in zip(times, poses)]
    est = estimate_attach(frames, fps)
    point = unreal.Vector(*est["location"])
    log("%s: %d keys at %.1f fps | attach %s | source %s | evidence at %s s%s" % (
        seq.get_name(), len(times), fps, [round(x, 1) for x in est["location"]], est["source"], est["contact"],
        " | WARN " + est["warn"] if est.get("warn") else ""))
    if dry:
        return
    fixed = unreal.Transform(point, unreal.Rotator(0, 0, 0), unreal.Vector(1, 1, 1))
    # attach is a child of root: each key is the fixed point seen from that frame's root.
    local = [fixed.make_relative(p["root"]) for p in poses]
    controller = seq.controller
    controller.open_bracket(unreal.Text("Bake attach"), False)
    try:
        if "attach" in [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(seq)]:
            controller.remove_bone_track("attach", False)
        controller.add_bone_curve("attach", False)
        ok = controller.set_bone_track_keys("attach", [k.translation for k in local], [k.rotation for k in local],
                                            [unreal.Vector(1, 1, 1)]*len(local), False)
    finally:
        controller.close_bracket(False)
    if not ok:
        log("%s: set_bone_track_keys failed, not saved" % seq.get_name())
        return
    after = sample(seq, times, ("attach",))
    off = max((p["attach"].translation-point).length() for p in after)
    log("%s: baked, read back %.2f cm from the point, saved %s" % (
        seq.get_name(), off, unreal.EditorAssetLibrary.save_loaded_asset(seq, False)))


def tick(dt):
    global _ticks
    import unreal
    _ticks += 1
    if _ticks < 30 and time.time()-_start < TIME_LIMIT:
        return
    unreal.unregister_slate_post_tick_callback(_handle)
    try:
        paths = [p.strip() for p in os.environ.get("ATTACH_BAKE_SEQUENCES", "").split(";") if p.strip()]
        if not paths:
            log("ATTACH_BAKE_SEQUENCES is empty, nothing to do")
        for path in paths:
            if time.time()-_start > TIME_LIMIT:
                log("time limit reached, stopped before %s" % path)
                break
            bake(path, os.environ.get("ATTACH_BAKE_DRY_RUN") == "1", os.environ.get("ATTACH_BAKE_OVERWRITE") == "1")
        log("DONE")
    except Exception as exc:
        import traceback
        log("FAIL %r %s" % (exc, traceback.format_exc()[-900:]))
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


import unreal
_handle = unreal.register_slate_post_tick_callback(tick)
