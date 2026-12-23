"""Bakes A_StunGun_Fire: the first pose of the pistol hold (MF_Pistol_Idle_ADS) plus the recoil of MM_Pistol_Fire, as a full-pose clip.

Played over the looping hold in the same slot the two share the weight, so half the recoil shows. The additive original cannot be used
there: the slot counts its weight too, so only half of the hold stays (Docs/features/combat/decisions.md, ADR-16).
Run with the editor closed: UnrealEditor-Cmd <uproject> -run=pythonscript -script=<this file>
"""
import unreal

PISTOL = "/Game/Characters/Mannequins/Anims/Pistol/"
OUT = "/Game/Animations/StunGun/A_StunGun_Fire"
SPACE = unreal.AnimPoseSpaces.LOCAL


def bake():
    lib = unreal.EditorAssetLibrary
    poses = unreal.AnimPoseExtensions
    options = unreal.AnimPoseEvaluationOptions()
    hold = unreal.load_asset(PISTOL + "MF_Pistol_Idle_ADS")
    recoil = unreal.load_asset(PISTOL + "MM_Pistol_Fire")
    if not lib.does_asset_exist(OUT):
        lib.duplicate_asset(PISTOL + "MM_Pistol_Fire", OUT)
    clip = unreal.load_asset(OUT)
    clip.set_editor_property("additive_anim_type", unreal.AdditiveAnimationType.AAT_NONE)

    frames = unreal.AnimationLibrary.get_num_frames(recoil)
    length = recoil.get_play_length()
    samples = [poses.get_anim_pose_at_time(recoil, length * i / frames, options) for i in range(frames + 1)]
    rest = samples[-1]
    base = poses.get_anim_pose_at_time(hold, 0.0, options)

    controller = clip.controller
    controller.open_bracket("Bake stun gun recoil")
    for bone in poses.get_bone_names(base):
        start = poses.get_bone_pose(base, bone, SPACE)
        undo = poses.get_bone_pose(rest, bone, SPACE).rotation.inversed()
        turns = [start.rotation * (undo * poses.get_bone_pose(s, bone, SPACE).rotation) for s in samples]
        count = len(turns)
        if bone not in unreal.AnimationLibrary.get_animation_track_names(clip):
            controller.add_bone_curve(bone)
        controller.set_bone_track_keys(bone, [start.translation] * count, turns, [start.scale3d] * count)
    controller.close_bracket()
    saved = lib.save_asset(OUT, False)
    unreal.log("[LOCO] baked %s: %d frames, %.2f s, saved %s" % (OUT, frames, length, saved))
    for time in (0.0, 0.05, 0.1, 0.2, length):
        now = poses.get_anim_pose_at_time(clip, time, options)
        world = lambda p, b: poses.get_bone_pose(p, b, unreal.AnimPoseSpaces.WORLD)
        moved = (world(now, "hand_r").translation - world(base, "hand_r").translation).length()
        up = unreal.MathLibrary.get_forward_vector(world(now, "weapon_r").rotation.rotator()).z
        unreal.log("[LOCO]   %.2f s: right hand %.1f cm off the hold, gun points %.0f deg up" % (time, moved, unreal.MathLibrary.deg_asin(up)))


bake()
