"""Does the judge catch a jump that ended wrong? Made-up records, no editor: python Tools/MotionRegression/test_judge_jump_sweep.py"""
import contextlib, io, json, os, sys, tempfile, unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import judge_jump_sweep as judge
from jump_situations import boxes, situations

CASES = {case["name"]: case for case in situations()}


def record(name, *path, pressed=0):
    """The jump of that name along (y, height, mode, montage) points, one a frame. The bones hang in the middle of the body, out of every wall."""
    case = CASES[name]
    frames = [[index, mode, montage, "Clip", [0, y, z], [0, 0, 0]] + [[0, y, z + 95]] * len(judge.BONES) for index, (y, z, mode, montage) in enumerate(path)]
    return dict(case, pressed=pressed, boxes=boxes(case), frames=frames)


def walk(y, z):
    return y, z, "WALKING", ""


def fall(y, z):
    return y, z, "FALLING", ""


def reaching(wrists, jump):
    """The same jump with the hands that high (cm) while a move plays."""
    for frame in jump["frames"]:
        if frame[judge.MONTAGE]:
            for hand in judge.HANDS:
                frame[judge.AT[hand]] = [0, frame[judge.FEET][1], wrists]
    return jump


class WrongEnd(unittest.TestCase):
    def ends(self, name, *path):
        return judge.wrong_end(record(name, *path))

    def test_the_right_end_passes(self):
        self.assertIsNone(self.ends("wall h120 jog 100", walk(-100, 2), (0, 60, "FLYING", "Mantle"), walk(200, 122)))
        self.assertIsNone(self.ends("wall h130 thin jog 100", walk(-100, 2), (0, 130, "FLYING", "Vault"), walk(300, 2)))
        self.assertIsNone(self.ends("gap h0 gap200 jog 100", walk(-100, 2), fall(50, 92), walk(300, 2)))
        self.assertIsNone(self.ends("drop h-150 jog 40", walk(-40, 2), fall(50, 92), walk(300, -147)))
        self.assertIsNone(self.ends("gap h400 gap200 jog 100", walk(-100, 2), fall(150, 92), fall(158, -800)))

    def test_a_record_that_stops_at_the_press_fails(self):
        self.assertEqual(self.ends("gap h0 gap200 jog 100", walk(-100, 2)), "the press is lost")
        self.assertEqual(self.ends("wall h400 jog 100", walk(-100, 2)), "the press is lost")

    def test_the_near_side_of_a_gap_is_not_the_far_side(self):
        self.assertEqual(self.ends("gap h0 gap200 jog 100", walk(-100, 2), fall(-60, 92), walk(-20, 2)), "does not get there")

    def test_the_wrong_height_behind_the_edge_fails(self):
        self.assertEqual(self.ends("wall h120 jog 100", walk(-100, 2), fall(0, 92), walk(200, 60)), "does not get there")
        self.assertEqual(self.ends("wall h130 thin jog 100", walk(-100, 2), (0, 130, "FLYING", "Climb"), walk(20, 132)), "does not get there")

    def test_hanging_on_is_not_standing_on_top(self):
        self.assertEqual(self.ends("wall h300 jog 100", walk(-100, 2), (-33, 105, "FLYING", "Shimmy")), "does not get there")

    def test_out_of_reach_stays_out_of_reach(self):
        self.assertEqual(self.ends("wall h400 jog 100", walk(-100, 2), (0, 200, "FLYING", "Grab"), walk(200, 402)), "climbs what is out of reach")
        for name, wrists, wrong in (("wall h370 jog 100", 358, "grabs what is out of reach"), ("wall h370 jog 100", 345, None), ("wall h400 jog 100", 290, "does not reach for it"),
                                    ("wall h400 walk 150", 290, None), ("wall h400 stand 70", 200, "does not reach for it")):
            with self.subTest(name=name, wrists=wrists):
                self.assertEqual(judge.wrong_end(reaching(wrists, record(name, walk(-100, 2), (-33, 172, "FLYING", "Grab"), walk(-42, 2)))), wrong)
        self.assertEqual(self.ends("wall h400 jog 100", walk(-100, 2), fall(-42, 92), walk(-42, 2)), "does not reach for it")
        self.assertEqual(judge.wrong_end(reaching(290, record("wall h400 stand 70", walk(-70, 2), (-33, 92, "FLYING", "Grab")))), "does not come down")

    def test_a_jump_from_a_stand_or_walk_cannot_grab_350(self):
        for name in ("wall h350 stand 70", "wall h350 walk 150", "gap h350 gap200 walk 15"):
            with self.subTest(name=name):
                grab = walk(-70, 2), (-33, 152, "FLYING", "Grab"), walk(-42, 2)
                self.assertIsNone(judge.wrong_end(reaching(290, record(name, *grab))))
                self.assertEqual(judge.wrong_end(reaching(338, record(name, *grab))), "grabs what is out of reach")
                self.assertEqual(self.ends(name, walk(-70, 2), fall(-42, 92), walk(300, 352)), "climbs what is out of reach")
        self.assertIsNone(self.ends("wall h300 walk 150", walk(-150, 2), (-33, 102, "FLYING", "Grab"), walk(100, 302)))

    def test_running_to_350_needs_a_foot_planted_on_the_wall(self):
        for name in ("wall h350 jog 250", "gap h350 gap200 sprint 15"):
            with self.subTest(name=name):
                wall = CASES[name]["gap"]
                rise = [(wall - 50, z, "FLYING", "Grab") for z in range(60, 100, 5)]
                jump = record(name, walk(-100, 2), *rise, walk(wall + 100, 352))
                self.assertEqual(judge.wrong_end(jump), "climbs without a wall step")
                for frame in jump["frames"][1:-1]:
                    frame[judge.AT["ball_l"]] = [10, wall - 6, frame[judge.FEET][2] + 30]
                self.assertEqual(judge.wrong_end(jump), "climbs without a wall step")
                for frame in jump["frames"][1:-1]:
                    frame[judge.AT["ball_l"]] = [10, wall - 6, 110]
                self.assertIsNone(judge.wrong_end(jump))


class HipsJump(unittest.TestCase):
    def found(self, *hips):
        """Hips that far ahead of a capsule going 300 cm/s."""
        path = record("flat h0 jog 300", *(walk(-300 + 5 * index, 2) for index in range(len(hips))))
        for frame, ahead in zip(path["frames"], hips):
            frame[judge.AT["pelvis"]] = [0, frame[judge.FEET][1] + ahead, 95]
        return judge.judge(path)

    def test_a_jump_and_a_steady_push_differ(self):
        self.assertIn("hips jump", self.found(0, 0, 0, 0, 10, 10, 10, 10))
        self.assertNotIn("hips jump", self.found(*range(0, 40, 5)))

    def test_a_stop_of_one_or_two_frames(self):
        self.assertIn("body stops for a frame", self.found(0, 0, 0, 0, -5, -5, -5, -5))
        self.assertIn("body stops for a frame", self.found(0, 0, 0, 0, -5, -10, -10, -10))
        self.assertNotIn("body stops for a frame", self.found(0, 0, 0, 0, 0, 0, 0, 0))


class Main(unittest.TestCase):
    def run_main(self, records, *arguments):
        folder = self.enterContext(tempfile.TemporaryDirectory())
        path = os.path.join(folder, "records.json")
        with open(path, "w") as file:
            json.dump(records, file)
        self.output = io.StringIO()
        with contextlib.redirect_stdout(self.output):
            return judge.main([path, *arguments])

    def accept(self, *lines):
        path = os.path.join(self.enterContext(tempfile.TemporaryDirectory()), "known.txt")
        with open(path, "w") as file:
            file.writelines(line + "\n" for line in lines)
        self.addCleanup(setattr, judge, "KNOWN", judge.KNOWN)
        judge.KNOWN = path

    def test_missing_and_double_records_are_no_pass(self):
        good = record("flat h0 jog 300", walk(-300, 2), fall(-250, 92), walk(-200, 2))
        self.assertEqual(self.run_main([]), 2)
        self.assertEqual(self.run_main([good]), 2)
        self.assertEqual(self.run_main([good, good], "--only=flat h0 jog 300"), 2)
        self.assertEqual(self.run_main([good], "--only=flat h0 jog 300;flat h0 jog 330"), 2)
        self.assertEqual(self.run_main([good], "--only=flat h0 jog 300;flat h0 jgo 330"), 2)

    def test_the_list_excuses_neither_broken_rules_nor_demo_moves(self):
        high = record("wall h400 jog 100", walk(-100, 2), (0, 200, "FLYING", "Grab"), walk(200, 402))
        demo = record("wall h300 jog 100", walk(-100, 2), (-33, 105, "FLYING", "Shimmy"))
        other = record("gap h300 gap200 jog 100", walk(-100, 2), (167, 105, "FLYING", "Shimmy"))
        for broken, what, code in ((high, "climbs what is out of reach", 1), (demo, "does not get there", 1), (other, "does not get there", 0)):
            self.accept(*("%s: %s" % (broken["name"], each) for each in {what, *judge.judge(broken)}))
            self.assertEqual(self.run_main([broken], "--only=" + broken["name"]), code, broken["name"])


if __name__ == "__main__":
    unittest.main()
