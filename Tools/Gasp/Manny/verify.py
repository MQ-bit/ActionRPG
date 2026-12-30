import re
from collections import Counter


import unreal as u

from migration import (ANIMS, BASE, BP, CHILD, DB, OLD, OUT, PARENT, SCHEMA, SKEL, SRC,
                       REG, cdo, check, deps, load, log, package, require, write)
from refs import SHARED

HARD = u.AssetRegistryDependencyOptions(include_hard_package_references=True,
                                      include_soft_package_references=False)
# Blend profiles are subobjects of the UEFN skeleton; the live setup uses them too, and copying them edits SKEL.
PROFILE_OWNERS = ("AnimBlueprint", "AnimMontage")


def hard(path):
    return {str(p) for p in (REG.get_dependencies(path, HARD) or [])}
from remap import TABLES, chooser, entries
from retarget import skeleton


def inspect(plan, old, obj, errors, index_status):
    kind = plan.rows[old]["class"]
    new = package(obj)
    require(obj.get_class().get_name() == kind, f"class mismatch {new}")
    if kind in ANIMS or kind == "MirrorDataTable":
        require(skeleton(obj) == SKEL, f"skeleton {new}")
    if kind == "AnimBlueprint":
        require(obj.generated_class(), f"uncompiled {new}")
        if old == CHILD:
            require(BP.get_blueprint_parent_class(obj) == load(plan.mapping[PARENT]).generated_class(),
                    f"parent {new}")
        if old in (CHILD, PARENT):
            for key in TABLES:
                original = cdo(load(old)).get_editor_property(key)
                require(cdo(obj).get_editor_property(key) == plan.mapped(original), f"{new}.{key}")
    if kind == SCHEMA:
        roles = obj.get_editor_property("skeletons")
        require(len(roles), f"empty roles {new}")
        for i, role in enumerate(roles):
            skel = package(role.get_editor_property("skeleton"))
            if skel != SKEL:
                errors.append(f"{new}.skeletons[{i}] -> {skel}")
    if kind == DB:
        if not index_status or not index_status(obj):
            errors.append(f"index failed or unconfirmed {new}")
        original = load(old)
        expected = [plan.mapping.get(p) for p in entries(original)]
        # BranchInId hashes the notify's path, so a copy gets a new id; only whether a row is synced must match.
        rows = lambda db: [re.sub(r"BranchInId=[1-9]\d*", "BranchInId=synced", r)
                           for r in u.ARAnimAssetLibrary.get_pose_search_rows(db)]
        # Branch-in sync may reorder rows; names and every row setting must still match.
        if (not expected or None in expected or sorted(entries(obj)) != sorted(expected)
                or sorted(rows(original)) != sorted(rows(obj))):
            errors.append(f"entries {new}")
        for key in ("schema", "normalization_set"):
            require(obj.get_editor_property(key) == plan.mapped(original.get_editor_property(key)),
                    f"{new}.{key}")
    if kind == "ChooserTable":
        chooser(obj, plan.refs, readonly=True)


def verify(plan, index_status=None):
    write("verified", {})
    errors = []
    counts = Counter()
    known = Counter()
    expected = {row["new"]: old for old, row in plan.rows.items()}
    actual = {str(d.package_name) for d in REG.get_assets_by_path(OUT.rstrip("/"), True) or []}
    if set(plan.mapping) != set(plan.rows):
        errors.append("incomplete mapping")
    for new in sorted(actual | expected.keys()):
        check()
        try:
            old = expected.get(new)
            if not old or new not in actual:
                errors.append("unexpected or missing " + new)
            links = deps(new)
            strong = hard(new)
            for p in sorted(links):
                if p.startswith(SHARED):
                    continue
                if (p in plan.refs or p.startswith(BASE) or
                        p.startswith("/Game/GASP_Base/") and (OLD in deps(p) or SRC in deps(p) or "uefn" in p.lower())):
                    if p not in strong or p == OLD and old and plan.rows[old]["class"] in PROFILE_OWNERS:
                        known["soft" if p not in strong else "blend profile"] += 1
                        continue
                    errors.append(f"{new} -> {p}")
            obj = load(new)
            counts[obj.get_class().get_name()] += 1
            if old:
                for p in plan.rows[old]["refs"]:
                    if (p in plan.mapping and p != old and not p.startswith(SHARED) and p in hard(old)
                            and plan.mapping[p] not in links):
                        errors.append(f"{new} missing {plan.mapping[p]}")
                inspect(plan, old, obj, errors, index_status)
        except Exception as exc:
            errors.append(f"{new} {exc!r}")
    log(f"loaded={sum(counts.values())} classes={dict(counts)} known={dict(known)} errors={len(errors)}")
    write("offenders", errors)
    for item in errors:
        u.log_error("[Manny] " + item)
    require(not errors, "see offenders.json")
    write("verified", plan.stamp())
