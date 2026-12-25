import unreal as u

from migration import check, log, require, save

# The copy keeps the UEFN rows, but its skeleton has Manny's left/right correctives too;
# a bone without a row mirrors onto itself, which bends those correctives the wrong way in mirrored clips.
TABLE = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Rigs/MDT_UEFN_Mannequin"


def unpaired(table):
    pose = u.AnimPoseExtensions.get_reference_pose(table.get_editor_property("skeleton"))
    rows = {str(n).lower() for n in u.DataTableFunctionLibrary.get_data_table_column_as_string(table, "Name")}
    return [str(b) for b in u.AnimPoseExtensions.get_bone_names(pose)
            if str(b).lower().endswith(("_l", "_r")) and str(b).lower() not in rows]


def mirror(_plan):
    table = u.load_asset(TABLE)
    require(table is not None, f"missing {TABLE}")
    before = unpaired(table)
    added = u.ARAnimAssetLibrary.add_missing_mirror_rows(table)
    require(added >= 0, "add_missing_mirror_rows failed")
    save(TABLE)
    after = unpaired(table)
    log(f"mirror added={added} unpaired before={len(before)} after={len(after)} {after}")
    require(not after, "bones still without a mirror row")
    check()
