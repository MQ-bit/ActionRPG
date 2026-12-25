from migration import (CHILD, PAWN, TRAVERSAL, cdo, load, log, package, read, require,
                       save, write)


def fields():
    pawn = cdo(load(PAWN))
    return {
        "mesh.anim_class": (pawn.mesh, "anim_class"),
        "traversal_component.traversal_animations_chooser_table": (
            pawn.get_editor_property("traversal_component"), "traversal_animations_chooser_table"),
        "overlay_table": (pawn, "overlay_table"),
        "poses_table": (pawn, "poses_table")
    }


def values():
    return {name: package(owner.get_editor_property(key)) for name, (owner, key) in fields().items()}


def wire(plan, reverse=False, readonly=False):
    before = values()
    journal = read("wiring", {})
    if not reverse:
        require(read("verified", {}) == plan.stamp(), "run verify first")
    if not journal:
        require(not reverse and not readonly and before["mesh.anim_class"] == plan.anim == CHILD and
                before["traversal_component.traversal_animations_chooser_table"] == TRAVERSAL,
                "missing journal or unexpected player defaults")
        after = {k: plan.mapping[v] if v else None for k, v in before.items()}
        journal = {"original": before, "wired": after}
        write("wiring", journal)
    original, wired = journal["original"], journal["wired"]
    require(before in (original, wired), "pawn changed outside migration")
    require(original["mesh.anim_class"] == CHILD and
            original["traversal_component.traversal_animations_chooser_table"] == TRAVERSAL and
            {k: plan.mapping[v] if v else None for k, v in original.items()} == wired, "stale journal")
    wanted = original if reverse else wired
    for name, path in wanted.items():
        obj = load(path) if path else None
        value = obj.generated_class() if name == "mesh.anim_class" else obj
        owner, key = fields()[name]
        if owner.get_editor_property(key) != value:
            require(not readonly, f"read-back failed {name}")
            owner.set_editor_property(key, value)
            log(f"{PAWN}.{name} {before[name]} -> {path}")
    require(values() == wanted, "player defaults mismatch")
    if not readonly and before != wanted:
        save(PAWN)
    log(f"readback={readonly} properties={len(wanted)} changed={sum(before[k] != v for k, v in wanted.items())}")
