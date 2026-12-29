"""Check the final map session in three isolated HLDS qconsole logs.

Usage: python tests/check_scenes.py build/GoldNav-{1.9.1,2.0,2.1}-HLDS.log
Compile scene19/20/21.sma separately. Run one at a time on a disposable
cs_assault test server with FakeMeta and GoldNav, no other clients, -condebug.
The plugins change the camera and spawn test objects. Never install on a live server.
Allow a full cycle after joining before saving each log (30 seconds).
"""
import math
from pathlib import Path
import re
import sys


def verify(path, start, checks, geometry):
    session = Path(path).read_bytes().decode("latin1").split("Mapchange to cs_assault")[-1]
    for cycle in session.split(start)[1:]:
        if not all(re.search(pattern, cycle) for pattern in checks):
            continue
        rows = {int(t[1]): list(map(float, t[2:])) for t in
                (line.split() for line in cycle.splitlines()) if t and t[0] == "QA"}
        if geometry(rows) and not re.search(r"FIN \d+ \d+ 4", cycle):
            print("PASS", path)
            return
    raise SystemExit("No complete successful cycle in " + path)


def motion(rows):
    if not all(i in rows for i in [54, 60, 84, 86, 88, 92]):
        return False
    a, b = rows[54], rows[60]
    travel = math.dist(a[:2], b[:2])
    phase = (b[-1] - a[-1]) % 256
    return (abs(phase * 150 / 256 - travel) < 2 and
            any(18 < r[2] < 36 and abs(r[2] + r[3]) < 0.25 for i, r in rows.items() if i < 40) and
            rows[84][2] < rows[86][2] > rows[88][2] and rows[86][2] >= 84 and
            abs(rows[92][2] - 36) < 1)


def crossings(rows):
    return (any(158 <= i <= 174 and r[0] > -270 for i, r in rows.items()) and
            any(i >= 218 and r[0] > -270 and abs(r[2] - 108) < 2 for i, r in rows.items()))


if __name__ == "__main__":
    movement, actions, awareness = sys.argv[1:]
    verify(movement, "AUTO 1", ["DRY 0", "STRAFE 1", "OFF 1 1", "VAULT 1", r"FIN (?:8[5-9]|9\d) \d+ 3"], motion)
    verify(actions, "REJECT 0 0 0 0", ["BREAK ", "BUTTON 1", "DOOR 1", r"LINK \d+ 7",
           "PORT 1", "LIFT 1", r"FIN 2\d\d \d+ 3"], crossings)
    verify(awareness, "ADAPT 1", ["DISABLE 1", "PREDICT 1"],
           lambda rows: any(r[0] > -415 for i, r in rows.items() if 10 <= i <= 40))
