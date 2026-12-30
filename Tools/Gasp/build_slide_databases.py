# Puts the GASP slide clips into motion matching for the GASP player (headless editor). Logs "[slidemm]".
# 1. Imports the slide FBX files (holding project export, folder in SLIDE_MM_FBX_DIR) onto the plugin's UEFN skeleton, the one the
#    plugin's Pose Search schema reads.
# 2. Builds three databases from copies of a plugin database (normalization set and cost settings) on a copy of its schema with the
#    plugin's mirror table: the glide and crouch-out clips are also searched mirrored, so the leg out in front follows the foot the
#    slide starts on.
# 3. Copies the plugin's database chooser and adds a row per slide stance tag.
# 4. Makes a child of the plugin's anim blueprint that uses the copy, and sets it on BP_PlayerCharacter_GASP (whose slide montage
#    is cleared: the GASP player slides by stance).
# Safe to run again: existing assets are reused; the databases are rebuilt, the rest is saved only when a value changes.
import glob, math, os
import unreal as u
def log(m): u.log("[slidemm] " + m)
MM = "/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/"
CLIPS = "/Game/Animations/Slide/UEFN"
OURS = "/Game/Blueprints/Character"
P = "M_Neutral_Slide_FootOut_"
GROUND = "GASP.Movement.Mode.OnGrounded"
# Pose Search mirror option per database: 0 original only, 1 mirrored only, 2 both (SLIDE_MM_MIRROR sets all three, for a diagnosis).
# The run-out stays unmirrored: mirrored, its end jumps to another frame just before the sprint loops take over (feet pop).
MIRROR = {"PSD_Slide": 2, "PSD_Slide_ToCrouch": 2, "PSD_Slide_ToStand": 0}
if os.environ.get("SLIDE_MM_MIRROR"):
    MIRROR = dict.fromkeys(MIRROR, int(os.environ["SLIDE_MM_MIRROR"]))
SLIDE, TO_CROUCH, TO_STAND = "GASP.Stance.Sliding", "GASP.Stance.SlidingToCrouch", "GASP.Stance.SlidingToStand"
# database: (clip, searched from, to) in seconds; 0, 0 is the whole clip. The entry clips skip their first run (the player already
# sprints); the stop clips only hold the end pose after 0.75 s.
DATABASES = {
    "PSD_Slide": [("Into_Lfoot", 0.55, 2.0), ("Into_Rfoot", 0.55, 2.0), ("Loop", 0.0, 0.0)],
    "PSD_Slide_ToCrouch": [("Out_Idle_Crouch", 0.0, 1.5), ("Out_Moving_Crouch", 0.0, 1.5)],
    "PSD_Slide_ToStand": [("Out_Idle_Stand", 0.0, 1.5), ("Out_Moving_Run", 0.0, 1.5)],
}
ROWS = [("PSD_Slide", SLIDE), ("PSD_Slide_ToCrouch", TO_CROUCH), ("PSD_Slide_ToStand", TO_STAND)]
def root(seq, t): return u.AnimationLibrary.get_bone_pose_for_time(seq, "root", t, False).translation
def speed(seq, t):
    a, b = root(seq, max(0.0, t - 1 / 60.0)), root(seq, t + 1 / 60.0)
    return math.hypot(b.x - a.x, b.y - a.y) * 30.0
def copy_of(source, name):
    path = OURS + "/" + name
    made = not u.EditorAssetLibrary.does_asset_exist(path)
    return (u.EditorAssetLibrary.duplicate_asset(source, path) if made else u.load_asset(path)), made
try:
    lib, eal, at = u.ARAnimAssetLibrary, u.EditorAssetLibrary, u.AssetToolsHelpers.get_asset_tools()
    skel = u.load_asset("/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin")
    like = u.load_asset("/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Animations/Crouch/M_Neutral_Crouch_Loop_F")
    tasks = []
    for f in sorted(glob.glob(os.path.join(os.environ.get("SLIDE_MM_FBX_DIR", ""), "*.fbx"))):
        if eal.does_asset_exist(CLIPS + "/" + os.path.splitext(os.path.basename(f))[0]):
            continue
        ui = u.FbxImportUI()
        for k, v in (("import_mesh", False), ("import_as_skeletal", True), ("import_animations", True), ("import_materials", False), ("import_textures", False), ("skeleton", skel)):
            ui.set_editor_property(k, v)
        ui.set_editor_property("mesh_type_to_import", u.FBXImportType.FBXIT_ANIMATION)
        t = u.AssetImportTask()
        for k, v in (("filename", f), ("destination_path", CLIPS), ("automated", True), ("save", True), ("replace_existing", False), ("options", ui)):
            t.set_editor_property(k, v)
        tasks.append(t)
    if tasks:
        at.import_asset_tasks(tasks)
    clips = {}
    for name in sorted(set(c for rows in DATABASES.values() for c, _, _ in rows)):
        seq = u.load_asset(CLIPS + "/" + P + name)
        wanted = [(k, like.get_editor_property(k)) for k in ("enable_root_motion", "root_motion_root_lock", "force_root_lock")] + [("loop", name == "Loop")]
        changed = [k for k, v in wanted if seq.get_editor_property(k) != v]
        for k, v in wanted:
            if k in changed:
                seq.set_editor_property(k, v)
        if changed:
            eal.save_loaded_asset(seq, False)
        clips[name] = seq
        log("clip %s: %.2f s, skeleton %s, loop %s, root motion %s | speed each 0.25 s to 2 s: %s | pelvis height at 0, 0.5, 1, 1.5 s: %s" % (
            name, seq.get_play_length(), seq.get_skeleton().get_name(), seq.get_editor_property("loop"), seq.get_editor_property("enable_root_motion"),
            " ".join("%d" % round(speed(seq, k * 0.25)) for k in range(0, 9)),
            " ".join("%d" % round(u.AnimationLibrary.get_bone_pose_for_time(seq, "pelvis", k * 0.5, False).translation.z) for k in range(0, 4))))
    log("imported now: %d clips" % len(tasks))

    mirror = u.load_asset("/Game/GASP_Base/GASP/Characters/UEFN_Mannequin/Rigs/MDT_UEFN_Mannequin")
    schema, made = copy_of(MM + "Schemas/PSS_Default", "PSS_Slide")
    if not lib.set_pose_search_schema_mirror_table(schema, mirror):
        raise RuntimeError("could not set the mirror table on PSS_Slide: nothing saved")
    log("PSS_Slide: copy made %s, mirror table %s (skeleton %s, %d rows), saved %s" % (
        made, mirror.get_name(), mirror.get_editor_property("skeleton").get_name(), len(u.DataTableFunctionLibrary.get_data_table_row_names(mirror)),
        eal.save_loaded_asset(schema, False)))
    source_db = MM + "Databases/Dense/PSD_Dense_Crouch_Walk_Loops"
    dbs, any_made = {}, False
    for name, rows in DATABASES.items():
        db, made = copy_of(source_db, name)
        any_made = any_made or made
        db.set_editor_property("schema", schema)
        built = lib.set_pose_search_animations(db, [clips[c] for c, _, _ in rows], [a for _, a, _ in rows], [b for _, _, b in rows], MIRROR[name])
        if not built:
            raise RuntimeError("set_pose_search_animations failed for %s: nothing saved" % name)
        saved = eal.save_loaded_asset(db, False)
        dbs[name] = db
        log("%s: copy made %s, %d animations (%s), index built %s, schema %s, normalization set %s, saved %s" % (
            name, made, db.get_num_animation_assets(), ", ".join("%s %.1f-%.1f" % r for r in rows), built,
            db.get_editor_property("schema").get_name(), db.get_editor_property("normalization_set").get_name() if db.get_editor_property("normalization_set") else None, saved))

    table, made = copy_of(MM + "CHT_PoseSearchDatabases_Dense", "CHT_PoseSearchDatabases_Player")
    # Rows point at the database assets, so they only need setting when a database or the table is new.
    if made or any_made:
        for name, stances in ROWS:
            log("chooser row %s for stance %s: set %s" % (name, stances, lib.set_chooser_asset_row(table, [GROUND, stances, "", ""], dbs[name])))
        log("CHT_PoseSearchDatabases_Player: copy made %s, saved %s" % (made, eal.save_loaded_asset(table, False)))

    parent = u.load_asset("/Game/GASP_Base/GASP/Blueprints/ABP_GASP_Character")
    abp = u.load_asset(OURS + "/ABP_GASP_Player")
    made = abp is None
    if made:
        fac = u.AnimBlueprintFactory()
        fac.set_editor_property("parent_class", parent.generated_class())
        fac.set_editor_property("target_skeleton", skel)
        abp = at.create_asset("ABP_GASP_Player", OURS, u.AnimBlueprint, fac)
    u.BlueprintEditorLibrary.compile_blueprint(abp)
    acdo = u.get_default_object(abp.generated_class())
    was = acdo.get_editor_property("locomotion_table")
    if was != table:
        acdo.set_editor_property("locomotion_table", table)
        u.BlueprintEditorLibrary.compile_blueprint(abp)
        acdo = u.get_default_object(abp.generated_class())
    log("ABP_GASP_Player: made %s, parent %s, locomotion table was %s, now %s, saved %s" % (
        made, abp.generated_class().get_super_class().get_name() if hasattr(abp.generated_class(), "get_super_class") else parent.get_name(),
        was.get_name() if was else None, acdo.get_editor_property("locomotion_table").get_name(), eal.save_loaded_asset(abp, False) if made or was != table else "unchanged"))

    # Only a new anim blueprint needs wiring; resaving the pawn on every run would also rewrite local edits to it.
    if made:
        bp = u.load_asset(OURS + "/BP_PlayerCharacter_GASP")
        cdo = u.get_default_object(bp.generated_class())
        was_anim, was_montage = cdo.mesh.get_editor_property("anim_class"), cdo.get_editor_property("slide_montage")
        cdo.mesh.set_editor_property("anim_class", abp.generated_class())
        cdo.set_editor_property("slide_montage", None)
        log("BP_PlayerCharacter_GASP: anim class was %s, now %s | slide montage was %s, now %s | saved %s" % (
            was_anim.get_name() if was_anim else None, cdo.mesh.get_editor_property("anim_class").get_name(),
            was_montage.get_name() if was_montage else None, cdo.get_editor_property("slide_montage"), eal.save_loaded_asset(bp, False)))
    else:
        log("BP_PlayerCharacter_GASP: not touched (the anim blueprint already existed)")
    log("DONE")
except Exception as ex:
    import traceback
    log("error %r %s" % (ex, traceback.format_exc().replace("\n", " | ")[-600:]))
u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
