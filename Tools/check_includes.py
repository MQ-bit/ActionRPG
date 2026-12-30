# Python 3.9+ from repo root: python Tools/check_includes.py [repo-root]
# Checks literal single-line includes in the working tree. Exit 0 clean, 1 violation, 2 bad root.
import posixpath
import re
import sys
from pathlib import Path
root = Path(sys.argv[1] if len(sys.argv) > 1 else ".") / "Source/ActionRoguelike"
if not (root / "Core/ARParkour.h").is_file():
    print(f"Missing game source under {root}", file=sys.stderr)
    sys.exit(2)
actors = {"Core/ARGameMode", "Core/ARGoalZone", "Core/ARNarrowPathActor"}
hosts = {"Core/ARGameMode.cpp", "Character/ARPlayerCharacter.cpp", "Character/AREnemyCharacter.cpp"}
sources = {p.relative_to(root).as_posix(): p for p in root.rglob("*") if p.suffix in {".h", ".cpp"}}
rules = {f for f in sources if f.startswith("Core/") and f.rsplit(".", 1)[0] not in actors}
rules.update(sources.keys() & {"GAS/ARComboState.h", "GAS/ARComboState.cpp"})
include = re.compile(r'^\s*#\s*include\s*["<]([^">]+)')
bad = 0
for name, path in sorted(sources.items()):
    if name.startswith(("Tests/", "Dev/")):
        continue
    for line, text in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        match = include.match(text)
        if not match:
            continue
        raw = match[1].replace("\\", "/")
        local = posixpath.normpath(posixpath.join(posixpath.dirname(name), raw))
        target = local if local in sources else posixpath.normpath(raw).removeprefix("ActionRoguelike/")
        if name in rules:
            shared = target in rules and target.endswith(".h") and (target.startswith("Core/") or name.startswith("GAS/"))
            allowed = shared or target in {"CoreMinimal.h", path.stem + ".generated.h"}
        elif target.startswith("UI/"):
            allowed = name.startswith("UI/") or name in hosts
        else:
            allowed = not target.startswith(("Tests/", "Dev/"))
        if allowed:
            continue
        print(f"{name}:{line}: forbidden include {raw}")
        bad += 1
print(f"{len(sources)} files, {len(rules)} rule files, {bad} forbidden includes")
sys.exit(int(bad > 0))
