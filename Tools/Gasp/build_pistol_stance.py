"""Builds the pistol stance trial in /Game/Animations/Pistol/Trial (git-ignored): looped clips, databases, chooser rows, anim
blueprint, player, game mode and map. Writes only there, and can be run again.

Needs /Game/GASP_Manny, BP_PlayerCharacter_Techwear and L_GunMotion, which exist on the developer's PC only.
Run with the editor closed (Docs/rules/editor-python.md). Prints [PISTOL] lines to the log.
"""
import traceback

import unreal

OUT = "/Game/Animations/Pistol/Trial/"
PISTOL = "/Game/Characters/Mannequins/Anims/Pistol/"
PLAYER = "/Game/GASP_Manny/Player/Blueprints/Character/"
MANNEQUIN = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Animations/"
DATABASES = MANNEQUIN + "MotionMatchingData/Databases/Dense/"
DIRECTIONS = ("Fwd", "Fwd_Left", "Fwd_Right", "Left", "Right", "Bwd", "Bwd_Left", "Bwd_Right")
GROUND, STANCE = "GASP.Movement.Mode.OnGrounded", "GASP.Stance.PistolAiming"

assets = unreal.EditorAssetLibrary
library = unreal.ARAnimAssetLibrary
anim = unreal.AnimationLibrary
poses = unreal.AnimPoseExtensions
maths = unreal.MathLibrary
FLOAT = unreal.RawCurveTrackTypes.RCT_FLOAT
ONE = unreal.Vector(1, 1, 1)


def log(message):
    unreal.log("[PISTOL] " + str(message))


def need(ok, what):
    if not ok:
        raise RuntimeError("failed: " + what)
    return ok


def save(asset):
    need(assets.save_loaded_asset(asset, False), "save " + asset.get_name())


def copy(source, name):
    if assets.does_asset_exist(OUT + name):
        return unreal.load_asset(OUT + name)
    return need(assets.duplicate_asset(source, OUT + name), "copy " + source)


def child(name, parent_path):
    if assets.does_asset_exist(OUT + name):
        return unreal.load_asset(OUT + name)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.load_asset(parent_path).generated_class())
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, OUT[:-1], unreal.Blueprint, factory)


def edit_defaults(blueprint, values):
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    defaults = unreal.get_default_object(blueprint.generated_class())
    for name, value in values.items():
        owner, _, field = name.rpartition(".")
        (defaults.get_editor_property(owner) if owner else defaults).set_editor_property(field, value)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    save(blueprint)


# weapon_r's keys point backward in half of the clips and are not played at runtime (the bone keeps its reference pose), so the
# pistol is placed from the hand: where the idle clip's grip holds it.
GRIP = maths.compose_transforms(unreal.Transform(unreal.Vector(2, 0, -6), unreal.Rotator(0, 0, 0), ONE),
                                unreal.Transform(unreal.Vector(-7.3, 3.6, -1.4), unreal.Rotator(3.2, -5.8, 176.4), ONE))
WEAPON_BONE_IN_HAND = unreal.Transform(unreal.Vector(-1.2, 1.3, -0.5), unreal.Rotator(-11.6, 15.8, -8.5), ONE)


def set_curve(clip, name, times, values):
    if name in [str(curve) for curve in anim.get_animation_curve_names(clip, FLOAT)]:
        anim.remove_curve(clip, name)
    anim.add_curve(clip, name, FLOAT, False)
    anim.add_float_curve_keys(clip, name, times, values)


def build_clip(source, name, moving, like):
    clip = copy(PISTOL + source, name)
    for flag in ("enable_root_motion", "root_motion_root_lock", "force_root_lock"):
        clip.set_editor_property(flag, like.get_editor_property(flag))
    clip.set_editor_property("loop", True)

    count = anim.get_num_frames(clip)
    step = clip.get_play_length() / count
    options = unreal.AnimPoseEvaluationOptions()
    frames = [poses.get_anim_pose_at_frame(clip, i, options) for i in range(count + 1)]

    def track(bone):
        return [poses.get_bone_pose(frame, bone, unreal.AnimPoseSpaces.WORLD) for frame in frames]

    # Foot placement plants a foot while its FootSpeed curve is low; without the curves the feet slide.
    for side in "lr":
        ball = [pose.translation for pose in track("ball_" + side)]
        speed = [(ball[i + 1] - ball[i]).length() / step for i in range(count)]
        speed = [(speed[i] + speed[i - 1]) / 2 for i in range(count)]
        set_curve(clip, "FootSpeed_" + side.upper(), [i * step for i in range(count + 1)], speed + speed[:1])
    root = [pose.translation for pose in track("root")]
    travel = (root[-1] - root[0]).length() / clip.get_play_length()
    set_curve(clip, "MoveData_Speed", [0.0], [travel])
    for name in ("Enable_OrientationWarping", "Enable_PlayRateWarping") if moving else ():
        set_curve(clip, name, [0.0], [1.0])

    # An earlier version of this script left these two behind.
    for name in ("PistolAimPitch", "PistolAimYaw"):
        anim.remove_curve(clip, name)
    save(clip)
    log("%s speed %.0f" % (clip.get_name(), travel))
    return clip


def build_database(source, name, clips):
    # An existing database keeps its rows, and the engine rebuilds its index when a clip changes.
    if assets.does_asset_exist(OUT + name):
        return unreal.load_asset(OUT + name)
    database = copy(DATABASES + source, name)
    zeros = [0.0] * len(clips)
    need(library.set_pose_search_animations(database, clips, zeros, zeros, 0), "index " + name)
    save(database)
    return database


def build_map(game_mode):
    level = OUT + "L_PistolTrial"
    if not assets.does_asset_exist(level):
        need(assets.duplicate_asset("/Game/Maps/L_GunMotion", level), "copy map")
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    need(levels.load_level(level), "load map")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in actors.get_all_level_actors():
        if actor.get_class().get_name() == "ARGunMotionTest":
            actors.destroy_actor(actor)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", game_mode.generated_class())
    need(levels.save_current_level(), "save map")


def main():
    like = unreal.load_asset(next(path for path in assets.list_assets(MANNEQUIN + "Walk") if str(path).endswith("M_Neutral_Walk_Loop_F")))
    idle = build_database("PSD_Dense_Stand_Idles", "PSD_PistolStance_Idle", [build_clip("MF_Pistol_Idle_ADS", "A_PistolStance_Idle", False, like)])
    walk = build_database("PSD_Dense_Stand_Walk_Loops", "PSD_PistolStance_Walk",
                          [build_clip("Walk/MF_Pistol_Walk_" + d, "A_PistolStance_Walk_" + d, True, like) for d in DIRECTIONS])

    table = copy(PLAYER + "CHT_PoseSearchDatabases_Player", "CHT_PoseSearchDatabases_PistolTrial")
    need(library.set_chooser_asset_row(table, [GROUND, STANCE, "GASP.Movement.State.Idle", ""], idle), "idle row")
    need(library.set_chooser_asset_row(table, [GROUND, STANCE, "GASP.Movement.State.Moving", ""], walk), "walk row")
    save(table)
    blueprint = copy(PLAYER + "ABP_GASP_Player", "ABP_GASP_PistolTrial")
    edit_defaults(blueprint, {"locomotion_table": table})

    offset = maths.make_relative_transform(GRIP, WEAPON_BONE_IN_HAND)
    player = child("BP_Player_PistolTrial", "/Game/Blueprints/Character/BP_PlayerCharacter_Techwear")
    edit_defaults(player, {
        "mesh.anim_class": blueprint.generated_class(),
        "pistol_stance": True,
        "pistol_recoil_anim": unreal.load_asset(PISTOL + "MM_Pistol_Fire"),
        "pistol_mesh_component.relative_location": offset.translation,
        "pistol_mesh_component.relative_rotation": offset.rotation.rotator(),
    })
    game_mode = child("BP_GameMode_PistolTrial", "/Game/Blueprints/Core/BP_GameMode")
    edit_defaults(game_mode, {"default_pawn_class": player.generated_class()})
    build_map(game_mode)
    log("done")


try:
    main()
except Exception:
    log("ERROR " + traceback.format_exc().replace("\n", " // "))
