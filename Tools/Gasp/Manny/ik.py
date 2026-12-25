import unreal as u

from migration import check, load, log, require, save

# The UEFN->UE5 retargeter has no chains for the IK bones, so copies leave them near the root.
# GASP's foot placement and hand IK aim at them, so each one is put back on the bone it shadows in the source.
TARGETS = {"ik_foot_l": "foot_l", "ik_foot_r": "foot_r", "ik_hand_gun": "hand_r", "ik_hand_l": "hand_l", "ik_hand_r": "hand_r"}
PARENTS = {"ik_foot_l": "ik_foot_root", "ik_foot_r": "ik_foot_root", "ik_hand_gun": "ik_hand_root",
           "ik_hand_l": "ik_hand_gun", "ik_hand_r": "ik_hand_gun"}
SAMPLES = 4
TOLERANCE = 0.5


def options():
    opts = u.AnimPoseEvaluationOptions()
    opts.set_editor_property("evaluation_type", u.AnimDataEvalType.RAW)
    return opts


def world(pose, bone):
    return u.AnimPoseExtensions.get_bone_pose(pose, bone, u.AnimPoseSpaces.WORLD)


def sample_frames(anim):
    keys = u.AnimationLibrary.get_num_keys(anim)
    return sorted({min(keys - 1, int(i * (keys - 1) / (SAMPLES - 1))) for i in range(SAMPLES)})


def gaps(anim, bones):
    worst = {b: 0.0 for b in bones}
    for i in sample_frames(anim):
        pose = u.AnimPoseExtensions.get_anim_pose_at_frame(anim, i, options())
        for b in bones:
            worst[b] = max(worst[b], (world(pose, b).translation - world(pose, TARGETS[b]).translation).length())
    return worst


def rewrite(anim, bones):
    keys = u.AnimationLibrary.get_num_keys(anim)
    tracks = {b: ([], [], []) for b in bones}
    for i in range(keys):
        pose = u.AnimPoseExtensions.get_anim_pose_at_frame(anim, i, options())
        desired = {}
        for b in TARGETS:  # parents come before children in TARGETS
            if b not in bones:
                continue
            desired[b] = world(pose, TARGETS[b])
            parent = desired.get(PARENTS[b]) or world(pose, PARENTS[b])
            local = desired[b].make_relative(parent)
            tracks[b][0].append(local.translation)
            tracks[b][1].append(local.rotation)
            tracks[b][2].append(local.scale3d)
    controller = anim.get_editor_property("controller")
    for b in bones:
        controller.set_bone_track_keys(b, *tracks[b])


def ik(plan):
    fixed = skipped = 0
    # Locomotion first: the prop overlay poses come last so a stall there leaves walking fixed.
    for old, new in sorted(plan.mapping.items(), key=lambda kv: ("/Blueprints/Instances/" in kv[0], kv[0])):
        if plan.rows[old]["class"] != "AnimSequence":
            continue
        if "/Instances/Pistol" in old:
            continue  # pistol overlay left as retargeted (developer decision 2026-12-15)
        check()
        log(f"ik check {new}")
        source = load(old)
        # Additive tracks are offsets from a base pose, so a world-space position cannot be written into them.
        if source.get_editor_property("additive_anim_type") != u.AdditiveAnimationType.AAT_NONE:
            continue
        shadowing = [b for b, gap in gaps(source, list(TARGETS)).items() if gap < TOLERANCE]
        if not shadowing:
            continue
        copy = load(new)
        if all(gap < TOLERANCE for gap in gaps(copy, shadowing).values()):
            skipped += 1
            continue
        rewrite(copy, shadowing)
        after = gaps(copy, shadowing)
        require(all(gap < TOLERANCE for gap in after.values()), f"read-back {new} {after}")
        save(new)
        fixed += 1
        log(f"ik {new} bones={shadowing}")
    log(f"fixed={fixed} already={skipped}")
