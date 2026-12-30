import unreal as u

from migration import check, deps, load, log, require, save

# Channel classes are bone-name logic, safe to share with the plugin; their instances keep the plugin class.
SHARED = ("/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/Channels/",)


def refs(plan):
    lib = u.ARAnimAssetLibrary
    total = 0
    for new in sorted(plan.mapping.values()):
        check()
        old = [p for p in deps(new) if p in plan.refs and not p.startswith(SHARED)]
        if not old:
            continue
        count = lib.replace_asset_references(load(new), [load(p) for p in old], [load(plan.refs[p]) for p in old])
        require(count >= 0, f"replace failed {new}")
        save(new)
        total += count
        log(f"refs {count} {new} <- {len(old)} old")
    log(f"replaced={total}")
    compile_all(plan)


def compile_all(plan):
    # Linked layers must compile before the graphs that link them, or the link check sees stale classes.
    from migration import BP, CHILD, PARENT
    abps = [old for old in plan.mapping if plan.rows[old]["class"] == "AnimBlueprint"]
    order = sorted(abps, key=lambda old: (old == PARENT, old == CHILD, old))
    for old in order:
        check()
        new = plan.mapping[old]
        BP.compile_blueprint(load(new))
        save(new)
        log(f"compiled {new}")