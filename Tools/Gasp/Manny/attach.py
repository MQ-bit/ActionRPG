import unreal as u

from migration import DST, SRC, check, load, log, require, save

# The UEFN->UE5 retargeter has no `attach` chain, so copies leave it riding the root.
# Traversal warping reads it as the obstacle contact point (parkour ADR-17), so the source track is copied over,
# scaled by the body-size ratio the retargeter applies to root motion.
BONE = "attach"


def pelvis_height(mesh):
    pose = u.AnimPoseExtensions.get_reference_pose(load(mesh).skeleton)
    names = {str(n).lower(): n for n in u.AnimPoseExtensions.get_bone_names(pose)}
    return u.AnimPoseExtensions.get_bone_pose(pose, names["pelvis"], u.AnimPoseSpaces.WORLD).translation.z


def local_track(anim):
    lib = u.AnimationLibrary
    frames = lib.get_num_keys(anim)
    return [lib.get_bone_poses_for_frame(anim, [BONE], i, False)[0] for i in range(frames)]


def attach(plan):
    scale = pelvis_height(DST) / pelvis_height(SRC)
    require(0.9 < scale < 1.2, f"odd body scale {scale}")
    log(f"scale={scale:.4f}")
    fixed = 0
    for old, new in sorted(plan.mapping.items()):
        if plan.rows[old]["class"] != "AnimSequence":
            continue
        check()
        source = load(old)
        track = local_track(source)
        if all(t.translation.length() < 0.01 for t in track):
            continue
        copy = load(new)
        require(u.AnimationLibrary.get_num_keys(copy) == len(track), f"key count {new}")
        controller = copy.get_editor_property("controller")
        controller.set_bone_track_keys(BONE, [t.translation * scale for t in track],
                                       [t.rotation for t in track], [t.scale3d for t in track])
        after = local_track(copy)
        require(all((a.translation - t.translation * scale).length() < 0.1 for a, t in zip(after, track)),
                f"read-back {new}")
        save(new)
        fixed += 1
        log(f"attach {new} frames={len(track)}")
    log(f"fixed={fixed}")
