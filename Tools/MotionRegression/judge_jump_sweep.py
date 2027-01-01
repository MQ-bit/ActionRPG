"""Goes over the records of jump_sweep.py: did each jump end where it has to (jump_situations.py), and does the way there look wrong?

judge_jump_sweep.py <record.json...>                       exit 0: nothing new, 1: something new, 2: records are missing
judge_jump_sweep.py "--only=<name>;<name>" <record.json>   for a run of just those
judge_jump_sweep.py --write <record.json...>               writes the accepted list (jump_sweep_known.txt) from these records

The list excuses neither a jump that breaks the rules (NEVER) nor anything in the demo moves.
It finds numbers no run, jump or landing on flat floor shows. It does not say that the rest looks natural: film what a change touches.
"""
import collections, json, math, os, sys, traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jump_situations import HIGHEST_PLAIN_GRAB, expected_end, is_demo, situations

KNOWN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "jump_sweep_known.txt")
BONES = ["pelvis", "spine_03", "head", "lowerarm_l", "lowerarm_r", "hand_l", "hand_r", "calf_l", "calf_r", "foot_l", "foot_r", "ball_l", "ball_r"]
FPS, LANE_HALF = 60, 300
TIME, MODE, MONTAGE, CLIP, FEET = range(5)
AT = {bone: 6 + index for index, bone in enumerate(BONES)}
HANDS, SOLES = ("hand_l", "hand_r"), ("foot_l", "foot_r", "ball_l", "ball_r")
# The most of a joint's centre that may be in the wall (cm).
IN_WALL = {"pelvis": ("body", 0), "spine_03": ("body", 0), "head": ("head", 0), "lowerarm_l": ("arm", 4), "lowerarm_r": ("arm", 4), "hand_l": ("hand", 5),
           "hand_r": ("hand", 5), "calf_l": ("knee", 4), "calf_r": ("knee", 4), "foot_l": ("foot", 4), "foot_r": ("foot", 4)}
NEVER = ("no press", "the press is lost", "grabs what is out of reach", "climbs what is out of reach", "does not come down", "does not reach for it", "climbs without a wall step")
# A wall too high to hold is still tried (ADR-90): how high the wrists get at least (cm), up two steps on the wall or from a jump on the spot.
REACHES_AT_A_RUN, REACHES = 335, 280


def depth_in(box, point, half_width):
    """How deep the point is in the box, below 0: how far outside."""
    y0, y1, z0, z1 = box
    sides = min(point[1] - y0, y1 - point[1]), min(point[2] - z0, z1 - point[2]), half_width - abs(point[0])
    return min(sides) if min(sides) > 0 else -math.hypot(*(min(side, 0) for side in sides))


def longest(flags):
    """Length and last index of the longest run of true flags."""
    best, end, run = 0, -1, 0
    for index, flag in enumerate(flags):
        run = run + 1 if flag else 0
        if run > best:
            best, end = run, index
    return best, end


def steps_on_wall(frames, wall_y, height):
    """One foot stays against the wall as the body rises, before it can hang by its hands."""
    for bone in ("ball_l", "ball_r"):
        planted = 0
        for previous, frame in zip(frames, frames[1:]):
            ball = frame[AT[bone]]
            # The ball joint is about 6 cm off the face. A passing toe slides rapidly, a planted one stays for at least 0.05 s.
            rising = previous[FEET][2] < frame[FEET][2] < height - 200
            on_wall = 0 <= wall_y - ball[1] <= 12 and ball[2] > 20
            if rising and on_wall and math.dist(ball, previous[AT[bone]]) <= 2:
                planted += 1
                if planted >= 3:
                    return True
            else:
                planted = 0
    return False


def misses_wrong(record, frames, peak):
    """What is wrong with a jump at a wall that is too high: it reaches up, holds nothing and comes down."""
    wrists = max(frame[AT[bone]][2] for frame in frames for bone in HANDS)
    if peak > record["h"] - 20:
        return "climbs what is out of reach"
    if wrists > record["h"] - 20:
        return "grabs what is out of reach"
    if frames[-1][FEET][2] > 20:
        return "does not come down"
    # Over a gap a jump may fall short of the wall.
    if record["kind"] == "wall" and wrists < (REACHES_AT_A_RUN if record["gait"] in ("jog", "sprint") else REACHES):
        return "does not reach for it"
    return None


def wrong_end(record):
    """What is wrong with where the jump ended, None: nothing."""
    frames, end = record["frames"][record["pressed"]:], expected_end(record)
    peak, moves = max(frame[FEET][2] for frame in frames), any(frame[MONTAGE] for frame in frames)
    if peak < 60 and not moves:  # a jump on the spot rises 90
        return "the press is lost"
    if end == "below":
        return misses_wrong(record, frames, peak)
    _, y, z = frames[-1][FEET]
    past = {"on top": record["gap"], "beyond": record["depth"], "goes on": frames[0][FEET][1] + 50}[end]
    height = 0 if end == "beyond" else record["h"]
    stands = frames[-1][MODE] == "WALKING" and not frames[-1][MONTAGE]
    if not (stands and y > past and abs(z - height) < 10):
        return "does not get there"
    if end == "on top" and height > HIGHEST_PLAIN_GRAB and not steps_on_wall(frames, record["gap"], height):
        return "climbs without a wall step"
    return None


def judge(record):
    """{what looks wrong: (how much, frames after the press, the clip)}"""
    frames, pressed, found = record["frames"], record["pressed"], {}
    if pressed is None:
        return {"no press": (1, 0, "")}
    count, half_width = len(frames), LANE_HALF * (8 / 3 if record["ang"] else 1)

    def put(what, amount, index):
        if what not in found or amount > found[what][0]:
            found[what] = (round(amount, 1), index - pressed, frames[index][MONTAGE] or frames[index][CLIP])

    def deepest(frame, bones):
        return max(depth_in(box, frame[AT[bone]], half_width) for box in record["boxes"] for bone in bones)

    def speed(index, column):
        return [(frames[index][column][axis] - frames[index - 1][column][axis]) * FPS for axis in range(3)] if index else [0, 0, 0]

    def floor_gap(frame):
        _, y, z = frame[FEET]
        return min([z - box[3] for box in record["boxes"] if box[0] - 25 <= y <= box[1] + 25 and z - box[3] > -40] or [999])

    gaps, hands = [floor_gap(frame) for frame in frames], [deepest(frame, HANDS) for frame in frames]
    touches_nothing = [gaps[i] > 15 and hands[i] < -20 and deepest(frame, SOLES) < -20 for i, frame in enumerate(frames)]
    body = [speed(i, AT["pelvis"]) for i in range(count)]
    across, capsule = [math.hypot(*v[:2]) for v in body], [math.hypot(*speed(i, FEET)[:2]) for i in range(count)]

    # The feet pass each other twice, well apart each time.
    ahead = math.sin(math.radians(record["ang"])), math.cos(math.radians(record["ang"]))
    side = passes = 0
    for i, frame in enumerate(frames):
        if not touches_nothing[i]:
            side = passes = 0
            continue
        apart = sum((frame[AT["foot_l"]][axis] - frame[AT["foot_r"]][axis]) * ahead[axis] for axis in range(2))
        now = 1 if apart > 20 else -1 if apart < -20 else 0
        if now and side and now != side:
            passes += 1
            if passes >= 2:
                put("legs run in the air", passes, i)
        side = now or side

    length, end = longest(i > 0 and gaps[i] > 15 and hands[i] < -20 and abs(speed(i, FEET)[2]) < 36 for i in range(count))
    if length >= 9:
        put("floats in the air", length, end)

    # Two frames in a row faster than anyone runs (a sprint is 720), or far faster than it came.
    limit = 900 if max(across[max(0, pressed - 12):pressed + 1]) > 300 else 600
    for i in range(pressed + 1, count):
        if frames[i][MONTAGE] or frames[i][MODE] == "FALLING":
            if min(across[i], across[i - 1]) > limit:
                put("body is dragged", min(across[i], across[i - 1]), i)

    keeps_up = [across[i] > 0.7 * capsule[i] for i in range(count)]
    for i in range(pressed + 2, count - 1):
        if capsule[i] > 250 and across[i] < 0.35 * capsule[i] and any(keeps_up[k] and keeps_up[k + gone] for k, gone in ((i - 1, 2), (i - 2, 3), (i - 1, 3)) if k + gone < count):
            put("body stops for a frame", capsule[i] - across[i], i)

    # The hips against the capsule: how far one frame leaves the way of the two before. Runs, jumps and landings on flat floor stay under 6.7 cm.
    ahead_of_capsule = [frame[AT["pelvis"]][1] - frame[FEET][1] for frame in frames]
    for i in range(max(1, pressed - 5), count - 1):
        kink = abs(ahead_of_capsule[i + 1] - 2 * ahead_of_capsule[i] + ahead_of_capsule[i - 1])
        if kink > 7:
            put("hips jump", kink, i)

    for i in range(max(1, pressed - 5), count):
        for bone in HANDS + SOLES[:2]:
            moved = math.dist(*([a - b for a, b in zip(frames[k][AT[bone]], frames[k][AT["pelvis"]])] for k in (i, i - 1)))
            if moved > 30:
                put(bone[:4] + " jumps", moved, i)

    for bone, (part, allowed) in IN_WALL.items():
        depths = [deepest(frame, (bone,)) for frame in frames]
        length, end = longest(depth > allowed for depth in depths)
        if length >= 3:
            worst = max(range(end - length + 1, end + 1), key=depths.__getitem__)
            put(part + " in the wall", depths[worst], worst)

    for i in range(pressed + 6, count):
        if all(touches_nothing[i - 4:i + 1]) and body[i][2] - body[i - 4][2] > 150:
            put("pulled up by nothing", body[i][2] - body[i - 4][2], i)

    wrong = wrong_end(record)
    if wrong:
        put(wrong, 1, count - 1)

    length, end = longest(i > pressed and record["gait"] != "stand" and frames[i][MODE] == "WALKING" and not frames[i][MONTAGE] and across[i] < 60 for i in range(count))
    if length >= 15 and expected_end(record) != "below":
        put("stops with the key held", length, end)
    return found


def main(arguments):
    write = "--write" in arguments
    only = [name for argument in arguments if argument.startswith("--only=") for name in argument[7:].split(";") if name]
    records = []
    for path in arguments:
        if not path.startswith("--"):
            with open(path, encoding="utf-8") as file:
                records += json.load(file)
    wanted, got = collections.Counter(only or [case["name"] for case in situations()]), collections.Counter(record["name"] for record in records)
    if wanted != got:
        print("could-not-run: missing %s, not asked for or twice %s" % (sorted(wanted - got)[:5], sorted(got - wanted)[:5]))
        return 2
    found = {(record["name"], what): amount for record in records for what, amount in judge(record).items()}
    print("%d situations, %d look right" % (len(records), len(records) - len({name for name, _ in found})))
    for what, number in collections.Counter(what for _, what in found).most_common():
        print("  %3d %s" % (number, what))
    demo = [record["name"] for record in records if is_demo(record)]
    print("demo moves: %d situations, %d look right" % (len(demo), len(set(demo) - {name for name, _ in found})))
    never = {key for key in found if key[1] in NEVER or key[0] in demo}
    if write:
        with open(KNOWN, "w", encoding="utf-8", newline="\n") as file:
            file.writelines("%s: %s\n" % key for key in sorted(set(found) - never))
        for key in sorted(never):
            print("NOT WRITTEN %s: %s" % key)
        return 1 if never else 0
    with open(KNOWN, encoding="utf-8") as file:
        known = {tuple(line.rstrip("\n").split(": ")) for line in file}
    new = sorted(set(found) - known | never)
    gone = sorted(key for key in known - set(found) if key[0] in {record["name"] for record in records})
    for key in gone:
        print("GONE %s: %s" % key)
    for key in new:
        print("NEW %s: %s (%s at %+d, %s)" % (*key, *found[key]))
    print("SUMMARY new %d gone %d known %d" % (len(new), len(gone), len(known)))
    return 1 if new else 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Exception:
        traceback.print_exc()
        sys.exit(2)  # Python's own code for this is 1, which means something new here.
