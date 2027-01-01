"""Compare actual queue output, check path dispatch and distinct-frame overlap."""
import json
import sys
from pathlib import Path
from PIL import Image, ImageChops

root = Path(sys.argv[1])
cuda = json.loads((root/"launch.json").read_text(encoding="utf-8-sig"))["cudaRequested"]
trace = (root/"render.tsv").read_bytes()
rows = [s.split("\t") for s in (root/"steps.tsv").read_text(encoding="utf-8-sig").splitlines()]
report = {"queue": {}, "diff": {}}
errors = []


def check(condition, label):
    if not condition:
        errors.append(label)
    print("PASS" if condition else "FAIL", label)


files = {}
for row in rows:
    if row[0]=="png":
        name=row[1]
        count,gpu,begin,end=map(int,row[2:])
        paths=[line.split(b"\t")[0] for line in trace[begin:end].splitlines()]
        files["png-"+name] = sorted((root/"frames").glob(name+"-*.png"),
                                     key=lambda f:int(f.stem.rsplit("-",1)[1]))
        check(len(files["png-"+name])==count and paths.count(b"cuda" if gpu else b"cpu")>=count
              and (b"cpu" if gpu else b"cuda") not in paths,name+" unmasked native dispatch")
        continue
    if row[0] != "queue":
        continue
    name = row[1]
    depth,count,gpu,mfr,begin,end,wall,done = map(int,row[2:])
    events = []
    for line in trace[begin:end].decode().splitlines():
        path,*values = line.split("\t")
        tid,t,scale,w,h,start,stop,freq = map(int,values)
        if path in ("cpu","cuda"):
            events.append((path,tid,t/scale,w,h,start,stop,freq))
    paths = {p:sum(e[0]==p for e in events) for p in ("cpu","cuda")}
    def overlap(samples):
        return max((len({other[2] for other in samples if other[5]<=e[5]<other[6]})
                    for e in samples), default=0)
    simultaneous = overlap(events)
    report["queue"][name] = dict(depth=depth,count=count,mfr=mfr,paths=paths,wall_ms=wall,
                                  threads=len({e[1] for e in events}), concurrent_frames=simultaneous,
                                  callback_ms=sum((e[6]-e[5])*1000/e[7] for e in events))
    if name in ("serial","parallel","device"):
        original = [e for e in events if e[2]<1.]
        dense = [e for e in events if e[2]>=1.]
        report["queue"][name].update(first24=overlap(original),dense12=overlap(dense))
        check(count==36 and {round(e[2]*24) for e in events}==set(range(36)),
              name+" original and dense frame coverage")
        if name=="device":
            check(overlap(original)>=2,"distinct original CUDA frames overlap")
            check(overlap(dense)>=2,"distinct dense CUDA frames overlap")
    print(name, report["queue"][name])
    files[name] = sorted((root/"frames").glob(name+"-*.tif"))
    check(done and len(files[name])==count and paths["cuda" if gpu else "cpu"]>=count
          and paths["cpu" if gpu else "cuda"]==0,
          name+" frames and native dispatch")
    if name == "parallel":
        check(simultaneous>=2 and len({e[1] for e in events})>=2, "MFR overlap on distinct frames")
    if name == "serial":
        check(simultaneous==1,"serial render never overlaps")
    if name == "device":
        check(simultaneous>=2,"CUDA and MFR overlap on distinct frames")
    if name.startswith("gpuStamp"):
        check(simultaneous>=2 and all(e[3:5]==(192,128) for e in events),name+" custom shape MFR overlap")


def rgba(path):
    with Image.open(path) as image:
        if "A" in image.getbands():
            return image.convert("RGBA")
        # AE 23.5 labels its fourth sample as TIFF ExtraSamples=0
        # (unspecified), so Pillow silently drops the exported alpha.
        tags = image.tag_v2
        if (tags[258]!=(8,8,8,8) or tags[259]!=1 or tags[262]!=2 or
                tags.get(284,1)!=1 or tags.get(338)!=(0,)):
            raise ValueError("Invalid RGBA TIFF "+str(path))
        with path.open("rb") as stream:
            data=bytearray()
            for pos,length in zip(tags[273],tags[279]):
                stream.seek(pos)
                data.extend(stream.read(length))
        if len(data)!=image.width*image.height*4:
            raise ValueError("Invalid TIFF strips")
        return Image.frombytes("RGBA",image.size,bytes(data))


def compare(a,b,exact,engine_check=False):
    first = None
    varied = False
    peak, error, changed, samples = [0]*4,0,0,0
    for f,g in zip(files[a],files[b]):
        ref,test = rgba(f),rgba(g)
        if ref.size!=test.size:
            raise ValueError("Invalid RGBA pair")
        if first is None:
            first = ref.tobytes()
        varied |= first != ref.tobytes()
        diff = ImageChops.difference(ref,test)
        for i,band in enumerate(diff.split()):
            peak[i] = max(peak[i],band.getextrema()[1])
            hist = band.histogram()
            changed += sum(hist[1:])
            error += sum(j*v for j,v in enumerate(hist))
            samples += sum(hist)
    key = a+"-"+b
    report["diff"][key] = dict(peak=peak, changed_channels=changed, samples=samples,
                               mean=error/max(1,samples))
    print(key, report["diff"][key])
    if engine_check:
        check(varied and samples and max(peak)<=1,key+" export quantization")
    else:
        check(varied and samples and (not changed if exact else
              (max(peak)<=1 and error/samples<.12)),key+" output")


compare("serial","parallel",True)
if cuda:
    configs = [r for r in rows if r[0]=="config"]
    check(len(configs)==9 and all(r[2:]==["3","1","1"] for r in configs),
          "layer mask and custom map assigned at every depth")
    compare("serial","device",False)
    for depth in ("8","16","32"):
        compare("software"+depth,"cpu"+depth,False,True)
        compare("cpu"+depth,"cuda"+depth,False)
        compare("png-cpu"+depth,"png-cuda"+depth,True)
        compare("refStamp"+depth,"gpuStamp"+depth,False,True)
        compare("png-refStamp"+depth,"png-gpuStamp"+depth,True)
        stamp=files["png-gpuStamp"+depth]
        hole=rgba(stamp[1]).getchannel("A")
        filled=rgba(stamp[4]).getchannel("A")
        dense=rgba(stamp[7]).getchannel("A")
        check(hole.getpixel((95,64))==0 and filled.getpixel((95,64))>120
              and dense.getextrema()[0]>0 and dense.getextrema()[1]>100,
              depth+" bpc custom stamp animation and dense coverage")
        minimum=rgba(stamp[-1]).getchannel("A").getextrema()
        check(0<minimum[0]<255 and minimum[0]==minimum[1],
              depth+" bpc 0.1 px uniform custom alpha")
        alpha = rgba(files["cuda"+depth][3]).getchannel("A")
        box = alpha.getbbox()
        check(box and box[0]>=140 and box[1]>=59 and box[2]<=340 and box[3]<=211
              and 0<alpha.getextrema()[1]<150,depth+" bpc layer mask coverage")
report["errors"] = errors
(root/"metrics.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
sys.exit(1 if errors else 0)
