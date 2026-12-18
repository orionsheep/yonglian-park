import json
import unittest
from multicam import ROOT, calibrate, snapshot, measure

class Tests(unittest.TestCase):
    def setUp(self):
        self.c = json.loads((ROOT/"cameras.json").read_text())

    def test_roi_and_expiry(self):
        a,b = list(calibrate(self.c))
        rows = [[0]*5+[.5,.5], [0]*5+[0.,.1], [0]*5+[-1.,-1.]]
        p = measure(self.c[0], a, rows, 10)
        q = measure(self.c[1], b, rows, 11)
        self.assertEqual(p["localXY"], [[10,10]])
        self.assertEqual(snapshot([p,q],14)["points"], [q])
        self.assertEqual(snapshot([p,q],15)["points"], [])

    def test_reject_duplicate(self):
        self.c[1]["name"] = self.c[0]["name"]
        with self.assertRaises(ValueError):
            list(calibrate(self.c))

    def test_reject_bad_holdout(self):
        self.c[0]["check"][0][2] += 2
        with self.assertRaises(ValueError):
            list(calibrate(self.c))

    def test_reject_degenerate(self):
        self.c[0]["image"] = [[0,0]] * 4
        with self.assertRaises(ValueError):
            list(calibrate(self.c))

unittest.main()
