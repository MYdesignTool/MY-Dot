"""Check a new run against every decoded PNG in a verified baseline run."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
from PIL import Image, ImageChops


def identity(run):
    meta = json.loads((run / "launch.json").read_text(encoding="utf-8-sig"))
    filename = "DotQA.aex" if meta["matchName"] == "MY Dot QA" else "MY Dot.aex"
    digest = sha256((run / "package" / filename).read_bytes()).hexdigest().upper()
    if (not meta["verified"] or not meta["cleaned"] or meta["exitCode"] != 0 or
            meta["runId"] != run.name or meta["sha256"] != digest):
        raise ValueError(f"Unverified run or AEX mismatch in {run}")
    return {k:meta[k] for k in ("runId","sha256","scriptHash","version","hostPath","matchName")}


def compare(before, after):
    report = dict(baseline=identity(before), current=identity(after))
    if {report[k]["matchName"] for k in ("baseline","current")} - {"MY Dot", "MY Dot QA"}:
        raise ValueError("Unknown build identity")
    for key in ("hostPath","version"):
        if report["baseline"][key] != report["current"][key]:
            raise ValueError(f"{key} mismatch")
    frames = {}
    images = sorted(before.glob("frames/*.png")) + sorted(before.glob("*.png"))
    if not images or before.resolve() == after.resolve():
        raise ValueError("Two distinct runs with images are required")
    for file in images:
        name = file.relative_to(before).as_posix()
        with Image.open(file) as ref, Image.open(after / name) as cur:
            if ref.size != cur.size or ref.mode != cur.mode:
                raise ValueError(f"Format mismatch for {name}")
            diff = ImageChops.difference(ref.convert("RGBA"),cur.convert("RGBA"))
            frames[name] = [hi for lo,hi in diff.getextrema()]
    report["max_rgba_delta"] = frames
    report["changed"] = [name for name,value in frames.items() if any(value)]
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline",type=Path)
    parser.add_argument("current",type=Path)
    args = parser.parse_args()
    result = compare(args.baseline,args.current)
    path = args.current / ("compare-" + args.baseline.name + ".json")
    path.write_text(json.dumps(result,indent=2),encoding="utf-8")
    print("Images:", len(result["max_rgba_delta"]), "Changed:", result["changed"])
    raise SystemExit(int(bool(result["changed"])))
