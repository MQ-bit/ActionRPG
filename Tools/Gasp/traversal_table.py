"""The player's traversal table from one grid: thickness x height x speed -> clip, one answer per cell (ADR-89, ADR-92).
Plain python: checks and prints the grid. Headless editor `py`, editor closed: writes the ranges into CHOOSER (git-ignored). Logs "[TT]", ends with "ALL DONE".
Never edit the ranges by hand. Run import_vault130.py and import_high_climb.py first, and this again after either. Safe to run again."""
import os
import sys

CHOOSER = "/Game/GASP_Manny/Player/Blueprints/Character/CHT_Traversal_Player"
# The player's own clips, one per leading foot, and the GASP row that theirs is made from when the table has none yet.
OWN = {"HighClimb_Run": ("/Game/Parkour/HighClimb/", "AM_M_Neutral_Traversal_Climb_Start_2_5_run_F_Lfoot"), "Vault130_Run": ("/Game/Parkour/Vault130/", None)}
ALL = (59, 9999)
STAND, WALK, RUN = (0, 100), (100, 250), (250, 2000)
# The table sends a thin wall of 10 to 50 cm nowhere, so the first thin rows start at 50 in the game.
# thickness (cm), height (cm), clip from a stand, a walk, a run. None: see ELSEWHERE, or the row below for another speed.
GRID = {
    "Hurdles": [
        ((0, 25), (0, 100), "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_walk_F", "Hurdle_1_0_run_F"),
        ((25, 60), (0, 100), "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_walk_F_V2", "Hurdle_1_0_run_F"),
        ((0, 25), (100, 125), "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_run_F"),
        ((25, 60), (100, 125), "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_run_F_V2"),
        ((0, 60), (125, 145), "Hurdle_1_0_stand_F_V2", "Hurdle_1_0_stand_F_V2", "Vault130_Run"),
    ],
    "Mantles": [
        # A running body floats about 2 cm, so a 150 cm wall measures a little less.
        (ALL, (0, 148), None, None, "Mantle_1_0_run_F"),
        (ALL, (0, 150), "Mantle_1_0_stand_F", "Mantle_1_0_walk_F", None),
        (ALL, (148, 275), None, None, "Climb_Start_2_5_run_F"),
        (ALL, (150, 275), "Climb_Start_2_5_stand_F", "Climb_Start_2_5_walk_F", None),
        (ALL, (275, 320), None, "Climb_Start_2_5_walk_F", "HighClimb_Run"),
    ],
}
# Cells without a clip in the table, and who answers them instead (thickness, height, speeds).
ELSEWHERE = [
    ((0, 60), (145, 275), (STAND, WALK, RUN), "jump, then the table's catch in the air"),
    ((0, 60), (275, 320), (STAND, WALK, RUN), "jump only"),
    ((0, 60), (320, 400), (STAND, WALK), "ledge hang: reaches and misses"), ((0, 60), (320, 365), (RUN,), "jump only"), ((0, 60), (365, 400), (RUN,), "ledge hang: runs up and misses"),
    (ALL, (275, 320), (STAND,), "ledge hang: jump, hold, climb"),
    (ALL, (320, 365), (RUN,), "ledge hang: run up the wall"), (ALL, (320, 365), (STAND, WALK), "ledge hang: reaches and misses"),
    (ALL, (365, 400), (RUN,), "ledge hang: runs up and misses"), (ALL, (365, 400), (STAND, WALK), "ledge hang: reaches and misses"),
]
SPEEDS = (STAND, WALK, RUN)
# Caught in the air: how far (cm) the top is above the feet, for a thin wall after its thickness. The low clip is made for 15 and the next
# for 65, and the body is pulled up or down the rest.
AIR = {"Catch_Mantle_low_stand": [(0, 35)], "Catch_Mantle_med_stand": [(35, 100)], "Catch_Hurdle_high_stand": [(0, 60), (100, 200)]}


def join(rects):
    """Cells next to each other that play the same clip become one row."""
    rects = list(rects); again = True
    while again:
        again = False
        for a in rects:
            for b in rects:
                same = [i for i in range(3) if a[i] == b[i]]
                if a is b or len(same) != 2: continue
                i = next(i for i in range(3) if i not in same)
                if a[i][1] == b[i][0]:
                    rects.remove(a); rects.remove(b); rects.append(tuple((a[i][0], b[i][1]) if k == i else a[k] for k in range(3))); again = True; break
            if again: break
    return sorted(rects)


def rows():
    """{table: {clip: [(thickness, height, speed)]}}"""
    out = {}
    for table, cells in GRID.items():
        for thick, height, *clips in cells:
            for speed, clip in zip(SPEEDS, clips):
                if clip: out.setdefault(table, {}).setdefault(clip, []).append((thick, height, speed))
    return {t: {c: join(r) for c, r in clips.items()} for t, clips in out.items()}


def answer(thick, height, speed):
    inside = lambda v, r: r[0] < v < r[1]
    hits = [c for clips in rows().values() for c, rects in clips.items() for r in rects if inside(thick, r[0]) and inside(height, r[1]) and inside(speed, r[2])]
    return hits or ["(%s)" % text for t, h, speeds, text in ELSEWHERE if inside(thick, t) and inside(height, h) and any(inside(speed, s) for s in speeds)]


def check():
    for thick in (12, 45, 300):
        print("\nthickness %d cm" % thick)
        for height in (50, 90, 110, 135, 147.9, 180, 250, 290, 310, 340, 380):
            got = [answer(thick, height, v) for v in (50, 200, 300, 600)]
            assert all(len(g) == 1 for g in got), (thick, height, got)
            assert got[2] == got[3], "a run has one answer at any speed"
            print("%5.0f | " % height + " | ".join("%-42s" % g[0] for g in (got[0], got[1], got[3])))


def write():
    import unreal as u
    api, lib = u.ChooserTableEditorLibrary, u.ARAnimAssetLibrary
    log = lambda m: u.log("[TT] " + str(m))
    table = u.load_asset(CHOOSER)
    for nested in api.get_nested_choosers(table):
        name = nested.get_name()
        if name not in GRID: continue
        asset = lambda r: api.get_row_result_property(nested, r, "Asset").split(".")[-1].strip("'")
        for clip, rects in rows()[name].items():
            for foot in ("", "_Mirror") if clip in OWN else ("_Lfoot", "_Rfoot"):
                montage = ("AM_" if clip in OWN else "AM_M_Neutral_Traversal_") + clip + foot
                mine = [r for r in range(api.get_num_rows(nested)) if asset(r) == montage]
                if not mine and clip in OWN and OWN[clip][1]:
                    mine = [api.duplicate_rows(nested, [r for r in range(api.get_num_rows(nested)) if asset(r) == OWN[clip][1]][:1])]
                    assert api.set_row_result_property(nested, mine[0], "Asset", "%s%s.%s" % (OWN[clip][0], montage, montage)), montage
                assert mine, montage
                while len(mine) < len(rects): mine.append(api.duplicate_rows(nested, mine[:1]))
                for row, rect in zip(mine, rects):
                    for column, span in enumerate(rect[3 - (3 if name == "Hurdles" else 2):]):
                        assert lib.set_chooser_float_range(table, name, column, row, float(span[0]), float(span[1])), "range"
                # Rows the grid does not need stay, switched off by a range that no wall has.
                for row in mine[len(rects):]: assert lib.set_chooser_float_range(table, name, 0, row, 1000.0, 1000.0), "off"
        for r in range(api.get_num_rows(nested)):
            for column, span in enumerate(next((spans for clip, spans in AIR.items() if asset(r).endswith(clip)), [])):
                assert lib.set_chooser_float_range(table, name, column, r, float(span[0]), float(span[1])), "air"
        for r in range(api.get_num_rows(nested)): log("%s %2d %s <- %s" % (name, r, asset(r), " ; ".join(api.get_cell_value(nested, c, r)[:42] for c in range(4))))
    assert u.EditorAssetLibrary.save_asset(CHOOSER), "save"
    log("ALL DONE")


try:
    import unreal
except ImportError:
    check()
else:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from pack_clips import start
    start("TT", write)
