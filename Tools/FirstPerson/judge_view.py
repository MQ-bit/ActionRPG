"""Judges the records of record_view.py against the criteria in Docs/features/first-person/README.md (no editor needed).

usage: judge_view.py <record.json>... [--report]   Exit code: 0 all pass, 1 something is over a limit, 2 no records.
--report only prints the numbers (for the third-person records, which the limits are not made for).
"""
import json, math, sys

FPS = 60.0
# The criterion each number belongs to, and the most it may be. Why these values: the README.
LIMITS = {
    "turned": 0.1,      # A1: view to the left or right of where the player points it (deg)
    "forced": 240.0,    # A2: turn of the view that the player did not ask for (deg/s)
    "bob": 2.0,         # B1: up and down in a steady gait, lowest to highest (cm)
    "sway": 2.0,        # B1: the same sideways (cm)
    "bob_speed": 6.0,  # B2: how fast the steady view swings (cm/s, rms)
    "jolt_along": 60.0, # B3: change of the camera's speed along the ground in one frame (cm/s), unless the body's own is more
    "jolt_up": 60.0,    # B3: the same up and down, unless half of the body's own is more
    "in_wall": 0,       # C1: frames with something inside the near plane
    "in_body": 0,       # C2: frames with the own arms or shoulders inside the near plane
    "wall_ahead": 20.0, # C3: nearest a wall may be in front of the eyes in a move (cm), at least
    "tilt_swing": 1.5,  # E1: tilt from side to side in a steady gait (deg)
    "tilt": 12.0,       # E2: farthest tilt (deg)
    "tilt_speed": 60.0, # E2: how fast it tilts (deg/s)
    "nod_swing": 0.6,   # E5: nod with the steps in a steady gait (deg)
    "nod": 12.0,        # E5: farthest nod away from where the player points the view (deg)
    "nod_speed": 90.0,  # E5: how fast it nods (deg/s)
    "hands_run": 50.0,  # E3: frames of a run with a hand in view (%), at least
    "fingers": 110.0,   # E4: farthest bend of a finger at its root in a steady gait (deg)
    "hands_still": 15.0, # E6: swings of a run in which the hand stands still in the picture (%)
    "hands_pop": 40.0,  # E7: both hands jumping up together in the frame of a landing (px of a picture 1280 wide)
    "thumb": 42.0,      # E8: farthest the thumb stands off the first finger on the run (deg)
}
AT_LEAST = ("wall_ahead", "hands_run")
RUN_SPEED = 300.0
BONES = ["head", "neck_01", "spine_05", "clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "hand_l", "hand_r"]
SEGMENTS = [("clavicle_l", "upperarm_l", 5.0), ("clavicle_r", "upperarm_r", 5.0), ("upperarm_l", "lowerarm_l", 5.5), ("upperarm_r", "lowerarm_r", 5.5),
            ("lowerarm_l", "hand_l", 4.5), ("lowerarm_r", "hand_r", 4.5)]
TORSO = ("spine_05", "neck_01", 15.0)
NEAR = 3.0


def minus(a, b):
    return [x - y for x, y in zip(a, b)]


def size(a):
    return math.sqrt(sum(x * x for x in a))


def degrees(a, b):
    return abs((a - b + 180.0) % 360.0 - 180.0)


def from_segment(point, a, b):
    way, to = minus(b, a), minus(point, a)
    length = sum(x * x for x in way)
    share = min(max(sum(x * y for x, y in zip(way, to)) / length, 0.0), 1.0) if length else 0.0
    return size(minus(to, [x * share for x in way]))


def swing(values):
    """Lowest to highest, without the slow part (a straight line through the values)."""
    n = len(values)
    middle, mean = (n - 1) / 2.0, sum(values) / n
    slope = sum((i - middle) * (v - mean) for i, v in enumerate(values)) / sum((i - middle) ** 2 for i in range(n))
    flat = [v - mean - slope * (i - middle) for i, v in enumerate(values)]
    speed = [(b - a) * FPS for a, b in zip(flat, flat[1:])]
    return max(flat) - min(flat), math.sqrt(sum(v * v for v in speed) / len(speed))


def jolt(places, axes):
    """The largest change of speed from one frame to the next, and when (s)."""
    speeds = [[(b[i] - a[i]) * FPS for i in axes] for a, b in zip(places, places[1:])]
    return max(((size(minus(b, a)), (i + 1) / FPS) for i, (a, b) in enumerate(zip(speeds, speeds[1:]))), default=(0.0, 0.0))


def in_picture(frame, bone):
    """Where a bone is in a picture 1280 wide and 720 high, or None behind the eyes."""
    (pitch, yaw, roll), way = map(math.radians, frame["view"]), minus(frame["bones"][BONES.index(bone)], frame["cam"])
    ahead, side = way[0] * math.cos(yaw) + way[1] * math.sin(yaw), way[1] * math.cos(yaw) - way[0] * math.sin(yaw)
    depth, rise = ahead * math.cos(pitch) + way[2] * math.sin(pitch), way[2] * math.cos(pitch) - ahead * math.sin(pitch)
    scale = 640.0 / math.tan(math.radians(frame["fov"] / 2.0)) / depth if depth > 1.0 else 0.0
    return (640.0 + scale * (side * math.cos(roll) - rise * math.sin(roll)), 360.0 - scale * (rise * math.cos(roll) + side * math.sin(roll))) if scale else None


def still_swings(frames):
    """The share of the swings into the picture in which a wrist stays within 10 px for 5 frames (%)."""
    swings = []
    for bone in ("hand_l", "hand_r"):
        swings.append([])
        for at in (in_picture(frame, bone) for frame in frames):
            if at and 0.0 <= at[0] <= 1280.0 and 0.0 <= at[1] <= 720.0:
                swings[-1].append(at)
            elif swings[-1]:
                swings.append([])
    swings = [swing for swing in swings if swing]
    still = lambda ats: any(max(math.dist(a, b) for a in ats[i:i + 5] for b in ats[i:i + 5]) < 10.0 for i in range(len(ats) - 4))
    return 100.0 * sum(map(still, swings)) / len(swings) if swings else 0.0


def landing_pop(frames):
    """The most both wrists jump up together, into the picture, in the frame of a landing or the next (px)."""
    fall = [0.0] + [a["feet"][2] - b["feet"][2] for a, b in zip(frames, frames[1:])]
    # Two frames of falling: a step of a stair is one.
    landed = [i for i in range(3, len(frames)) if min(fall[i - 2], fall[i - 1]) > 4.0 and fall[i] < fall[i - 1] / 2.0]
    most = 0.0
    for i in {k for first in landed for k in (first, first + 1) if k < len(frames)}:
        ats = [(in_picture(frames[i - 1], bone), in_picture(frames[i], bone)) for bone in ("hand_l", "hand_r")]
        if not frames[i]["clip"] and all(a and b and b[1] <= 720.0 for a, b in ats):
            most = max(most, min(a[1] - b[1] for a, b in ats))
    return most


def measure(case):
    frames = case["frames"]
    cameras = [f["cam"] for f in frames]
    nods = [(f["view"][0] - f["control"][0] + 180.0) % 360.0 - 180.0 for f in frames]
    result = {
        "turned": max(degrees(f["view"][1], f["control"][1]) for f in frames),
        "nod": max(map(abs, nods)),
        "nod_speed": max(abs(b - a) * FPS for a, b in zip(nods, nods[1:])),
        "tilt": max(abs(f["view"][2]) for f in frames),
        "tilt_speed": max(degrees(a["view"][2], b["view"][2]) * FPS for a, b in zip(frames, frames[1:])),
        "forced": 0.0 if case["looks"] else max(degrees(a["control"][i], b["control"][i]) * FPS for a, b in zip(frames, frames[1:]) for i in (0, 1)),
        "in_wall": sum(f["in_wall"] for f in frames),
"along": jolt(cameras, (0, 1)), "up": jolt(cameras, (2,)),
        "off_head": max(size(minus(f["cam"], f["bones"][0])) for f in frames),
        "hands_pop": landing_pop(frames),
        "hands": 100.0 * sum(any(f["hands"]) for f in frames) / len(frames),
    }
    feet = [f["feet"] for f in frames]
    for name, axes, share in (("along", (0, 1), 1.0), ("up", (2,), 0.5)):
        own = jolt(feet, axes)[0] * share
        # A flick of the mouse swings the eyes around the neck, and a switch flies them there: both are the player's own doing.
        result["jolt_" + name] = 0.0 if case["looks"] or case["kind"] == "switch" or result[name][0] <= own else result[name][0]
    bone = BONES.index
    views = {min(f["fov"] for f in frames), max(f["fov"] for f in frames)}
    # A switch flies the camera through the back, so on the way the body may not be shown.
    result["in_body"] = sum(f["shown"] and any(from_segment(f["cam"], f["bones"][bone(a)], f["bones"][bone(b)]) < radius + NEAR
                                               for a, b, radius in SEGMENTS + ([] if f["fov"] in views else [TORSO])) for f in frames)
    if case["kind"] == "steady":
        late = frames[-int(2.5 * FPS):]
        for name, of in (("", lambda f: f["cam"]), ("head_", lambda f: f["bones"][0])):
            result[name + "bob"], up = swing([of(f)[2] - f["feet"][2] for f in late])
            way = minus(late[-1]["feet"], late[0]["feet"])
            way = [x / (size(way) or 1.0) for x in way]
            side = [-way[1], way[0]] if size(way) else [0.0, 1.0]
            result[name + "sway"], across = swing([sum(x * y for x, y in zip(minus(of(f), f["feet"]), side)) for f in late])
            result[name + "bob_speed"] = math.hypot(up, across)
        result["fingers"] = max(f["fingers"] for f in late)
        result["tilt_swing"], _ = swing([f["view"][2] for f in late])
        result["nod_swing"], _ = swing(nods[-len(late):])
        if late[-1]["speed"] > RUN_SPEED:
            result["hands_still"] = still_swings(late)
            result["thumb"] = max((thumb for f in late for thumb, wrist in zip(f.get("thumbs", []), f["hands"]) if wrist), default=0.0)
            result["hands_run"] = 100.0 * sum(any(f["hands"]) for f in late) / len(late)
    if case["kind"] == "move":
        result["wall_ahead"] = min((f["ahead"] for f in frames if f["clip"]), default=999.0)
    return result


def main(paths, report):
    cases = [case for path in paths for case in json.load(open(path))]
    if not cases:
        print("could-not-run: no records")
        return 2
    bad = 0
    for case in cases:
        numbers = measure(case)
        over = [name for name, limit in LIMITS.items() if name in numbers and (numbers[name] < limit if name in AT_LEAST else numbers[name] > limit)]
        bad += bool(over)
        shown = ["jolt along %.0f@%.2f up %.0f@%.2f" % (*numbers["along"], *numbers["up"]), "off head %.0f" % numbers["off_head"], "hands %.0f%%" % numbers["hands"], "tilt %.1f at %.0f/s" % (numbers["tilt"], numbers["tilt_speed"]), "nod %.1f at %.0f/s" % (numbers["nod"], numbers["nod_speed"])]
        if "bob" in numbers:
            shown.append("bob %.1f sway %.1f at %.1f cm/s (head %.1f %.1f %.1f)" % tuple(numbers[k] for k in ("bob", "sway", "bob_speed", "head_bob", "head_sway", "head_bob_speed")))
        if "tilt_swing" in numbers:
            shown.append("tilt swing %.2f nod swing %.2f" % (numbers["tilt_swing"], numbers["nod_swing"]))
        if "fingers" in numbers:
            shown.append("fingers %.0f" % numbers["fingers"])
        if "hands_run" in numbers:
            shown.append("hands on the run %.0f%% still %.0f%% thumb %.0f" % (numbers["hands_run"], numbers["hands_still"], numbers["thumb"]))
        if "wall_ahead" in numbers:
            shown.append("wall %.0f ahead" % numbers["wall_ahead"])
        shown += ["%s %.4g" % (k, numbers[k]) for k in ("hands_pop", "turned", "forced", "in_wall", "in_body") if numbers[k]]
        print("%-4s %-20s %s%s" % ("-" if report else "FAIL" if over else "ok", case["name"], " | ".join(shown), "" if report or not over else "   <- " + ", ".join(over)))
    print("SUMMARY %d of %d within the limits" % (len(cases) - bad, len(cases)))
    return 0 if report or not bad else 1


if __name__ == "__main__":
    arguments = [a for a in sys.argv[1:] if a != "--report"]
    sys.exit(main(arguments, "--report" in sys.argv))
