"""Clips to grab a ledge with and the pose search databases UARGA_LedgeHang::GrabDatabases picks from (ADR-59; headless editor `py`). Logs "[GRAB]".
LEDGE_HANG_SRC: see pack_clips.py. Run import_ledge_hang.py first. Everything it writes is git-ignored and made again."""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_ledge_hang import OUT, clear_wall, fingertip, from_root, reach, sample, shift_body
from pack_clips import EAL, FPS, hold_root, log, mix, read_clip, read_frames, retarget_clips, save, smooth, start, write, write_mirror

DIR = "/Game/Parkour/LedgeHang/"
SCHEMA_LIKE = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/Schemas/PSS_Traversal"
CLIPS = {
    "LeapBack": "Traversal_Climb_Leap_Behind",
    "LeapBackUp": "Traversal_Climb_Leap_Behind_Up",
    "LeapBackDown": "Traversal_Climb_Leap_Behind_Down",
    "FallCatch": "Traversal_Platform_LedgeGrabClimbOver_fromFalling_Alt",
    "WallRun": "Traversal_Wall_Climb_Start_Jump_fromRunning",
    "BracedToHang": "Traversal_Wall_Climb_4Limbs_Hold_Idle_To_Ledge_Climb_HangingIdle",
}
# Frames of the pack's clip: from, and where both hands hold. Before that a leap back still turns to the wall.
AIR = {"GrabBack": ("LeapBack", 28, 34), "GrabBackUp": ("LeapBackUp", 28, 34), "GrabBackDown": ("LeapBackDown", 18, 24), "GrabFall": ("FallCatch", 0, 9)}
WALL_RUN_HOLDS = 31
# From there to the end, as in A_LedgeHang_Grab: UARGA_LedgeHang counts back from the end.
HOLD_FRAMES = 18
# A hand comes to its place on the edge over these frames.
HAND_FRAMES = 4
# The pelvis above the root of a body in a jump, and how the root of an air clip comes in: the game warps it to where the body really is.
PELVIS_IN_AIR = (0.0, 0.0, 92.0)
APPROACH = (0.0, 45.0, 45.0)
# Seconds searched for a start: a late one leaves the body too little time to get there.
JUMP = [("Grab", 0.45, 0.6)]
IN_AIR = JUMP + [("GrabBack", 0.0, 0.1), ("GrabBackUp", 0.0, 0.1), ("GrabBackDown", 0.0, 0.1), ("GrabFall", 0.0, 0.2)]
DATABASES = {"Stand": [("Grab", 0.0, 0.4)], "Move": [("Grab", 0.333, 0.4)], "WallRun": [("GrabWallRun", 0.0, 0.4)], "Rise": IN_AIR, "Fall": IN_AIR}
COMPARED = ("foot_l", "foot_r", "hand_l", "hand_r", "head")
VELOCITY_WEIGHT = 0.3


def pin_hands(frames, holds, idle, hang):
    """From frame holds on both hands are where the idle has them on the edge; the body goes with them, and the arms take up what is left."""
    at = lambda frame, hand: unreal.Transform(fingertip(idle, hand)).multiply(hang).multiply(frame["root"].inverse()).translation
    for frame in frames[holds:]:
        shift_body(frame, at(frame, "b") - fingertip(frame, "b"))
    clear_wall(frames, hang)
    for index, frame in enumerate(frames):
        weight = smooth((index - holds + HAND_FRAMES) / HAND_FRAMES)
        for hand in "lr" if weight > 0 else "":
            now = fingertip(frame, hand)
            reach(frame, hand, now + (at(frame, hand) - now) * weight)


def hold(pose_at_frame, roots, idle):
    """The frames after the hands hold: the pose of the pack's clip, ending in the idle."""
    out = []
    for index in range(1, HOLD_FRAMES + 1):
        frame = mix(pose_at_frame(index), idle, smooth(index / (HOLD_FRAMES - 3)))
        frame["root"] = roots[min(index, len(roots)) - 1]
        out.append(frame)
    return out


def legs_down(braced):
    """From the braced pose the pack's clips end in to the straight hang."""
    clip = read_frames("BracedToHang")
    hold_root(clip, clip[-1]["root"])
    return lambda index: mix(braced, sample(clip, index / HOLD_FRAMES * (len(clip) - 1) / FPS), smooth(index / 5))


def air_clip(role, idle):
    source, first, holds = AIR[role]
    clip = read_frames(source)
    hold_root(clip, clip[holds]["root"])
    hang, count = idle["root"], holds - first
    held = dict(clip[holds])
    shift_body(held, fingertip(idle, "b") - fingertip(held, "b"))
    out = []
    for index in range(count + 1):
        frame, part = clip[first + index], index / count
        pelvis = unreal.Vector(*PELVIS_IN_AIR) + (held["pelvis"].translation - unreal.Vector(*PELVIS_IN_AIR)) * smooth(part)
        shift_body(frame, pelvis - frame["pelvis"].translation)
        away = unreal.Vector(*APPROACH) * -((1.0 - part) ** 2)
        frame["root"] = unreal.Transform(hang.translation + hang.rotation.rotate_vector(away), hang.rotation.rotator(), hang.scale3d)
        out.append(frame)
    after = (lambda index: clip[min(holds + index, len(clip) - 1)]) if role == "GrabFall" else legs_down(clip[holds])
    return out + hold(after, [hang], idle), count, hang


def wall_run(idle):
    clip = read_frames("WallRun")
    out, hang = clip[:WALL_RUN_HOLDS + 1], clip[-1]["root"]
    roots = [frame["root"] for frame in clip[WALL_RUN_HOLDS + 1:]] + [hang]
    return out + hold(legs_down(dict(clip[WALL_RUN_HOLDS])), roots, idle), WALL_RUN_HOLDS, hang


def check(role, frames, holds, idle, hang):
    """How far a hand is off its hold, a leg in the wall, and a joint moves in one frame against the hips (cm)."""
    seen = lambda frame, bone: from_root(frame, bone).multiply(frame["root"]).multiply(hang.inverse()).translation
    hands = max((seen(frame, "middle_03_" + hand) - fingertip(idle, hand)).length() for frame in frames[holds:] for hand in "lr")
    deep = max((seen(frame, bone).y + size - 33.0, bone) for frame in frames[holds:] for bone, size in (("calf_l", 7), ("calf_r", 7), ("ball_l", 4), ("ball_r", 4)))
    joints = ("hand_l", "hand_r", "foot_l", "foot_r", "head")
    local = lambda frame, bone: from_root(frame, bone).translation - from_root(frame, "pelvis").translation
    steps = [max((local(b, bone) - local(a, bone)).length() for bone in joints) for a, b in zip(frames, frames[1:])]
    end = max((seen(frames[-1], bone) - from_root(idle, bone).translation).length() for bone in joints)
    log("%-20s %.3f s holds %.3f | hands off %.1f | leg in wall %.1f %s | step %.1f at %.2f | end off idle %.1f" % (
        role, (len(frames) - 1) / FPS, holds / FPS, hands, deep[0], deep[1], max(steps), steps.index(max(steps)) / FPS, end))


def bake(role, idle, made):
    frames, holds, hang = made
    pin_hands(frames, holds, idle, hang)
    write(OUT + role, "WallRun", frames)
    check(role, frames, holds, idle, hang)
    bake_mirror(role, holds, idle)


def bake_mirror(role, holds, idle):
    """The twin off the other foot; it still ends in the idle, which is not the same on both sides."""
    mirror = write_mirror(OUT + role).get_path_name().split(".")[0]
    frames = read_clip(mirror)
    hang = frames[-1]["root"]
    for index in range(holds + 1, len(frames)):
        root = frames[index]["root"]
        frames[index] = mix(frames[index], idle, smooth((index - holds) / (HOLD_FRAMES - 3)))
        frames[index]["root"] = root
    pin_hands(frames, holds, idle, hang)
    write(mirror, "WallRun", frames)
    check(role + "_Mirror", frames, holds, idle, hang)


def asset(name, asset_class):
    if EAL.does_asset_exist(DIR + name):
        return unreal.load_asset(DIR + name)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", asset_class)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, DIR[:-1], asset_class, factory)


def build_schema():
    """Our own comparison: the whole pose around the hips. A copy only for the player's skeleton, which scripts cannot set."""
    path = DIR + "PSS_LedgeGrab"
    schema = unreal.load_asset(path) if EAL.does_asset_exist(path) else EAL.duplicate_asset(SCHEMA_LIKE, path)

    def channel(kind, bone, weight, origin=None):
        made = unreal.new_object(kind, schema)
        for name, value in (("bone", bone), ("origin_bone", origin)):
            if value:
                reference = unreal.BoneReference()
                reference.import_text('(BoneName="%s")' % value)
                made.set_editor_property(name, reference)
        made.set_editor_property("weight", weight)
        made.set_editor_property("input_query_pose", unreal.InputQueryPose.USE_CHARACTER_POSE)
        return made

    channels = [channel(unreal.PoseSearchFeatureChannel_Position, bone, 1.0, "pelvis") for bone in COMPARED]
    channels += [channel(unreal.PoseSearchFeatureChannel_Velocity, bone, VELOCITY_WEIGHT) for bone in COMPARED if bone != "head"]
    schema.set_editor_property("channels", channels)
    save(schema)
    return schema


def build_databases(schema):
    databases = {name: asset("PSD_LedgeGrab_" + name, unreal.PoseSearchDatabase) for name in DATABASES}
    # A small set has no spread of its own to weigh the joints by.
    norm = asset("PSN_LedgeGrab", unreal.PoseSearchNormalizationSet)
    norm.set_editor_property("databases", list(databases.values()))
    save(norm)
    for name, database in databases.items():
        database.set_editor_property("schema", schema)
        database.set_editor_property("normalization_set", norm)
        # By default the last 0.3 s of a range are never picked: that is most of these.
        database.set_editor_property("exclude_from_database_parameters", unreal.FloatInterval(0.0, 0.0))
    for name, database in databases.items():
        rows = [(OUT + clip + side, a, b) for clip, a, b in DATABASES[name] for side in ("", "_Mirror")]
        unreal.ARAnimAssetLibrary.set_pose_search_animations(database, [unreal.load_asset(r[0]) for r in rows], [r[1] for r in rows], [r[2] for r in rows])
        save(database)
    # Saving one starts the others of the set over, so they are only looked at once all are saved.
    for name, database in databases.items():
        built = unreal.ARAnimAssetLibrary.build_pose_search_index(database)
        log("database %s: %d clips, built %s" % (name, 2 * len(DATABASES[name]), built))
        if not built:
            raise RuntimeError("no index for " + name)


def run():
    if not os.environ.get("GRAB_ONLY_DATABASES"):
        retarget_clips(CLIPS)
        idle = read_clip(OUT + "Idle")[0]
        grab = read_clip(OUT + "Grab")
        check("Grab", grab, len(grab) - 1 - HOLD_FRAMES, idle, grab[-1]["root"])
        bake_mirror("Grab", len(grab) - 1 - HOLD_FRAMES, idle)
        for role in AIR:
            bake(role, idle, air_clip(role, idle))
        bake("GrabWallRun", idle, wall_run(idle))
    build_databases(build_schema())
    log("DONE")


start("GRAB", run)
