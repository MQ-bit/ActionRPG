"""The clips and the two databases a running jump is picked from while it rises (UARGaspAnimInstance::RunningJump, ADR-61; headless editor `py`).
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
# The foot that pushes off ends up behind.
CLIPS = {"LeftAhead": "Rfoot", "RightAhead": "Lfoot"}
# Seconds of the clip a jump may start from: the foot has just left the ground, and the clip still lands when the body does. GASP lets
# nothing in after 0.30, before the push-off, so the copies carry their own block.
FIRST, LAST = 0.36, 0.4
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
    for side, foot in CLIPS.items():
        clip = clips[side] = copy(ANIMATIONS + "Jump/M_Neutral_Jump_F_Start_Run_" + foot, DIR + "A_RunJump_" + side)
        notes.remove_all_animation_notify_tracks(clip)
        notes.add_animation_notify_track(clip, "MotionMatching")
        notes.add_animation_notify_state_event(clip, "MotionMatching", LAST, clip.get_play_length() - LAST, unreal.AnimNotifyState_PoseSearchBlockTransition)
        # GASP has it at 0.32, which these jumps skip.
        notes.add_animation_notify_track(clip, "Sound")
        notes.add_animation_notify_event(clip, "Sound", LAST + 0.01, sound)
        save(clip)
    for side, clip in clips.items():
        path = DIR + "PSD_RunJump_" + side
        made = EAL.does_asset_exist(path)
        database = databases[side] = copy(LIKE, path)
        # The rows only name the clip and FIRST. Set again on a database the running editor has indexed, its new index fails.
        if not made:
            unreal.ARAnimAssetLibrary.set_pose_search_animations(database, [clip], [FIRST], [clip.get_play_length()])
            save(database)
    # Saving one starts the others over, so they are only looked at once all are saved.
    for side, database in databases.items():
        if not unreal.ARAnimAssetLibrary.build_pose_search_index(database):
            raise RuntimeError("no index for " + side)
        log("%s: %s" % (side, unreal.ARAnimAssetLibrary.get_pose_search_rows(database)))
    log("DONE")


start("JUMP", run)
