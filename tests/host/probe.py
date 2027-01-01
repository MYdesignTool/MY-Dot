"""Drive the isolated AE fixture without desktop input. Requires MYDOT_PANEL_PROBE.

The geometry is captured from real DRAW callbacks. Drag deltas operate on
private C++ parameter copies and are not evidence of native mouse delivery.
"""
import csv
import json
import math
import sys
import time
from pathlib import Path

root = Path(sys.argv[1])
deadline = time.monotonic() + int(sys.argv[2]) - 8
sequence = 0
results = []
log = root / "panel.jsonl"


def wait(get, what, seconds):
    end = min(deadline, time.monotonic() + seconds)
    while time.monotonic() < end:
        if (root / "error.txt").exists():
            raise RuntimeError((root / "error.txt").read_text(encoding="utf-8-sig"))
        try:
            result = get()
            if result:
                return result
        except (FileNotFoundError, PermissionError, json.JSONDecodeError, IndexError):
            pass  # file in the process of being written by AE
        time.sleep(.05)
    raise RuntimeError("Timed out waiting for " + what)


def send(command):
    global sequence
    sequence += 1
    tmp = root / "next.txt"
    tmp.write_text(f"{sequence} {command}\n", encoding="ascii")
    tmp.replace(root / "command.txt")
    if command == "quit":
        return

    def ack():
        with (root / "state.tsv").open(encoding="utf-8-sig") as f:
            row = list(csv.DictReader(f, delimiter="\t"))[-1]
        if row["id"] == str(sequence) and row["ms"]:
            if row["event"] == "error":
                raise RuntimeError(command + " failed")
            return row
    return wait(ack, command, 5)


def near(actual, expected, label):
    if len(actual) != len(expected) or any(not math.isclose(a,b,abs_tol=.002)
                                           for a,b in zip(actual,expected)):
        raise ValueError(f"{label}: {actual} != {expected}")


def validate(row, pane, zoom, resolution, transformed, mode, sample):
    if (row["viewer"] != pane or row["E01"] != str(int(mode != 0)) or
            row["resolution"] != f"{resolution},{resolution}" or row["selected"] != "1" or
            row["G04"] != "320,180" or float(row["zoom"]) != zoom or
            (mode and int(row["E06"]) != mode)):
        raise ValueError("JSX readback mismatch " + str(row))
    if sample["drawn"] != int(mode != 0):
        raise ValueError("DRAW result")
    if not mode:
        if sample["grips"] or sample["lines"]:
            raise ValueError("Unexpected controls while disabled")
        return

    def rotate(p, deg):
        c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        return (c*p[0]-s*p[1], s*p[0]+c*p[1])

    world = pane == "comp" and transformed

    def project(x, y):
        if world:
            dx,dy = rotate(((x-320)*1.25,(y-180)*.75),30)
            x,y = 352+dx,196+dy
        return (x*zoom, y*zoom)

    def local_delta(x, y):
        x,y = x/zoom, y/zoom
        if world:
            x,y = rotate((x,y),-30)
            x,y = x/1.25,y/.75
        return (x,y)

    x,y = map(float,row["E02"].split(","))
    size, angle = float(row["E03"]), float(row["E04"])
    near([x,y,size,angle], [110,180,160,0], "fixture")
    near(sample["field"], [x,y,size,angle], "field")
    handles = {1:{1}, 2:{1,2}, 3:{1,2}, 4:{1,2,3,4}, 5:{1,2,3,4}}[mode]
    guides = {1:{4}, 2:{0}, 3:{0,1}, 4:{0,3}, 5:{0,2,3}}[mode]
    if ({g[0] for g in sample["grips"]} != handles or
            {g[0] for g in sample["lines"]} != guides):
        raise ValueError("Incorrect grips or guides")
    for kind,count,ax,ay,bx,by in sample["lines"]:
        if kind == 4:
            near([ax,ay,bx,by], project(x-320,y-180)+project(x+320,y+180), "map corners")
        elif kind in (0,1) and mode in (2,3):
            r = size/(4 if kind else 2)
            near([ax,ay,bx,by], project(x+r,y)+project(x-r,y), "ring diameter")
        elif kind == 2:
            near([ax,ay,bx,by], project(x,0)+project(x,360), "mirror axis")
        elif kind == 0:
            near([ax,ay,bx,by], project(x-80,y)+project(x+80,y), "endpoints")

    dx,dy = local_delta(12,16)
    for k,px,py,flags,*written in sample["grips"]:
        dest = [x,y,size,angle]
        if k == 1:
            grip = project(x,y)
            dest[:2] = x+dx,y+dy
        elif k in (2,3):
            sign = 1 if k == 2 else -1
            grip = project(x+sign*80,y)
            dest[2] = 2*(math.hypot(80+dx,dy) if mode in (2,3) else 80+sign*dx)
        else:
            length = 80 + 26/(zoom*(1.25 if world else 1))
            grip = project(x+length,y)
            dest[3] = math.degrees(math.atan2(dy,length+dx))
        near([px,py],grip,"grip")
        near([flags,*written],[{1:1,2:2,3:2,4:4}[k],*dest],"simulated drag")


def probe():
    wait(lambda: (root/"ready.txt").is_file(), "fixture", 70)
    send("move 110 180")
    wait(log.exists, "DRAW callbacks (check MYDOT_PANEL_PROBE build)", 5)
    for pane in ("comp","layer"):
        send(pane)
        for zoom,res,transform in ((1,1,False),(.5,1,False),(.5,2,False),
                                   (1,4,True),(2,2,True)):
            send("transform" if transform else "normal")
            send(f"resolution {res}")
            send(f"zoom {zoom}")
            send("on")
            for mode in (1,2,3,4,5,0):
                start = log.stat().st_size
                row = send(f"mode {mode}" if mode else "off")

                def latest():
                    with log.open("rb") as f:
                        f.seek(start)
                        records = [json.loads(s) for s in f if s.endswith(b"\n")]
                    return next((r for r in reversed(records)
                                 if r["viewer"] == pane and r["mode"] == mode), None)
                case = dict(viewer=pane, zoom=zoom, resolution=res, transformed=transform,
                            mode=mode, command=sequence)
                try:
                    case["draw"] = wait(latest, "new DRAW", 3)
                    validate(row,pane,zoom,res,transform,mode,case["draw"])
                except (RuntimeError,ValueError) as error:
                    case["error"] = str(error)
                    print("FAIL",sequence,pane,zoom,res,mode,error,flush=True)
                results.append(case)


try:
    probe()
finally:
    if (root/"ready.txt").exists():
        send("quit")
    (root/"panel-results.json").write_text(json.dumps(results,indent=2),encoding="utf-8")
passed = sum("error" not in case for case in results)
print(f"Host DRAW + simulated parameter writes: {passed}/{len(results)}. No mouse input.")
sys.exit(0 if passed == len(results) == 60 else 1)
