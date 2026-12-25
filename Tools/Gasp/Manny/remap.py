import re

import unreal as u

from migration import (ANIMS, BP, CHILD, DATA, DB, EAL, LOCO, PARENT, SCHEMA, SKEL,
                       cdo, check, load, log, package, require, save, write)
from retarget import branches

TABLES = ("locomotion_table", "state_machine_table")
PATH = re.compile(r"/(?:Game|GASP)/[\w/]+(?=\.|['\"\s,)])")


def replace(obj, key, new):
    old = obj.get_editor_property(key)
    if old == new:
        return False
    obj.set_editor_property(key, new)
    require(obj.get_editor_property(key) == new, f"failed {key}")
    return True


def chooser(asset, refs, readonly=False):
    lib = u.ChooserTableEditorLibrary
    changed = False

    def edit(get, put, *args):
        nonlocal changed
        before = get(table, *args, "")
        require(before, f"empty chooser export {table.get_path_name()} {get} {args}")
        after = PATH.sub(lambda m: refs.get(m[0], m[0]), before)
        if before != after:
            label = f"{table.get_path_name()} {get.__name__} {args}"
            require(not readonly, f"old reference {label}")
            require(put(table, *args, "", after) and get(table, *args, "") == after, label)
            changed = True
            log(label)

    for table in [asset, *lib.get_nested_choosers(asset)]:
        require(package(table) == package(asset), "external nested table")
        for i in range(lib.get_num_rows(table)):
            if lib.get_row_result_type(table, i):
                edit(lib.get_row_result_property, lib.set_row_result_property, i)
        if lib.get_fallback_result_type(table):
            edit(lib.get_fallback_result_property, lib.set_fallback_result_property)
        for i in range(lib.get_num_columns(table)):
            edit(lib.get_column_property, lib.set_column_property, i)
    return changed


def animation(plan, old, asset):
    changed = False
    if isinstance(asset, u.BlendSpace):
        samples = asset.get_editor_property("sample_data")
        for i, sample in enumerate(samples):
            if replace(sample, "animation", plan.mapped(sample.get_editor_property("animation"))):
                samples[i] = sample
                changed = True
        if changed:
            asset.set_editor_property("sample_data", samples)
    if isinstance(asset, u.AnimSequence):
        key = "ref_pose_seq"
    elif isinstance(asset, u.PoseAsset):
        key = "source_animation"
    elif isinstance(asset, (u.AnimMontage, u.AnimComposite, u.BlendSpace)):
        key = "preview_base_pose"
    else:
        return changed
    changed |= replace(asset, key, plan.mapped(asset.get_editor_property(key)))
    if isinstance(asset, u.AnimSequenceBase):
        source = dict(branches(load(old)))
        states = dict(branches(asset))
        require(source.keys() == states.keys(), f"branch-in mismatch {old}")
        for i, state in states.items():
            db = source[i].get_editor_property("database")
            require(not db or package(db) in plan.mapping, f"unmapped branch {old}")
            mapped = plan.mapped(db)
            if state.get_editor_property("database") != mapped:
                # Normal notifications append rows keyed by the copy's path before the PSD remap.
                state.set_editor_property("database", mapped, notify_mode=u.PropertyAccessChangeNotifyMode.NEVER)
                require(state.get_editor_property("database") == mapped, f"branch-in {old} {i}")
                changed = True
    return changed


def defaults(plan, old, asset):
    source = cdo(load(old))
    changed = False
    for key in TABLES:
        value = source.get_editor_property(key)
        if old == CHILD and key == "locomotion_table":
            require(package(value) == LOCO, "unexpected player chooser")
        changed |= replace(cdo(asset), key, plan.mapped(value))
    if changed:
        BP.compile_blueprint(asset)
        for key in TABLES:
            require(cdo(asset).get_editor_property(key) == plan.mapped(source.get_editor_property(key)), key)
    return changed


def data(plan, asset, kind):
    if kind == "MirrorDataTable":
        return replace(asset, "skeleton", load(SKEL))
    if kind == SCHEMA:
        roles = asset.get_editor_property("skeletons")
        require(len(roles), asset.get_path_name())
        for i, role in enumerate(roles):
            role.set_editor_property("skeleton", load(SKEL))
            role.set_editor_property("mirror_data_table", plan.mapped(role.get_editor_property("mirror_data_table")))
            roles[i] = role
        asset.set_editor_property("skeletons", roles)
        return True
    if kind == "PoseSearchNormalizationSet":
        asset.set_editor_property("databases", [plan.mapped(db) for db in asset.get_editor_property("databases")])
        return True
    if kind == "GASPLinkedAnimInstanceSet":
        return replace(asset, "linked_anim_instance", plan.mapped(asset.get_editor_property("linked_anim_instance")))
    if kind == "ChooserTable":
        return chooser(asset, plan.refs)
    return False


def entries(db):
    return [package(db.get_animation_asset(i)) for i in range(db.get_num_animation_assets())]


def database(plan, old, db, adapter):
    source = load(old)
    expected = [plan.mapping[p] for p in entries(source)]
    require(expected, f"empty {old}")
    if not adapter.replace_entries(db, source, list(map(load, expected))):
        write("pending-rows", {package(db): dict(enumerate(expected))})
        raise RuntimeError(f"entry update {old}, see pending-rows.json")
    for key in ("schema", "normalization_set"):
        replace(db, key, plan.mapped(source.get_editor_property(key)))
    require(entries(db) == expected, f"wrong PSD entries {old}")
    return True


def remap(plan, adapter):
    write("verified", {})
    require(not plan.pending(ANIMS), "finish retarget first")
    review = {row["new"]: {p: plan.rows[p]["new"] if p in plan.rows else plan.refs.get(p)
                           for p in row["refs"] if p in plan.rows or p in plan.refs}
              for row in plan.rows.values() if row["class"] in ("AnimBlueprint", "ControlRigBlueprint", SCHEMA)}
    write("review-refs", review)
    for old in plan.pending(DATA):
        new = plan.rows[old]["new"]
        require(package(EAL.duplicate_asset(old, new)) == new, new)
        plan.record(old)

    write("pending-rows", {})
    order = ["MirrorDataTable", SCHEMA, "PoseSearchNormalizationSet", "ChooserTable",
             "GASPLinkedAnimInstanceSet", "AnimBlueprint", DB]

    def priority(old):
        kind = plan.rows[old]["class"]
        return (order.index(kind) if kind in order else 2, old == CHILD)

    for old in sorted(plan.mapping, key=priority):
        check()
        kind = plan.rows[old]["class"]
        new = plan.mapping[old]
        asset = load(new)
        if kind == DB:
            changed = database(plan, old, asset, adapter)
        elif kind == "AnimBlueprint":
            changed = old in (PARENT, CHILD) and defaults(plan, old, asset)
        elif kind in ANIMS:
            changed = animation(plan, old, asset)
        else:
            changed = data(plan, asset, kind)
        if changed:
            save(new)
            log(f"remapped {new}")
    for old, new in plan.mapping.items():
        if plan.rows[old]["class"] == DB:
            require(adapter.build_index(load(new)), f"index failed {new}")
            log(f"index built {new}")
