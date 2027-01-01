"""Measure real render callbacks, independent of AE PNG encoding and polling."""
import json
from pathlib import Path
from statistics import median
import sys
from PIL import Image, ImageChops

root=Path(sys.argv[1])
trace=(root/"render.tsv").read_bytes()
profile=json.loads((root/"launch.json").read_text(encoding="utf-8-sig")).get("profile4k",False)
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
    if profile:
        spans=trace[start:end].decode().splitlines()
        stages=rec.setdefault("stages",{})
        if path!="cuda":
            raise ValueError("Expected CUDA path")
        for stage in ("inputs","output","scratch","pending","device","release"):
            event,=[row.split("\t") for row in spans if row.startswith(stage+"\t")]
            if event[1]!=tid or event[2]!=t or event[3]!=scale:
                raise ValueError("Wrong callback")
            stages.setdefault(stage,[]).append((int(event[7])-int(event[6]))*1000/int(event[8]))
        source=[row.split("\t")[6:8] for row in spans if row.startswith("source\t")]
        rec.setdefault("source",[]).append(source)
        if label=="unmasked4k":
            with Image.open(root/"frames"/f"dense4k-{index}.png") as masked, Image.open(
                    root/"frames"/f"{label}-{index}.png") as unmasked:
                if any(hi for _,hi in ImageChops.difference(masked,unmasked).getextrema()):
                    raise ValueError("Opaque input optimization changed pixels")
        if label=="original4k" and source!=[["1","1"]]:
            raise ValueError("Original color input not requested")
        if label=="dense4k" and source!=[["1","0"]]:
            raise ValueError("Full alpha input pixels were requested")
if len(report)!=(3 if profile else 6):
    raise ValueError("Missing workload")
for label,rec in report.items():
    if len(rec["ms"])!=(32 if profile else 8):
        raise ValueError("Missing frames")
    warm=sorted(rec["ms"][1:])
    rec["median_ms"]=median(warm)
    rec["p95_ms"]=warm[(95*len(warm)+99)//100-1]
    rec["worst_ms"]=warm[-1]
    rec["over_60fps_budget"]=sum(t>1000/60 for t in warm)
    print(label,rec["path"],rec["ms"][0],rec["median_ms"])
(root/"metrics.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
