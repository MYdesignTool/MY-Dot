"""Native 8 bpc layer stack vs MY Dot, including every pair of byte alphas."""
import json
from pathlib import Path
import sys
from PIL import Image, ImageChops

root=Path(sys.argv[1])
if "--prepare" in sys.argv:
    for i,(rgb,bg) in enumerate([((0,0,255),(255,0,0)),((201,93,57),(39,193,112)),
                                 ((0,255,128),None),((173,48,234),None),
                                 ((0,255,128),None),((0,255,128),None),
                                 ((17,129,249),None),((247,5,106),None)]):
        for ink in (False,True):
            pixels=[]
            for y in range(256):
                for x in range(256):
                    if i>=6:
                        # Independent non-monotonic alpha and RGB for holdout tests.
                        if ink:
                            pixel=(*rgb,(137*x+71*y+i)%256)
                        else:
                            pixel=((49*x+31*y)%256,(x*y+19)%256,(3*x-5*y)%256,(x+157*y)%256)
                    elif ink:
                        pixel=(*rgb,y if x or y else 1)
                    elif bg:
                        pixel=(*bg,x)
                    else:
                        alpha={2:128,3:(x*73+17*y)%256,4:255,5:42}[i]
                        pixel=(x,255-x,(19*x+33)%256,alpha)
                    pixels.append(pixel)
            im=Image.new("RGBA",(256,256))
            im.putdata(pixels)
            im.save(root/(("ink" if ink else "base")+str(i)+".png"))
    sys.exit(0)

def pair(a,b,i):
    def frame(label):
        im=Image.open(root/"frames"/(label+str(i)+".png"))
        if im.size!=(256,256) or im.mode!="RGBA":
            raise ValueError("Invalid output")
        return im
    x,y=frame(a),frame(b)
    diff=ImageChops.difference(x,y)
    hist=diff.histogram()
    return dict(peak=[hi for lo,hi in diff.getextrema()],
                changed=sum(n for k,n in enumerate(hist) if k%256),
                mae=sum((k%256)*n for k,n in enumerate(hist))/(256*256*4),
                center=[x.getpixel((128,128)),y.getpixel((128,128))])

report={}
for i in range(8):
    report[i]=dict(ink=pair("ink","dots",i),over=pair("native","result",i),
                   straight=pair("straight","rgb",i))
    print(i,report[i])
for i in range(8,11):
    report[i]=dict(over=pair("native","result",i))
    print(i,report[i])
(root/"metrics.json").write_text(json.dumps(report,indent=2),encoding="utf-8")

trace=(root/"render.tsv").read_text().splitlines()
cuda=json.loads((root/"launch.json").read_text(encoding="utf-8-sig"))["cudaRequested"]
paths=[line.split("\t")[0] for line in trace if line.startswith(("cpu\t","cuda\t"))]
errors=[]
def check(ok,name):
    print("PASS" if ok else "FAIL",name)
    if not ok:
        errors.append(name)

check(len(paths)>=30 and set(paths)=={"cuda" if cuda else "cpu"},"native render dispatch")
for i,case in report.items():
    for name,values in case.items():
        check(not values["changed"],"scene %d exact %s"%(i,name))
with Image.open(root/"frames"/"input7.png") as source:
    for i in range(8,11):
        with Image.open(root/"frames"/f"native{i}.png") as stack:
            hist=ImageChops.difference(source,stack).histogram()
            check(sum(n for k,n in enumerate(hist) if k%256)>8192,
                  "scene %d visible dots over source"%i)
check(report[0]["over"]["center"][0]==(66,0,128,192),"native 50% blue over 50% red")
sys.exit(1 if errors else 0)
