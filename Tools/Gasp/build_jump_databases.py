"""The clips and the databases a jump in motion is picked from while it rises (UARGaspAnimInstance::MovingJump, ADR-61, ADR-70; headless editor `py`).
Logs "[JUMP]". Everything it writes is git-ignored and made again."""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pack_clips import EAL, log, save, start

DIR = "/Game/Parkour/Jump/"
ANIMATIONS = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Animations/"
# Its schema, weights and cost biases are kept; only the clip differs.
LIKE = ANIMATIONS + "MotionMatchingData/Databases/Dense/PSD_Dense_Jumps"
# Clip and the seconds of it a jump may start from: the foot has just left the ground, and the clip still lands when the body does. GASP
# lets nothing in after the push-off, so the copies carry their own block. The foot that pushes off ends up behind.
CLIPS = {
    "RunJump_LeftAhead": ("Run_Rfoot", 0.36, 0.4),
    "RunJump_RightAhead": ("Run_Lfoot", 0.36, 0.4),
    "WalkJump_LeftAhead": ("Walk_Rfoot", 0.58, 0.62),
    "WalkJump_RightAhead": ("Walk_Lfoot", 0.62, 0.66),
}
JUMP_SOUND = "/Game/GASP_Base/GASP/Blueprints/AnimNotifies/BP_AnimNotify_FoleyEvent_Jump"


def copy(source, path):
    if not EAL.does_asset_exist(path):
        EAL.duplicate_asset(source, path)
    return unreal.load_asset(path)


def run():
    notes, clips, databases = unreal.AnimationLibrary, {}, {}
    sound = EAL.load_blueprint_class(JUMP_SOUND)
    if not sound:
        raise RuntimeError("no " + JUMP_SOUND)
    for name, (source, _, last) in CLIPS.items():
        clip = clips[name] = copy(ANIMATIONS + "Jump/M_Neutral_Jump_F_Start_" + source, DIR + "A_" + name)
        notes.remove_all_animation_notify_tracks(clip)
        notes.add_animation_notify_track(clip, "MotionMatching")
        notes.add_animation_notify_state_event(clip, "MotionMatching", last, clip.get_play_length() - last, unreal.AnimNotifyState_PoseSearchBlockTransition)
        # GASP has it before the push-off, which these jumps skip.
        notes.add_animation_notify_track(clip, "Sound")
        notes.add_animation_notify_event(clip, "Sound", last + 0.01, sound)
        save(clip)
    for name, clip in clips.items():
        path = DIR + "PSD_" + name
        made = EAL.does_asset_exist(path)
        database = databases[name] = copy(LIKE, path)
        # The rows only name the clip and its first second. Set again on a database the running editor has indexed, its new index fails.
        if not made:
            unreal.ARAnimAssetLibrary.set_pose_search_animations(database, [clip], [CLIPS[name][1]], [clip.get_play_length()])
            save(database)
    # Saving one starts the others over, so they are only looked at once all are saved.
    for name, database in databases.items():
        if not unreal.ARAnimAssetLibrary.build_pose_search_index(database):
            raise RuntimeError("no index for " + name)
        log("%s: %s" % (name, unreal.ARAnimAssetLibrary.get_pose_search_rows(database)))
    log("DONE")


start("JUMP", run)
