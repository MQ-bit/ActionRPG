# ActionRoguelike

Unreal Engine 5.9 action RPG portfolio project 

> Work in progress.

The locomotion and traversal base in `Source/GASP` and `Source/GASPEditor` comes from [GASP-Refactored](https://github.com/Anaylan/GASP-Refactored) by Anaylan (MIT, see `Source/GASP/LICENSE.md`). The animation content it needs is not in this repository.

## Where to look

- [Docs/features](Docs/features/README.md): what each feature does, its numbers, and why it was built that way (Korean)
- `Source/ActionRoguelike/Core`: rules that need no world (parkour, throwing, noise, alert), unit tested in `Tests/`
- `Source/ActionRoguelike/GAS`: gameplay abilities; `Character`, `AI`, `Throw`: movement, enemies and held props
- `Tools`: motion regression test, animation import scripts and the include check (`python Tools/check_includes.py`)

## Setup

Run `setup.bat` once to turn on the Git hooks. The default map is `/Game/Maps/L_Demo`. The player needs licensed animation content that is left out, so the game does not run as shown from a fresh clone.
