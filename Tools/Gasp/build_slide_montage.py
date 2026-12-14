# Imports the two GASP slide clips (FBX from the holding project, folder in SLIDE_FBX_DIR), builds AM_Slide from the run-in and
# slide of the entry clip joined to the stop-in-a-crouch clip where pose and root speed match best, and sets it as SlideMontage
# on BP_PlayerCharacter (the GASP player slides by stance: build_slide_databases.py). Safe to run again: existing clips and the
# montage are reused. Logs "[slide]".
import glob, math, os
import unreal as u
def log(m): u.log("[slide] " + m)
D = "/Game/Animations/Slide"
INTO, OUT = D + "/M_Neutral_Slide_FootOut_Into_Lfoot", D + "/M_Neutral_Slide_FootOut_Out_Idle_Crouch"
INTO_START, OUT_END = 0.60, 1.10  # the entry clip runs for 0.6 s first; the stop clip stands still in the crouch from 1.0 s
SPINE = ["pelvis", "spine_01", "spine_02", "spine_03", "spine_04", "spine_05"]
CHAINS = [["pelvis", "thigh_l", "calf_l", "foot_l"], ["pelvis", "thigh_r", "calf_r", "foot_r"],
          SPINE + ["clavicle_l", "upperarm_l", "lowerarm_l", "hand_l"], SPINE + ["clavicle_r", "upperarm_r", "lowerarm_r", "hand_r"]]
def pose(seq, t):
    out = {}
    for chain in CHAINS:
        cs = None
        for b in chain:
            local = u.AnimationLibrary.get_bone_pose_for_time(seq, b, t, False)
            cs = local if cs is None else u.MathLibrary.compose_transforms(local, cs)
        out[chain[-1]] = cs.translation
        out["pelvis"] = u.AnimationLibrary.get_bone_pose_for_time(seq, "pelvis", t, False).translation
    return out
def speed(seq, t):
    a = u.AnimationLibrary.get_bone_pose_for_time(seq, "root", max(0.0, t - 1 / 60.0), False).translation
    b = u.AnimationLibrary.get_bone_pose_for_time(seq, "root", t + 1 / 60.0, False).translation
    return math.hypot(b.x - a.x, b.y - a.y) * 30.0
def travel(seq, t0, t1):
    a = u.AnimationLibrary.get_bone_pose_for_time(seq, "root", t0, False).translation
    b = u.AnimationLibrary.get_bone_pose_for_time(seq, "root", t1, False).translation
    return math.hypot(b.x - a.x, b.y - a.y)
try:
    skel = u.load_asset("/Game/Characters/Mannequins/Meshes/SK_Mannequin")
    at = u.AssetToolsHelpers.get_asset_tools()
    tasks = []
    for f in sorted(glob.glob(os.path.join(os.environ.get("SLIDE_FBX_DIR", ""), "*.fbx"))):
        if u.EditorAssetLibrary.does_asset_exist(D + "/" + os.path.splitext(os.path.basename(f))[0]):
            continue
        ui = u.FbxImportUI()
        for k, v in (("import_mesh", False), ("import_as_skeletal", True), ("import_animations", True), ("import_materials", False), ("import_textures", False), ("skeleton", skel)):
            ui.set_editor_property(k, v)
        ui.set_editor_property("mesh_type_to_import", u.FBXImportType.FBXIT_ANIMATION)
        t = u.AssetImportTask()
        for k, v in (("filename", f), ("destination_path", D), ("automated", True), ("save", True), ("replace_existing", False), ("options", ui)):
            t.set_editor_property(k, v)
        tasks.append(t)
    if tasks:
        at.import_asset_tasks(tasks)
    into, out = u.load_asset(INTO), u.load_asset(OUT)
    for seq in (into, out):
        seq.set_editor_property("enable_root_motion", True)
        u.EditorAssetLibrary.save_asset(seq.get_path_name())
        log("clip %s %.2f s skeleton %s imported now %s" % (seq.get_name(), seq.get_play_length(), seq.get_skeleton().get_name(), bool(tasks)))

    best = None
    for ki in range(33, 43):          # entry clip 1.10..1.40 s: just down in the slide, to keep it short
        ti = ki / 30.0
        pi, vi = pose(into, ti), speed(into, ti)
        for ko in range(0, 10):       # stop clip 0..0.30 s
            to = ko / 30.0
            po = pose(out, to)
            d = math.sqrt(sum((pi[k] - po[k]).length_squared() for k in pi) / len(pi))
            cost = d + abs(vi - speed(out, to)) * 0.2  # a speed step in the middle of the slide shows more than a few cm of pose
            if best is None or cost < best[0]:
                best = (cost, d, ti, to, vi, speed(out, to))
    _, d, ti, to, vi, vo = best
    log("join: entry clip %.3f -> stop clip %.3f | pose %.1f cm apart | root speed %d -> %d cm/s" % (ti, to, d, round(vi), round(vo)))

    ref = u.load_asset("/Game/Animations/Parkour/AM_Parkour_Vault_Run")
    m = u.load_asset(D + "/AM_Slide")
    if not m:
        fac = u.AnimMontageFactory()
        fac.set_editor_property("source_animation", into)
        fac.set_editor_property("target_skeleton", skel)
        m = at.create_asset("AM_Slide", D, u.AnimMontage, fac)
    # Python cannot set where a segment starts in the montage: the pieces are laid out in C++.
    made = u.ARAnimAssetLibrary.set_montage_segments(m, [into, out], [INTO_START, to], [ti, OUT_END])
    if not made:
        raise RuntimeError("set_montage_segments failed: AM_Slide not saved")
    length = (ti - INTO_START) + (OUT_END - to)
    if ref:
        tracks = m.get_editor_property("slot_anim_tracks")
        slot = tracks[0]
        slot.set_editor_property("slot_name", ref.get_editor_property("slot_anim_tracks")[0].get_editor_property("slot_name"))
        tracks[0] = slot
        m.set_editor_property("slot_anim_tracks", tracks)
    if ref:
        for k in ("blend_in", "blend_out", "blend_mode_in", "blend_mode_out", "blend_out_trigger_time"):
            m.set_editor_property(k, ref.get_editor_property(k))
    saved = u.EditorAssetLibrary.save_loaded_asset(m, False)
    segs = m.get_editor_property("slot_anim_tracks")[0].get_editor_property("anim_track").get_editor_property("anim_segments")
    log("AM_Slide: segments set %s, wanted %.3f s, play length %.3f s, %d segments (%s), slot %s, travel %d + %d cm, saved %s" % (
        made, length, m.get_play_length(), len(segs),
        "; ".join("%s %.3f-%.3f at %.3f" % (s.get_editor_property("anim_reference").get_name()[-14:], s.get_editor_property("anim_start_time"), s.get_editor_property("anim_end_time"), s.get_editor_property("start_pos")) for s in segs),
        m.get_editor_property("slot_anim_tracks")[0].get_editor_property("slot_name"),
        round(travel(into, INTO_START, ti)), round(travel(out, to, OUT_END)), saved))

    bp = u.load_asset("/Game/Blueprints/Character/BP_PlayerCharacter")
    cdo = u.get_default_object(bp.generated_class())
    was = cdo.get_editor_property("slide_montage")
    if was != m:
        cdo.set_editor_property("slide_montage", m)
        ok = u.EditorAssetLibrary.save_loaded_asset(bp, False)
        log("%s: SlideMontage was %s, now %s, saved %s" % (bp.get_name(), was.get_name() if was else None, cdo.get_editor_property("slide_montage").get_name(), ok))
    else:
        log("%s: SlideMontage already %s" % (bp.get_name(), m.get_name()))
    log("DONE")
except Exception as ex:
    log("error %r" % (ex,))
u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
