"""Measure real render callbacks, independent of AE PNG encoding and polling."""
from hashlib import sha256
import json
from pathlib import Path
from statistics import median
import sys
from PIL import Image, ImageChops

root=Path(sys.argv[1])
if "--prepare" in sys.argv:
    # Give every run distinct footage paths but identical decoded bytes.
    Image.new("RGB",(512,288),(184,66,36)).save(root/"starOver.png")
    row=Image.new("RGBA",(3840,1))
    row.putdata([(x%256,255-x%256,(x*11)%256,(x*73)%256) for x in range(3840)])
    row.resize((3840,2160),0).save(root/"alpha4k.png")
    sys.exit(0)
trace=(root/"render.tsv").read_bytes()
launch=json.loads((root/"launch.json").read_text(encoding="utf-8-sig"))
profile=launch.get("profile4k",False)
throughput=launch.get("throughput",False)
report={}
queued=launch.get("throughputQueue",False)

def pixels_digest(file,w,h):
    # AE marks the fourth channel as unspecified. Hash all four samples,
    # excluding TIFF headers, offsets, creation times and row strip boundaries.
    with Image.open(file) as image:
        tags=image.tag_v2
        if (image.size!=(w,h) or tags[258]!=(8,8,8,8) or tags[259]!=1 or tags[262]!=2 or
                tags.get(284,1)!=1 or tags[277]!=4):
            raise ValueError("Unexpected TIFF layout")
        digest=sha256()
        size=0
        with file.open("rb") as stream:
            for pos,n in zip(tags[273],tags[279]):
                stream.seek(pos)
                block=stream.read(n)
                size+=len(block)
                digest.update(block)
        if size!=w*h*4:
            raise ValueError("Incomplete decoded TIFF")
        return digest.hexdigest()

def queue_case(fields):
    label=fields[0]
    start,end,count,w,h,wall=map(int,fields[1:])
    items=sorted((root/"frames").glob(label+"-*.tif"))
    if len(items)!=count or count!=(12 if w==3840 else 48):
        raise ValueError("Missing output frames")
    samples=[]
    for event in trace[start:end].decode().splitlines():
        path,*values=event.split("\t")
        if path not in ("cpu","cuda"):
            continue
        tid,t,scale,rw,rh,begin,stop,hz=map(int,values)
        if (w,h)!=(rw,rh) or (w==512 and path!="cuda"):
            raise ValueError("Unexpected surface or star path")
        samples.append((round(t*24/scale),path,begin,stop,(stop-begin)*1000/hz))
    if sorted(s[0] for s in samples)!=list(range(count)):
        raise ValueError(f"{label}: one fresh callback per frame required, saw {len(samples)}")
    overlap=max(sum(s[2]<=t[2]<s[3] for s in samples) for t in samples)
    if overlap<2:
        raise ValueError("No distinct frame overlap in "+label)
    hashes=[pixels_digest(f,w,h) for f in items]
    if len(set(hashes))!=count:
        raise ValueError("Expected animated frames")
    paths=sorted(set(s[1] for s in samples))
    print(label,"/".join(paths),wall,"ms",count,"frames",overlap,"overlapping")
    report[label]=dict(wall_ms=wall,frames=count,peak_overlap=overlap,paths=paths,
                       ms=[s[4] for s in sorted(samples)],pixel_hashes=hashes)

for line in (root/"steps.tsv").read_text(encoding="utf-8-sig").splitlines():
    kind,*fields=line.split("\t")
    if kind=="queue":
        if not queued:
            raise ValueError("Unexpected queue")
        queue_case(fields)
        continue
    if kind=="wall":
        label,index,ms=fields
        times=report[label].setdefault("export_ms",[])
        if len(times)!=int(index):
            raise ValueError("Invalid timing record")
        times.append(int(ms))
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
    if throughput:
        if label in ("ultra","starOver") and path!="cuda":
            raise ValueError("Dense stars must run on CUDA")
        if label!="ultra":
            with Image.open(root/"frames"/f"native-{label}-{index}.png") as native, Image.open(
                    root/"frames"/f"{label}-{index}.png") as actual:
                delta=ImageChops.difference(native,actual)
                peak=[hi for _,hi in delta.getextrema()]
                if any(peak):
                    raise ValueError(f"{label} {index} differs from native stack: {peak}")
                rec["exact_native"]=rec.get("exact_native",0)+1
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
if throughput and set(report)!={"original4k","photo4k","alpha4k","ultra","starOver"}:
    raise ValueError("Missing throughput case")
if len(report)!=(5 if throughput else 3 if profile else 6):
    raise ValueError("Missing workload")
for label,rec in report.items():
    if queued:
        continue
    if throughput and len(rec["export_ms"])!=32:
        raise ValueError("Missing frame export times")
    if len(rec["ms"])!=(32 if profile or throughput else 8):
        raise ValueError("Missing frames")
    warm=sorted(rec["ms"][1:])
    rec["median_ms"]=median(warm)
    rec["p95_ms"]=warm[(95*len(warm)+99)//100-1]
    rec["worst_ms"]=warm[-1]
    rec["over_60fps_budget"]=sum(t>1000/60 for t in warm)
    print(label,rec["path"],rec["ms"][0],rec["median_ms"])
(root/"metrics.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
