"""One GASP traversal move onto a 275 to 320 cm wall at a run (ADR-88, ADR-92): the pack's run and two steps on the wall, then its braced climb. Makes the clip,
its mirrored twin, montages and pose search database in /Game/Parkour/HighClimb (git-ignored); headless editor `py`, editor closed. Logs "[HC]", ends with "ALL DONE".
LEDGE_HANG_SRC: the pack's RootMotion folder. Run import_ledge_hang.py and import_vault130.py first and traversal_table.py after it. Safe to run again."""
import os
import sys

import unreal as u

# Read here: the editor drops __file__ before the tick callback runs.
TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TOOLS)
from import_ledge_hang import fingertip, from_root, reach, sample, shift_body, turned
from pack_clips import EAL, FPS, mix, read_frames, retarget_clips, save, smooth, start, write, write_mirror

OUT = "/Game/Parkour/HighClimb/"
GASP = "/Game/GASP_Manny/GASP/Characters/UEFN_Mannequin/Animations/"
LIKE = GASP + "Traversal/Climb/AM_M_Neutral_Traversal_Climb_Start_2_5_run_F_Lfoot"
DATABASE = GASP + "MotionMatchingData/Databases/PSD_Traversal"
CLIPS = {"Fence345": "Traversal_Fence_345cm_ClimbOver_Normal", "RunLoop": "Traversal_Movement_Run_Forward"}
# Frames: run-up put in front; where the fence clip (its own frames) goes over into the climb, and over how many frames.
RUN_UP, LEAVE, ENTER, BLEND = 10, 32, 5, 7
# ARLedgeHang: a hanging body's root under the edge.
WALL = 33.0
AL, LIB, FLOAT = u.AnimationLibrary, u.ARAnimAssetLibrary, u.RawCurveTrackTypes.RCT_FLOAT
at = lambda t: (RUN_UP + t * FPS) / FPS
# The player jogs at 500 cm/s and GASP's own run-ups go at 515; the pack's go at 427.
FASTER = 1.2
# So much of the edge (cm) the knee may cut.
KNEE_OVER = 3
# The body may leave the clip so long (s) before its end.
LEAVE_BEFORE_END = 0.3
# What the distance to the wall counts when the start is picked.
NEAR_WEIGHT = 150.0
E = {}


def log(m): u.log("[HC] " + str(m))
def need(ok, what):
    if not ok: raise RuntimeError("failed: " + what)
    return ok
def world(frame, bone): return from_root(frame, bone).multiply(frame["root"]).translation
def tips(frame): return frame["root"].transform_location(fingertip(frame, "b"))
def move(frames, by):
    for f in frames: f["root"] = u.Transform(f["root"].translation + by, f["root"].rotation.rotator(), f["root"].scale3d)


def faster(frames):
    """The run-up at the player's speed, back at the clip's own speed by the take-off. Also fills in when the clip's moments come now."""
    old, times = 0.0, [0.0]
    while old < (len(frames) - 1) / FPS - 1e-4:
        old = min(old + (FASTER + (1.0 - FASTER) * smooth((old - at(0.25)) / 0.15)) / FPS, (len(frames) - 1) / FPS); times.append(old)
    now = lambda moment: next(i for i, t in enumerate(times) if t >= moment) / FPS
    E.update(start_until=now(at(0.37)), step=now(at(0.47)), hands=now(at(0.93)))
    log("moments: start until %.2f, foot on the wall %.2f, hands %.2f, length %.2f" % (E["start_until"], E["step"], E["hands"], (len(times) - 1) / FPS))
    done = [sample(frames, t) for t in times]
    # A window that ignores height also flattens the clip's own rise, so it has to end before the feet leave the floor.
    E["step"] = max(i for i, f in enumerate(done) if f["root"].translation.z < 0.5) / FPS
    log("feet leave the floor at %.2f" % E["step"])
    return done


def bend_leg(frame, side, ankle):
    """Bends the leg so that the ankle is at ankle (from the root); the foot keeps its angle."""
    pelvis, thigh, calf, foot = (from_root(frame, b) for b in ("pelvis", "thigh_" + side, "calf_" + side, "foot_" + side))
    a, b = (calf.translation - thigh.translation).length(), (foot.translation - calf.translation).length()
    way = ankle - thigh.translation; length = min(way.length(), (a + b) * 0.995); way = way.normal()
    out = calf.translation - thigh.translation; bend = out - way * out.dot(way); along = (a * a + length * length - b * b) / (2 * length)
    knee = thigh.translation + way * along + bend.normal() * max(0.0, a * a - along * along) ** 0.5
    new_thigh = turned(thigh, out, knee - thigh.translation)
    carried = calf.multiply(thigh.inverse()).multiply(new_thigh)
    new_calf = turned(carried, foot.multiply(thigh.inverse()).multiply(new_thigh).translation - carried.translation, thigh.translation + way * length - carried.translation)
    new_foot = u.Transform(thigh.translation + way * length, foot.rotation.rotator(), foot.scale3d)
    for bone, new, parent in (("thigh_", new_thigh, pelvis), ("calf_", new_calf, new_thigh), ("foot_", new_foot, new_calf)): frame[bone + side] = new.multiply(parent.inverse())


def knee_over(out, edge):
    """The right knee came up through the edge, where the game's push out of the wall throws the hips up in one frame: they wait behind it until the knee is over."""
    size, first = 10.0, RUN_UP + 30
    def deep(f):
        worst = (0.0, 0.0, 0.0, "", 0)
        for side in "lr":
            hip, knee = world(f, "thigh_" + side), world(f, "calf_" + side)
            for k in range(11):
                p = hip + (knee - hip) * (k / 10)
                back, up = p.y + size - edge.y, edge.z + size - p.z
                if back > 0 and up > 0: worst = max(worst, (min(back, up), back, up, side, k))
        return worst
    found = [deep(f) if i >= first else (0.0,) * 5 for i, f in enumerate(out)]
    log("knee in the edge, back/up: " + " ".join("%.2f:%.0f/%.0f%s%d" % ((i / FPS,) + n[1:]) for i, n in enumerate(found) if n[0] > 0))
    need = [n[1] if n[2] > KNEE_OVER else 0.0 for n in found]
    wide = [max(need[max(0, i - 3):i + 4]) for i in range(len(need))]
    log("knee in the edge: " + " ".join("%.2f:%.0f" % (i / FPS, n) for i, n in enumerate(need) if n > 0))
    for i, f in enumerate(out):
        near = [wide[min(max(k, 0), len(wide) - 1)] for k in range(i - 4, i + 5)]; away = sum(near) / len(near)
        if away < 0.05: continue
        hands = {h: fingertip(f, h) for h in "lr"}; ankle = from_root(f, "foot_l").translation
        shift_body(f, f["root"].rotation.unrotate_vector(u.Vector(0, -away, 0)))
        for h in "lr": reach(f, h, hands[h])
        bend_leg(f, "l", ankle)


def build_clip():
    fence, climb, loop = read_frames("Fence345"), read_frames("BracedClimb"), read_frames("RunLoop")
    log("climb root %s -> %s | fence root %s, at the hands %s" % (climb[0]["root"].translation, climb[-1]["root"].translation, fence[0]["root"].translation, fence[31]["root"].translation))
    move(climb, tips(fence[31]) - tips(climb[2]))
    edge = climb[0]["root"].translation + u.Vector(0, WALL, 0)
    top = climb[-1]["root"].translation.z
    edge.z = top; log("edge y %.1f z %.1f" % (edge.y, edge.z))
    names = ("pelvis", "head", "hand_l", "hand_r", "foot_l", "foot_r", "calf_l", "calf_r")
    for f in range(LEAVE - 2, LEAVE + 3):
        log("seam %d: " % f + " ".join("%d:%.0f" % (g, sum((world(fence[f], b) - world(climb[g], b)).length() for b in names) / len(names)) for g in range(2, 9)))
    # The loop's last stride, moved so that its next frame would be the clip's first.
    last = min(range(RUN_UP + 1, len(loop)), key=lambda i: sum((from_root(loop[i], b).translation - from_root(fence[0], b).translation).length() for b in names))
    log("loop frame %d meets the clip's start, %.1f cm off" % (last, sum((from_root(loop[last], b).translation - from_root(fence[0], b).translation).length() for b in names) / len(names)))
    move(loop, fence[0]["root"].translation - loop[last]["root"].translation)
    out = [dict(f) for f in loop[last - RUN_UP:last]] + fence[:LEAVE]
    for i, frame in enumerate(climb[ENTER:]):
        w = smooth(i / BLEND)
        out.append(mix(fence[LEAVE + i], frame, w) if w < 1 else frame)
    hold = {h: fence[31]["root"].transform_location(fingertip(fence[31], h)) for h in "lr"}
    # The hands stay on the edge until the climb takes them off.
    for h, first, free in (("r", 28, LEAVE + 6 - ENTER), ("l", 30, LEAVE + 10 - ENTER)):
        for i in range(RUN_UP + first, RUN_UP + free + 4):
            w = smooth((i - RUN_UP - first + 1) / 3) * smooth((RUN_UP + free + 4 - i) / 4)
            now = fingertip(out[i], h); want = out[i]["root"].inverse().transform_location(hold[h])
            if h == "l" or w > 0: reach(out[i], h, now + (want - now) * w)
    knee_over(out, edge)
    for f in out: f["root"] = u.Transform(u.Vector(0, f["root"].translation.y, f["root"].translation.z), f["root"].rotation.rotator(), f["root"].scale3d)
    out = faster(out)
    # A copy of the 130 cm vault only for its skeleton: that one has the attach bone.
    base = fresh("/Game/Parkour/Vault130/A_Vault130_Run", "A_HighClimb_Run")
    for track in [str(t) for t in AL.get_animation_track_names(base)]:
        if track not in out[0] and track != "attach": log("track dropped: " + track); base.controller.remove_bone_track(track)
    clip = write(OUT + "A_HighClimb_Run", "", out)
    report(out, edge)
    E["edge"] = (0.0, edge.y, edge.z)
    finish_clip(clip)
    return clip


def report(out, edge):
    v = [(world(b, "pelvis") - world(a, "pelvis")) * FPS for a, b in zip(out, out[1:])]
    for i in range(0, len(out), 3):
        p = world(out[i], "pelvis"); q = v[min(i, len(v) - 1)]
        log("%.2f root y%5.0f z%4.0f pelvis y%5.0f z%4.0f v(%4.0f,%4.0f) hands %s feet %s" % (i / FPS, out[i]["root"].translation.y - edge.y, out[i]["root"].translation.z, p.y - edge.y, p.z, q.y, q.z,
            " ".join("%.0f,%.0f" % (world(out[i], b).y - edge.y, world(out[i], b).z - edge.z) for b in ("hand_l", "hand_r")), " ".join("%.0f,%.0f" % (world(out[i], b).y - edge.y, world(out[i], b).z) for b in ("ball_l", "ball_r"))))
    local = lambda f, b: from_root(f, b).translation - from_root(f, "pelvis").translation
    s = [(max((local(b, k) - local(a, k)).length() for k in ("hand_l", "hand_r", "foot_l", "foot_r", "head")), i / FPS) for i, (a, b) in enumerate(zip(out, out[1:]))]
    log("largest joint step against the hips: " + ", ".join("%.0f cm at %.2f" % x for x in sorted(s, reverse=True)[:4]))


def finish_clip(clip):
    """The ledge point under the root (ADR-32), and no foot placement on top of the clip."""
    file = os.path.join(TOOLS, "bake_traversal_attach.py")
    space = {"__file__": file, "__name__": "bake_traversal_attach"}
    exec(compile(open(file, encoding="utf-8").read().rsplit("\nimport unreal\n_handle", 1)[0], file, "exec"), space)
    space["estimate_attach"] = lambda frames, fps: {"location": E["edge"], "source": "the climb's root", "contact": [0, 0]}
    space["bake"](clip.get_path_name(), False, True)
    have = [str(c) for c in AL.get_animation_curve_names(clip, FLOAT)]
    for name in ("DisablePelvisAdjustment", "DisableLeftFootIK", "DisableRightFootIK"):
        if name in have: AL.remove_curve(clip, name)
        AL.add_curve(clip, name, FLOAT, False)
        AL.add_float_curve_keys(clip, name, [0.0], [1.0])
    save(clip)


def fresh(source, name):
    return u.load_asset(OUT + name) if EAL.does_asset_exist(OUT + name) else need(EAL.duplicate_asset(source, OUT + name), "copy " + source)


def warp_state(montage, ignore_z):
    state = u.new_object(u.AnimNotifyState_MotionWarping, montage)
    warp = u.new_object(u.RootMotionModifier_SkewWarp, state)
    for k, v in (("warp_target_name", "FrontLedge"), ("warp_point_anim_provider", u.WarpPointAnimProvider.BONE), ("warp_point_anim_bone_name", "attach"),
                 ("warp_translation", True), ("ignore_z_axis", ignore_z), ("warp_rotation", True)): warp.set_editor_property(k, v)
    state.set_editor_property("root_motion_modifier", warp)
    return state


def build_montage(clip, name):
    montage = fresh(LIKE, name); length = clip.get_play_length()
    need(LIB.set_montage_segments(montage, [clip], [0.0], [length]), "segment")
    keep = {}
    for event in AL.get_animation_notify_events(montage):
        state = event.get_editor_property("notify_state_class"); keep.setdefault(state.get_class().get_name(), state)
    tracks = [str(t) for t in AL.get_animation_notify_track_names(montage)]
    for t in tracks: AL.remove_animation_notify_events_by_track(montage, t)
    leave = length - LEAVE_BEFORE_END
    for state, a, b in ((keep["AnimNotifyState_PoseSearchBranchIn"], 0.0, E["start_until"]), (warp_state(montage, True), 0.0, E["step"]), (warp_state(montage, False), E["step"], E["hands"]),
                        (keep["AnimNotifyState_MontageBlendOut"], leave, length)):
        AL.add_animation_notify_state_event_object(montage, a, b - a, state, tracks[0])
    return montage


def nearest_first(source):
    """The start is picked by the distance to the wall before the feet: with one pair of clips a wrong distance stops or drags the body."""
    schema = fresh(source.get_editor_property("schema").get_path_name(), "PSS_HighClimb")
    group = next(c for c in schema.get_editor_property("channels") if c.get_class().get_name().endswith("_Group"))
    for channel in group.get_editor_property("sub_channels"):
        if channel.get_class().get_name().startswith("PSC_Traversal"):
            channel.set_editor_property("weight", NEAR_WEIGHT); log("%s weight %s" % (channel.get_class().get_name(), channel.get_editor_property("weight")))
    save(schema)
    return schema


def build_database(montages):
    source, database = u.load_asset(DATABASE), fresh(DATABASE, "PSD_HighClimb")
    database.set_editor_property("schema", nearest_first(source))
    if not EAL.does_asset_exist(OUT + "PSN_HighClimb"):
        factory = u.DataAssetFactory(); factory.set_editor_property("data_asset_class", u.PoseSearchNormalizationSet)
        u.AssetToolsHelpers.get_asset_tools().create_asset("PSN_HighClimb", OUT[:-1], u.PoseSearchNormalizationSet, factory)
    norm = u.load_asset(OUT + "PSN_HighClimb"); norm.set_editor_property("databases", [source, database]); save(norm)
    database.set_editor_property("normalization_set", norm)
    for m in montages:
        for event in AL.get_animation_notify_events(m):
            state = event.get_editor_property("notify_state_class")
            if state.get_class().get_name() == "AnimNotifyState_PoseSearchBranchIn": state.set_editor_property("database", database)
        save(m)
    need(LIB.set_pose_search_animations(database, montages, [0.0] * len(montages), [E["start_until"]] * len(montages)), "rows")
    save(database)
    log("index built %s" % LIB.build_pose_search_index(database))


def run():
    retarget_clips(CLIPS)
    clip = build_clip()
    mirror = write_mirror(OUT + "A_HighClimb_Run"); finish_clip(mirror)
    build_database([build_montage(clip, "AM_HighClimb_Run"), build_montage(mirror, "AM_HighClimb_Run_Mirror")])
    log("ALL DONE")


start("HC", run)
