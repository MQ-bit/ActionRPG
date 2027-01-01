"""The situations of the jump sweep, and where each one has to end. Read by jump_sweep.py (in the editor) and judge_jump_sweep.py.

One press of the jump key, with the way forward held all the time (stand: from the press on).
"""
PRESS = {"stand": (70,), "walk": (60, 150, 300), "jog": (100, 250, 450), "sprint": (150, 350, 600)}  # cm before the wall
RUN_UP = {"stand": 0, "walk": 300, "jog": 380, "sprint": 480}  # cm before the press
MOVING = ("walk", "jog", "sprint")
# Heights above the take-off floor (cm). Keep these independent of the game code.
HIGHEST_PLAIN_GRAB = 320
HIGHEST_LEDGE = 365


def situations():
    found = []

    def add(kind, gait, press, height=0, depth=900, gap=0, angle=0):
        name = "%s h%d%s%s%s %s %d" % (kind, height, " thin" if depth < 100 else "", " gap%d" % gap if gap else "", " ang%d" % angle if angle else "", gait, press)
        found.append({"name": name, "kind": kind, "gait": gait, "press": press, "h": height, "depth": depth, "gap": gap, "ang": angle})

    for height, depth in [(h, 900) for h in (60, 90, 120, 150, 180, 220, 260, 300, 350, 370, 400)] + [(h, 30) for h in (60, 90, 120, 140)] + [(130, 40)]:
        for gait, distances in PRESS.items():
            for press in distances:
                add("wall", gait, press, height, depth)
    for gap in (200, 350):
        for height in (0, 60, 120, 180, 250, 300, 350, 400):
            for gait in MOVING:
                if gait != "walk" or gap < 350:
                    for press in (100, 15, -25):  # below 0: just past the edge
                        add("gap", gait, press, height, 900, gap)
    add("gap", "sprint", -50, 350, 900, 200)  # the kicking foot has the farthest to go
    for height in (-150, -300):
        for gait in MOVING:
            for press in (40, -25):
                add("drop", gait, press, height)
    for gait in MOVING:
        for press in (300, 330, 360, 390):  # another foot in front at each
            add("flat", gait, press)
    for height in (90, 150, 220, 300):
        for angle in (25, 45):
            for gait, press in (("walk", 120), ("jog", 220)):
                add("wall", gait, press, height, 900, 0, angle)
    return found


def boxes(case):
    """y0, y1, z0, z1 of what stands in the lane. The wall's face (gap: the end of the floor) is at y 0."""
    if case["kind"] == "flat":
        return [(-1300, 1500, -300, 0)]
    if case["kind"] == "drop":
        return [(-1300, 0, -600, 0), (0, 1800, -900, case["h"])]
    if case["kind"] == "gap":
        return [(-1300, 0, -600, 0), (case["gap"], case["gap"] + case["depth"], -600, case["h"])]
    return [(-1300, 1800, -300, 0), (0, case["depth"], 0, case["h"])]


def expected_end(case):
    """on top: stands on it. beyond: over it, on the floor behind. below: reaches up at most, grabs nothing and comes down. goes on: lands and keeps going."""
    limit = HIGHEST_PLAIN_GRAB if case["gait"] in ("stand", "walk") else HIGHEST_LEDGE
    if case["h"] > limit:
        return "below"
    if case["kind"] in ("flat", "drop"):
        return "goes on"
    return "beyond" if case["kind"] == "wall" and case["depth"] < 100 else "on top"


def is_demo(case):
    """The four moves that have to look right with nothing excused (ADR-85): the 130 cm fence, the 120 cm box, the 300 cm ledge, and 350 cm at a run."""
    if case["kind"] != "wall" or case["ang"]:
        return False
    return (case["h"], case["depth"]) in ((130, 40), (120, 900), (300, 900)) or case["h"] == 350 and case["gait"] in ("jog", "sprint")
