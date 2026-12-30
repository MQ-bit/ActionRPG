import json
import os
import time
from collections import Counter
from pathlib import Path

import unreal as u

OUT = "/Game/GASP_Manny/"
BASE = "/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/"
SRC = BASE + "Meshes/SKM_UEFN_Mannequin"
OLD = BASE + "Meshes/SK_UEFN_Mannequin"
DST = "/Game/Survival_Character/Meshes/SK_Survival_Character"
SKEL = "/Game/Survival_Character/Meshes/SKEL_Survival_Character"
RIG = "/Game/GASP_Base/GASPExtras/Characters/UE5_Mannequins/Rigs/RTG_UEFN_to_UE5_Mannequin"
OURS = "/Game/Blueprints/Character/"
PAWN = OURS + "BP_PlayerCharacter_GASP"
CHILD = OURS + "ABP_GASP_Player"
PARENT = "/Game/GASP_Base/GASP/Blueprints/ABP_GASP_Character"
TRAVERSAL = OURS + "CHT_Traversal_Player"
LOCO = OURS + "CHT_PoseSearchDatabases_Player"
SLIDES = {OURS + "PSD_Slide" + tail for tail in ("", "_ToCrouch", "_ToStand")}
ROOTS = {PAWN, CHILD, TRAVERSAL, LOCO} | SLIDES
ANIMS = {"AnimSequence", "AnimMontage", "AnimComposite", "BlendSpace", "BlendSpace1D",
         "AimOffsetBlendSpace", "AimOffsetBlendSpace1D", "PoseAsset", "AnimBlueprint"}
DB = "PoseSearchDatabase"
SCHEMA = "PoseSearchSchema"
DATA = {DB, SCHEMA, "PoseSearchNormalizationSet", "MirrorDataTable", "ChooserTable",
        "GASPLinkedAnimInstanceSet", "CurveFloat", "CurveVector", "ControlRigBlueprint", "Blueprint"}
DIR = Path(os.environ["GASP_MANNY_DIR"])
EAL = u.EditorAssetLibrary
BP = u.BlueprintEditorLibrary
REG = u.AssetRegistryHelpers.get_asset_registry()
OPTIONS = u.AssetRegistryDependencyOptions(include_hard_package_references=True,
                                           include_soft_package_references=True)
deadline = time.monotonic() + 1080


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def check():
    if time.monotonic() >= deadline:
        raise TimeoutError("stage deadline")


def log(message):
    u.log_warning("[Manny] " + str(message))


def read(name, default=None):
    path = DIR / (name + ".json")
    if default is not None and not path.exists():
        return default
    return json.loads(path.read_text(encoding="utf-8"))


def write(name, value):
    temp = DIR / (name + ".tmp")
    temp.write_text(json.dumps(value, indent=2, sort_keys=True), encoding="utf-8")
    temp.replace(DIR / (name + ".json"))


def package(obj):
    return obj.get_path_name().split(".")[0] if obj else None


def load(path):
    check()
    obj = u.load_asset(path)
    require(obj and package(obj) == path, f"missing or redirected {path}")
    return obj


def save(path):
    check()
    require(path.startswith(OUT) or path == PAWN, f"refusing save {path}")
    load(path)
    require(EAL.save_asset(path, False), f"save failed {path}")


def info(path):
    check()
    data = REG.get_asset_by_object_path(path + "." + path.rsplit("/", 1)[1])
    require(data.is_valid() and str(data.package_name) == path, f"registry missing {path}")
    return data


def deps(path):
    check()
    return {str(p) for p in REG.get_dependencies(path, OPTIONS) or []}


def cdo(bp):
    return u.get_default_object(bp.generated_class())


def target(path):
    if path.startswith("/Game/GASP_Base/"):
        return OUT + path[len("/Game/GASP_Base/"):]
    require(path in ROOTS - {PAWN} or path.startswith("/Game/Animations/Slide/UEFN/"), path)
    return OUT + "Player/" + path[len("/Game/"):]


def counts(rows):
    log(dict(Counter(r["class"] for r in rows.values())))


def collect():
    anim = package(cdo(load(PAWN)).mesh.get_editor_property("anim_class"))
    require(anim and not anim.startswith(OUT), "collect before wire")
    todo = list(ROOTS | {anim})
    rows, boundary = {}, {}
    while todo:
        path = todo.pop()
        if path in rows or path in boundary or path in (SRC, OLD):
            continue
        # The plugin ships dangling references (e.g. a deleted Driving_* pose source).
        if not REG.get_asset_by_object_path(path + "." + path.rsplit("/", 1)[1]).is_valid():
            boundary[path] = "Missing"
            continue
        kind = str(info(path).asset_class_path.asset_name)
        scoped = kind in {"CurveFloat", "CurveVector", "ControlRigBlueprint", "Blueprint"}
        if path != PAWN and (kind not in ANIMS | DATA or scoped and not path.startswith(BASE)
                or kind == "AnimBlueprint" and not load(path).get_editor_property("target_skeleton")):
            boundary[path] = kind
            continue
        links = sorted(p for p in deps(path) if p.startswith(("/Game/GASP_Base/", "/Game/Animations/Slide/UEFN/"))
                       or p in ROOTS)
        rows[path] = {"class": kind, "new": target(path) if path != PAWN else None, "refs": links}
        todo.extend(links)
    del rows[PAWN]
    require((ROOTS - {PAWN} | {anim, PARENT}) <= rows.keys(), "missing root or parent")
    require({DB, SCHEMA, "ChooserTable", "AnimSequence"} <= {r["class"] for r in rows.values()},
            "incomplete registry traversal")
    require(len({v["new"].lower() for v in rows.values()}) == len(rows), "destination collision")
    manifest = dict(assets=rows, boundary=boundary, anim=anim,
                    replacements={OLD: SKEL, SRC: DST})
    if read("mapping", {}):
        require(read("manifest") == manifest, "manifest changed with active mapping")
    write("manifest", manifest)
    for p, kind in boundary.items():
        if p.startswith(BASE) or OLD in deps(p):
            log(f"review boundary {kind} {p}")
    counts(rows)
    log(f"roots={len(ROOTS)} copies={len(rows)} boundary={len(boundary)}")


class Plan:
    def __init__(self):
        manifest = read("manifest")
        self.rows = manifest["assets"]
        self.anim = manifest["anim"]
        self.mapping = read("mapping", {})
        require((ROOTS - {PAWN}) <= self.rows.keys() and PARENT in self.rows, "incomplete manifest")
        for old, row in self.rows.items():
            require(row["new"] == target(old) and row["class"] in ANIMS | DATA and
                    ".." not in old and "\\" not in old and "." not in old, old)
        require(all(k in self.rows and self.rows[k]["new"] == v for k, v in self.mapping.items()),
                "mapping outside manifest")
        self.refs = {**self.mapping, OLD: SKEL, SRC: DST}

    def stamp(self):
        # A partial rerun or an editor save invalidates the previous wire permission.
        require(self.mapping.keys() == self.rows.keys(), "incomplete mapping")
        content = DIR.parent.parent / "Content"
        return {old: [new, (content / (new[len("/Game/"):] + ".uasset")).stat().st_mtime_ns]
                for old, new in self.mapping.items()}

    def record(self, old):
        new = self.rows[old]["new"]
        save(new)
        self.mapping[old] = self.refs[old] = new
        write("mapping", self.mapping)
        log(f"saved {old} -> {new}")

    def mapped(self, obj):
        path = package(obj)
        if path not in self.refs:
            return obj
        dest = load(self.refs[path])
        return dest.generated_class() if isinstance(obj, u.Class) else dest

    def pending(self, kinds):
        todo = []
        for path, row in self.rows.items():
            if row["class"] not in kinds:
                continue
            exists = EAL.does_asset_exist(row["new"])
            require(exists == (path in self.mapping), f"untracked or missing output {row['new']}")
            if not exists:
                todo.append(path)
        return sorted(todo)
