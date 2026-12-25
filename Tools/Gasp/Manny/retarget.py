import time
from collections import defaultdict

import unreal as u

from migration import (ANIMS, BP, CHILD, DST, EAL, OLD, PARENT, RIG, SKEL, SRC,
                       check, info, load, log, package, require)


def branches(asset):
    events = u.AnimationLibrary.get_animation_notify_events(asset)
    for i, event in enumerate(events):
        state = event.get_editor_property("notify_state_class")
        if state and state.get_class().get_name() == "AnimNotifyState_PoseSearchBranchIn":
            require(package(state) == package(asset), "shared notify " + package(asset))
            yield i, state


def skeleton(asset):
    key = "target_skeleton" if isinstance(asset, u.AnimBlueprint) else "skeleton"
    return package(asset.get_editor_property(key))


def batches(plan, todo):
    # A montage pulls its segments even with include_referenced_assets=False.
    groups = defaultdict(set)
    for path in todo:
        if path != CHILD:
            groups[plan.rows[path]["new"].rsplit("/", 1)[0]].add(path)
    for folder, paths in sorted(groups.items()):
        bundles = []
        for path in sorted(paths):
            kind = plan.rows[path]["class"]
            if kind == "AnimMontage":
                bundle = {path}
                for track in load(path).get_editor_property("slot_anim_tracks"):
                    for seg in track.get_editor_property("anim_track").get_editor_property("anim_segments"):
                        bundle.add(package(seg.get_editor_property("anim_reference")))
                preview = load(path).get_editor_property("preview_base_pose")
                if preview:
                    bundle.add(package(preview))
                require(bundle <= paths, f"split montage group {path} {bundle - paths}")
                for prior in bundles[:]:
                    if bundle & prior:
                        bundle.update(prior)
                        bundles.remove(prior)
                bundles.append(bundle)
            if kind == "AnimBlueprint":
                parent = package(BP.get_blueprint_parent_class(load(path)))
                require(parent and parent.startswith("/Script/"), f"unexpected BP parent {path} {parent}")
        for bundle in bundles:
            yield folder, sorted(bundle)
            paths -= bundle
        rest = sorted(paths)
        for i in range(0, len(rest), 16):
            yield folder, rest[i:i + 16]


def make_child(plan):
    require(BP.get_blueprint_parent_class(load(CHILD)) == load(PARENT).generated_class(), CHILD)
    folder, name = plan.rows[CHILD]["new"].rsplit("/", 1)
    factory = u.AnimBlueprintFactory()
    factory.set_editor_property("parent_class", load(plan.mapping[PARENT]).generated_class())
    factory.set_editor_property("target_skeleton", load(SKEL))
    child = u.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, u.AnimBlueprint, factory)
    require(child and package(child) == plan.rows[CHILD]["new"], "child creation failed")
    BP.compile_blueprint(child)
    require(child.generated_class(), "child compile failed")
    plan.record(CHILD)


def retarget(plan):
    todo = plan.pending(ANIMS)
    src, dst, rig = map(load, (SRC, DST, RIG))
    require(src.get_editor_property("skeleton") == load(OLD) and
            dst.get_editor_property("skeleton") == load(SKEL), "mesh skeleton mismatch")
    stop = time.monotonic() + 900
    done = 0
    for folder, group in batches(plan, todo):
        if done and (done + len(group) > 80 or time.monotonic() >= stop):
            break
        check()
        for old in group:
            require(skeleton(load(old)) == OLD, "unexpected skeleton " + old)
        require(EAL.does_directory_exist(folder) or EAL.make_directory(folder), folder)
        result = u.IKRetargetBatchOperation.duplicate_and_retarget(
            [info(p) for p in group], src, dst, rig, target_path=folder, use_source_path=False,
            include_referenced_assets=False, overwrite_existing_files=False)
        actual = sorted(str(d.package_name) for d in result)
        # DuplicateAndRetarget omits AnimBlueprint copies from the return array.
        expected = [plan.rows[p]["new"] for p in group if plan.rows[p]["class"] != "AnimBlueprint"]
        require(actual == sorted(expected), f"unexpected batch {actual}, expected {expected}")
        for old in group:
            asset = load(plan.rows[old]["new"])
            require(asset.get_class().get_name() == plan.rows[old]["class"], f"class mismatch {old}")
            require(skeleton(asset) == SKEL, old)
            if isinstance(asset, u.AnimSequenceBase):
                # Keep branch-in synchronization away from plugin databases until remap.
                for _, state in branches(asset):
                    state.set_editor_property("database", None)
        for old in sorted(group, key=lambda p: plan.rows[p]["class"] != "AnimMontage"):
            plan.record(old)
            done += 1
    else:
        if CHILD in todo:
            make_child(plan)
            done += 1
    log(f"chunk={done} remaining={len(todo) - done}")
