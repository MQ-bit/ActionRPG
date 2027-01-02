"""What the player does in front of the first-person camera, and in which surroundings. The recorder and the judge read this one table."""

# A block: front from the start, depth, bottom, top and, when it does not fill the lane, from and to across it (cm, right is positive).
WALL = {height: [(600, 3000, 0, height)] for height in (115, 150, 200, 250, 300, 350)}
THIN = {height: [(600, 40, 0, height)] for height in (90, 130)}
STAIRS_UP = [(300 + 40 * step, 1400 - 40 * step, 0, 20 * (step + 1)) for step in range(8)]
STAIRS_DOWN = [(-300, 600, 0, 160)] + [(300 + 40 * step, 40, 0, 160 - 20 * (step + 1)) for step in range(7)]
ROOF = {height: [(-300, 700, 0, height)] for height in (150, 300)}
WINDOW = [(600, 20, 0, 100), (600, 20, 230, 330)]
INSIDE_CORNER = WALL[300] + [(200, 400, 0, 300, 150, 300)]
GAP_ASIDE = [(600, 400, 0, 300, -300, 60), (600, 400, 0, 300, 160, 300)]
WALL_BEHIND = WALL[300] + [(35, 300, 0, 300)]
# From a roof over a gap to a wall that is higher by so much.
def over_gap(gap, higher):
    return [(600 + gap, 3000, 0, 300 + higher), (-1500, 2100, 0, 300)]


# A narrow path: kind, points. The wall is on the right.
LEDGE = [(500, 300, 0, 700, 23, 423), (-300, 800, 0, 300), (500, 340, 0, 300, -17, 23), (800, 40, 0, 300, 23, 383), (700, 400, 0, 300, 383, 490)]
LEDGE_PATH = ("LEDGE", [(500, 0, 300), (823, 0, 300), (823, 400, 300)])
BEAM = [(-300, 800, 0, 300), (500, 600, 270, 300, -12.5, 12.5), (1100, 600, 0, 300)]
BEAM_PATH = ("BEAM", [(500, 0, 300), (1100, 0, 300)])
GAP = [(500, 600, 0, 300, 23, 300), (500, 600, 0, 300, -300, -29)]
GAP_PATH = ("GAP", [(500, 0, 0), (1100, 0, 0)])


def case(name, kind, keys, blocks=(), at=0.0, seconds=None, view=(-10.0, 0.0), look=None, height=0.0, path=None, holds=(), climb_holds=(), bars=()):
    """keys: (from s, to s, command), held when the command is a move. press "ARJump@<cm>" happens that far before the first block.
    holds: tops of the strips for the hands on the first block. climb_holds: (right, top) of the holds on it. bars: (front, top) of the bars across the lane. look: function of the time to the view's (pitch, yaw), for a player who moves the mouse."""
    return {"name": name, "kind": kind, "keys": keys, "blocks": list(blocks), "at": at, "seconds": seconds or (6.0 if kind == "steady" else 3.0), "view": view, "look": look, "height": height, "path": path, "holds": holds, "climb_holds": climb_holds, "bars": bars}


FORWARD = (0.0, 99.0, "ARMove 0 1")
SPRINT = (0.0, 0.0, "ARSprint 1")
WALK = (0.0, 0.0, "ARToggleWalk")
CROUCH = (0.0, 0.0, "ARCrouch")


def jump(distance):
    return (distance, None, "ARJump")


def turn(time):
    """Half a turn in 0.4 s."""
    return -10.0, 180.0 * min(max((time - 0.5) / 0.4, 0.0), 1.0)


def nod(time):
    """Down to the feet and up to the sky, standing."""
    return -10.0 - 75.0 * max(0.0, min((time - 0.3) / 0.5, 1.0, (1.6 - time) / 0.5)) + 75.0 * max(0.0, min((time - 1.6) / 0.5, 1.0)), 0.0


CASES = [
    case("stand", "steady", []),
    case("walk", "steady", [WALK, FORWARD]),
    case("jog", "steady", [FORWARD]),
    case("sprint", "steady", [SPRINT, FORWARD]),
    case("crouch walk", "steady", [CROUCH, FORWARD]),
    case("jog sideways", "steady", [(0.0, 99.0, "ARMove 1 0")], view=(-10.0, -90.0)),
    case("jog back", "steady", [(0.0, 99.0, "ARMove 0 -1")]),
    case("jog askew", "steady", [(0.0, 99.0, "ARMove 1 1")], view=(-10.0, -45.0)),
    case("stop", "foot", [(0.0, 1.5, "ARMove 0 1")]),
    case("turn standing", "foot", [], look=turn),
    case("turn jogging", "foot", [FORWARD], look=turn),
    case("nod", "foot", [], look=nod),
    case("crouch and stand", "foot", [(0.5, 0.5, "ARCrouch"), (1.7, 1.7, "ARCrouch")]),
    case("stairs up", "foot", [FORWARD], STAIRS_UP, seconds=2.5),
    case("stairs down", "foot", [FORWARD], STAIRS_DOWN, seconds=2.5, height=160.0),
    case("slide", "foot", [SPRINT, FORWARD, (1.2, 1.2, "ARCrouch")]),
    case("jump standing", "air", [(0.5, 0.5, "ARJump")], seconds=2.0),
    case("jump jogging", "air", [FORWARD, (1.0, 1.0, "ARJump")]),
    case("drop 150", "air", [FORWARD], ROOF[150], height=150.0),
    case("drop 300", "air", [FORWARD], ROOF[300], height=300.0),
    case("wall in the face", "foot", [FORWARD], WALL[350], at=450.0, seconds=2.0),
    case("hurdle 90 walk", "move", [WALK, FORWARD, jump(120)], THIN[90], at=250.0, seconds=3.5),
    case("hurdle 90 jog", "move", [FORWARD, jump(150)], THIN[90]),
    case("hurdle 90 sprint", "move", [SPRINT, FORWARD, jump(180)], THIN[90]),
    case("fence 130 jog", "move", [FORWARD, jump(150)], THIN[130]),
    case("window jog", "move", [FORWARD, jump(150)], WINDOW),
    case("mantle 115 jog", "move", [FORWARD, jump(150)], WALL[115]),
    case("climb 150 stand", "move", [(0.5, 0.5, "ARJump")], WALL[150], at=520.0),
    case("climb 200 jog", "move", [FORWARD, jump(150)], WALL[200], seconds=3.5, view=(10.0, 0.0)),
    case("climb 250 stand", "move", [(0.5, 0.5, "ARJump")], WALL[250], at=520.0, seconds=4.0, view=(35.0, 0.0)),
    case("climb 300 run", "move", [FORWARD, jump(200)], WALL[300], seconds=4.5, view=(20.0, 0.0)),
    case("wall kick 350 run", "move", [FORWARD, jump(250)], WALL[350], seconds=4.5, view=(25.0, 0.0)),
    case("hang and shimmy", "move", [(0.5, 0.5, "ARJump"), (2.5, 4.0, "ARMove 1 0")], WALL[300], at=520.0, seconds=4.5, view=(35.0, 0.0)),
    case("hang and climb", "move", [(0.5, 0.5, "ARJump"), (2.5, 2.7, "ARMove 0 1")], WALL[300], at=520.0, seconds=5.0, view=(35.0, 0.0)),
    case("hang and look back", "move", [(0.5, 0.5, "ARJump")], WALL[300], at=520.0, seconds=4.0, view=(35.0, 0.0), look=lambda time: (35.0 - 45.0 * min(max((time - 2.5) / 0.4, 0.0), 1.0), 180.0 * min(max((time - 2.5) / 0.4, 0.0), 1.0))),
    case("corner outside", "move", [(0.5, 0.5, "ARJump"), (2.5, 6.0, "ARMove 1 0")], [(600, 400, 0, 300, -120, 120)], at=520.0, seconds=6.0, view=(20.0, 0.0)),
    case("corner inside", "move", [(0.5, 0.5, "ARJump"), (2.5, 6.0, "ARMove 1 0")], INSIDE_CORNER, at=520.0, seconds=6.0, view=(20.0, 0.0)),
    case("leap aside", "move", [(0.5, 0.5, "ARJump"), (2.5, 3.5, "ARMove 1 0"), (2.7, 2.7, "ARJump")], GAP_ASIDE, at=520.0, seconds=4.5, view=(20.0, 0.0)),
    case("leap up", "move", [(0.5, 0.5, "ARJump"), (2.5, 4.5, "ARMove 0 1")], [(600, 400, 0, 575)], at=520.0, seconds=5.0, view=(35.0, 0.0), holds=(290, 382, 480)),
    case("leap back", "move", [(0.5, 0.5, "ARJump"), (2.5, 3.0, "ARMove 0 -1"), (2.6, 2.6, "ARJump")], WALL_BEHIND, at=520.0, seconds=5.0, view=(10.0, 0.0)),
    case("wall 60 jog", "move", [FORWARD, jump(100)], [(600, 40, 0, 60)]),
    case("gap 200, 120 up", "move", [SPRINT, FORWARD, jump(175)], over_gap(200, 120), at=-800.0, height=300.0, seconds=4.5),
    case("gap 350, 180 up", "move", [SPRINT, FORWARD, jump(450)], over_gap(350, 180), at=-800.0, height=300.0, seconds=4.5),
    case("gap 350, 250 up", "move", [SPRINT, FORWARD, jump(450)], over_gap(350, 250), at=-800.0, height=300.0, seconds=5.0),
    case("narrow ledge", "move", [FORWARD], LEDGE, at=300.0, seconds=11.0, height=300.0, path=LEDGE_PATH),
    case("beam", "move", [FORWARD], BEAM, at=300.0, seconds=5.0, height=300.0, path=BEAM_PATH),
    case("narrow gap", "move", [FORWARD], GAP, at=300.0, seconds=5.0, path=GAP_PATH),
    case("switch while jogging", "switch", [FORWARD, (1.0, 1.0, "ARToggleView"), (2.0, 2.0, "ARToggleView")]),
    case("switch while hanging", "switch", [(0.5, 0.5, "ARJump"), (2.0, 2.0, "ARToggleView"), (3.0, 3.0, "ARToggleView")], WALL[300], at=520.0, seconds=4.0, view=(20.0, 0.0)),
    case("switch in a climb", "switch", [FORWARD, jump(200), (1.5, 1.5, "ARToggleView"), (2.2, 2.2, "ARToggleView")], WALL[300], seconds=3.5, view=(20.0, 0.0)),
]

# The moves only the trial player has (run_view_check.ps1 -Trial).
HOLD_WALL = [(600, 400, 0, 468)]
COLUMNS = [(right, top) for right in (-52, 52) for top in (200, 267, 334, 401, 468)]
WIDE_HOLDS = [(right, top) for right in (0, 180) for top in (200, 292, 436)]


def bars(count, far=300):
    """From a roof to one that is so far along the bars. The bars hang 250 cm above the first."""
    beyond = 450 * (count - 1)
    return {"blocks": [(1350 + beyond, 3000, far - 300, far), (-300, 900, 0, 300)], "bars": [(930 + 450 * i, 550) for i in range(count)], "height": 300.0}


def aside(time):
    """To the right and back, hanging."""
    return -10.0, 90.0 * max(0.0, min((time - 2.2) / 0.3, 1.0, (3.4 - time) / 0.3))


TRIAL = [
    case("bar jog", "move", [FORWARD, jump(770)], seconds=4.0, **bars(1)),
    case("bar sprint", "move", [SPRINT, FORWARD, jump(770)], seconds=4.0, **bars(1)),
    case("three bars", "move", [FORWARD, jump(1670)], seconds=6.0, **bars(3)),
    case("bar, hang and go on", "move", [(0.0, 1.4, "ARMove 0 1"), jump(770), (3.8, 99.0, "ARMove 0 1")], seconds=6.5, **bars(1)),
    case("bar, hang and look aside", "move", [(0.0, 1.4, "ARMove 0 1"), jump(770)], seconds=4.5, look=aside, **bars(1)),
    case("bar overhead", "move", [(0.5, 0.5, "ARJump"), (2.0, 99.0, "ARMove 0 1")], seconds=4.5, bars=[(0, 290)]),
    case("bar and roll", "move", [FORWARD, jump(770)], seconds=4.5, **bars(1, 0)),
    case("roll 300 jog", "air", [FORWARD], ROOF[300], height=300.0),
    case("roll 300 sprint", "air", [SPRINT, FORWARD], ROOF[300], height=300.0),
    case("holds up", "move", [(0.5, 0.5, "ARJump"), (2.0, 99.0, "ARMove 0 1")], HOLD_WALL, at=520.0, seconds=7.0, view=(35.0, 0.0), climb_holds=COLUMNS),
    case("holds around", "move", [(0.5, 0.5, "ARJump"), (2.0, 2.2, "ARMove 1 0"), (3.2, 3.4, "ARMove -1 1"), (4.4, 4.6, "ARMove 0 -1")], HOLD_WALL, at=520.0, seconds=6.0, view=(20.0, 0.0), climb_holds=COLUMNS),
    case("holds, run at", "move", [FORWARD, jump(150)], HOLD_WALL, seconds=4.0, view=(20.0, 0.0), climb_holds=COLUMNS),
    case("holds, ready and leap aside", "move", [(0.5, 0.5, "ARJump"), (2.0, 4.0, "ARMove 1 0"), (3.3, 3.3, "ARJump")], HOLD_WALL, at=520.0, seconds=5.0, view=(20.0, 0.0), climb_holds=WIDE_HOLDS),
    case("holds, leap up and down", "move", [(0.5, 0.5, "ARJump"), (2.0, 3.0, "ARMove 0 1"), (4.5, 4.7, "ARMove 0 -1")], HOLD_WALL, at=520.0, seconds=6.0, view=(20.0, 0.0), climb_holds=WIDE_HOLDS),
]
