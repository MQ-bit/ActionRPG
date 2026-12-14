"""Sets the translation retargeting of the player skeleton so UEFN-skeleton clips do not distort the mesh (headless editor).

SKEL_Survival_Character came with almost every bone on AnimationScaled. That keeps bone lengths, but it takes the direction of each
bone's offset from the clip, and the GASP clips are made on the UEFN mannequin, whose bones point differently: measured on
BP_PlayerCharacter_GASP, 66 of 150 bones sat more than 0.5 cm from where the mesh is skinned for them (hand 7.3 cm, forearm 6.6 cm).
Skeleton mode uses the mesh's own offsets instead.

Only the bones the UEFN skeleton also has are changed. The other bones (correctives such as clavicle_pec and thigh_bck) get no track
from a UEFN clip, and the Manny clips of BP_PlayerCharacter move them by up to 2 cm, which Skeleton mode would throw away.
The pelvis stays AnimationScaled so its height follows the clip, scaled to this body. The weapon bones stay because clips place them.
The leg bones stay too: with them on Skeleton the blend from GASP running into a parkour montage put the foot 0.7 cm deeper into
the obstacle and the motion regression failed (mantle h115 run400, feet over the 8.0 limit). That leaves the calf 2.6 cm off.
Root and IK bones are on Animation and are not touched.

Content/Survival_Character is not in the repository, so run this again after the asset pack is imported anew. Bones already set are
left alone.

Run with the editor closed:
  UnrealEditor-Cmd.exe <uproject> -ExecCmds="py <this file>" -unattended -nullrhi -nosplash -ABSLOG=<log>
The log line "GASP_RETARGET result ..." tells what happened.
"""
import unreal

ASSET = "/Game/Survival_Character/Meshes/SKEL_Survival_Character"
CLIP_SKELETON = "/GASP/GASP/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin"
KEEP_SCALED = ("pelvis", "weapon_l", "weapon_r")
KEEP_SCALED_PREFIXES = ("thigh_", "calf_", "foot_")


def bone_modes(skeleton):
    return [str(line).split("=", 1) for line in unreal.ARAnimAssetLibrary.get_translation_retargeting(skeleton)][1:]


def apply():
    skeleton = unreal.load_asset(ASSET)
    clip_skeleton = unreal.load_asset(CLIP_SKELETON)
    if skeleton is None or clip_skeleton is None:
        unreal.log("GASP_RETARGET result could-not-run: %s or %s not found" % (ASSET, CLIP_SKELETON))
        return
    clip_bones = {bone.lower() for bone, _ in bone_modes(clip_skeleton)}
    bones = [bone for bone, mode in bone_modes(skeleton)
             if mode == "AnimationScaled" and bone.lower() in clip_bones and bone.lower() not in KEEP_SCALED
             and not bone.lower().startswith(KEEP_SCALED_PREFIXES)]
    changed = sum(
        bool(unreal.ARAnimAssetLibrary.set_translation_retargeting(skeleton, bone, unreal.BoneTranslationRetargetingMode.SKELETON, False))
        for bone in bones)
    saved = changed == len(bones) and (not bones or unreal.EditorAssetLibrary.save_asset(ASSET, True))
    counts = {}
    for _, mode in bone_modes(skeleton):
        counts[mode] = counts.get(mode, 0) + 1
    unreal.log("GASP_RETARGET result %d of %d bones set to Skeleton, saved %s | now %s" % (changed, len(bones), saved, sorted(counts.items())))


try:
    apply()
except Exception as error:
    unreal.log("GASP_RETARGET result could-not-run: %r" % error)
unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
