# Makes the player's own copy of GASP's traversal chooser table and turns the bigger "V2" hurdles off in it: walls up to 60 cm deep
# get the plain hurdles that the plugin keeps for walls up to 25 cm (Docs/features/parkour/decisions.md, ADR-18). Standing hurdles
# stay: they exist as V2 only. It also lets a run take the climb montage from 148 cm instead of 150 (ADR-20). Safe to run again.
# Needs ARAnimAssetLibrary (build first); run headless with the editor closed.
import unreal as u

SOURCE = "/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Animations/Traversal/CHT_TraversalAnims"
COPY = "/Game/Blueprints/Character/CHT_Traversal_Player"
DEPTH_COLUMN = 0
# Row of the "Hurdles" table -> obstacle depth range (cm). Rows 0-4: stand V2, walk L/R, run L/R. 5: stand V2. 6-10: walk and run V2.
DEPTHS = {0: (0.0, 60.0), 1: (0.0, 60.0), 2: (0.0, 60.0), 3: (0.0, 60.0), 4: (0.0, 60.0), 5: (0.0, 60.0),
          6: (1000.0, 1000.0), 7: (1000.0, 1000.0), 8: (1000.0, 1000.0), 9: (1000.0, 1000.0), 10: (1000.0, 1000.0)}
HEIGHT_COLUMN = 0
# Row of the "Mantles" table -> obstacle height range (cm). Rows 4-5: mantle run L/R, 10-11: climb run L/R.
HEIGHTS = {4: (0.0, 148.0), 5: (0.0, 148.0), 10: (148.0, 275.0), 11: (148.0, 275.0)}


def log(m):
    u.log("[trv-cht] " + m)


try:
    lib = u.ARAnimAssetLibrary
    made = not u.EditorAssetLibrary.does_asset_exist(COPY)
    table = u.EditorAssetLibrary.duplicate_asset(SOURCE, COPY) if made else u.load_asset(COPY)
    before = [str(c) for c in lib.get_chooser_float_ranges(table, "Hurdles", DEPTH_COLUMN)]
    heights = len(lib.get_chooser_float_ranges(table, "Mantles", HEIGHT_COLUMN))
    if len(before) != 14 or heights != 15:
        log("not changed: the Hurdles table has %d depth cells (14 expected), the Mantles table %d height cells (15 expected)" % (len(before), heights))
    else:
        ok = all(lib.set_chooser_float_range(table, "Hurdles", DEPTH_COLUMN, row, lo, hi) for row, (lo, hi) in DEPTHS.items())
        ok = ok and all(lib.set_chooser_float_range(table, "Mantles", HEIGHT_COLUMN, row, lo, hi) for row, (lo, hi) in HEIGHTS.items())
        saved = ok and u.EditorAssetLibrary.save_loaded_asset(table, False)
        log("copy made %s | set %s saved %s" % (made, ok, saved))
        log("depth before: " + ", ".join(before))
        log("depth after: " + ", ".join(str(c) for c in lib.get_chooser_float_ranges(table, "Hurdles", DEPTH_COLUMN)))
        log("mantle height after: " + ", ".join(str(c) for c in lib.get_chooser_float_ranges(table, "Mantles", HEIGHT_COLUMN)))
except Exception as ex:
    log("error %r" % (ex,))
u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
