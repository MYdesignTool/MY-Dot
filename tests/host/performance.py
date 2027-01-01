"""Measure real render callbacks, independent of AE PNG encoding and polling."""
import json
from pathlib import Path
from statistics import median
import sys
from PIL import Image

root=Path(sys.argv[1])
trace=(root/"render.tsv").read_bytes()
report={}
for line in (root/"steps.tsv").read_text(encoding="utf-8-sig").splitlines():
    kind,*fields=line.split("\t")
    if kind!="sample":
        continue
    label=fields[0]
    index,start,end,w,h=map(int,fields[1:])
    callbacks=[r.split("\t") for r in trace[start:end].decode().splitlines()
               if r.startswith(("cpu\t","cuda\t"))]
    if len(callbacks)!=1:
        raise ValueError(f"{label} {index} needs one fresh render, got {len(callbacks)}")
    path,tid,t,scale,rw,rh,a,b,hz=callbacks[0]
    if (int(rw),int(rh))!=(w,h) or abs(float(t)/float(scale)-index/24)>1e-5:
        raise ValueError("Mismatched native callback")
    with Image.open(root/"frames"/f"{label}-{index}.png") as im:
        if im.size!=(w,h) or im.mode!="RGBA" or not im.getchannel("A").getbbox():
            raise ValueError("Invalid frame")
    rec=report.setdefault(label,dict(path=path,ms=[]))
    if rec["path"]!=path or index!=len(rec["ms"]):
        raise ValueError("Unexpected path or frame")
    rec["ms"].append((int(b)-int(a))*1000/int(hz))
if len(report)!=6:
    raise ValueError("Missing workload")
for label,rec in report.items():
    if len(rec["ms"])!=8:
        raise ValueError("Missing frames")
    rec["median_ms"]=median(rec["ms"][1:])
    print(label,rec["path"],rec["ms"][0],rec["median_ms"])
(root/"metrics.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
