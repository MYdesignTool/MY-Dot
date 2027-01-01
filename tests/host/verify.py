"""Decode the actual host files. Exit zero only when all named observations pass."""
import json
import math
import sys
from pathlib import Path
from PIL import Image, ImageChops

folder = Path(sys.argv[1])
rows = [s.lstrip("\ufeff").split("\t")
        for s in (folder / "steps.tsv").read_text(encoding="utf-8-sig").splitlines()]
results, frames = {}, {}
metrics = {"checks": results, "frames": {}}


def check(name, passed):
    results[name] = bool(passed)
    print("PASS" if passed else "FAIL", name)


def frame(name):
    if name not in frames:
        with Image.open(folder / "frames" / (name + ".png")) as img:
            if img.size != (192, 128) or img.format != "PNG" or "A" not in img.getbands():
                raise ValueError("Invalid RGBA output " + name)
            rgba = img.convert("RGBA")
        frames[name] = rgba
        hist = rgba.getchannel("A").histogram()
        metrics["frames"][name] = dict(alpha_area=sum(i*n for i, n in enumerate(hist))/255,
                                       partial_pixels=sum(hist[1:-1]))
    return frames[name]


def a(name, x=96, y=64):
    return frame(name).getpixel((x,y))[3]


def area(name):
    frame(name)
    return metrics["frames"][name]["alpha_area"]


def same(one, two):
    return frame(one).tobytes() == frame(two).tobytes()


def close_values(expected, actual):
    x, y = [list(map(float, s.split(","))) for s in (expected, actual)]
    return len(x) == len(y) and all(abs(i-j) < 0.0001 for i,j in zip(x,y))


def verify():
    check("JSX complete", rows[-1] == ["complete"])
    ids = [101,102,103,104,105,107,108,109,202,203,204,206,301,302,401,402,404,
           503,504,506,507,508,509,510,511,512,601,
           701,702,703,704,705,706,707,709,711,712,713,714,715]
    launch = json.loads((folder/"launch.json").read_text(encoding="utf-8-sig"))
    prefix = launch["matchName"] + "-"
    if prefix == "MY Dot QA-":
        trace = (folder/"render.tsv").read_text().splitlines()
        controls = [r.split("\t")[2:6] for r in trace if r.startswith("controls\t")]
        check("six angle dials and random rotation slider start collapsed",
              controls and controls[0] == ["6","6","1","1"])
        paths = {p:sum(r.startswith(p+"\t") for r in trace) for p in ("cpu","cuda")}
        metrics["render_callbacks"] = paths
        check("native render dispatch including custom shapes",
              paths["cuda" if launch["cudaRequested"] else "cpu"]>0 and
              paths["cpu" if launch["cudaRequested"] else "cuda"]==0)
        if launch["cudaRequested"]:
            plans = [list(map(int,r.split("\t")[2:8])) for r in trace if r.startswith("plan\t")]
            check("custom and analytic shapes reach CUDA",
                  any(shape==6 and flags & 2 for _,_,flags,_,_,shape in plans)
                  and all(flags & 2 for _,_,flags,_,_,shape in plans if shape==6)
                  and {depth for _,_,flags,depth,_,_ in plans if flags & 2} == {8,16,32})
    ordered = [r for r in rows if r[0] == "param" and r[2].startswith(prefix)]
    properties = {"MY Dot-" + r[2][len(prefix):]:r[3:] for r in ordered}
    layout = [int(r[2][len(prefix):]) for r in ordered]
    check("three groups with background in basic settings",
          layout == [100,*ids[:17],601,199,500,*ids[17:26],599,700,*ids[27:],799]
          and properties["MY Dot-0100"][0] in ("基础设置","Basic Settings"))
    check("40 native properties including bundled layer sources",
          all("MY Dot-%04d" % i in properties for i in ids))
    check("control names", properties["MY Dot-0101"][0] in ("形状", "Shape") and
          properties["MY Dot-0601"][0] in ("背景", "Background") and
          properties["MY Dot-0601"][1]=="1" and "MY Dot-0602" not in properties)
    changes = [r[1:] for r in rows if r[0] == "set"]
    failed = [row for row in changes if not close_values(row[1], row[2])]
    metrics["parameter_mismatches"] = failed
    check("parameter writes and readback", bool(changes) and not failed)
    for r in rows:
        if r[0] == "frame":
            frame(r[1])
    check("default grid center, pitch and transparency",
          a("default") == a("default",116) == 255 and a("default",106) == 0 and
          metrics["frames"]["default"]["partial_pixels"] > 0)
    # 3 x 2 visible disk-equivalents including the top and bottom halves.
    check("circle area", abs(area("shape1") - 6*math.pi*400) < 80)
    check("silhouettes", area("shape2") > area("shape3") > area("shape1") >
          area("shape4") > area("shape5") > 0 and area("shape6") == 0)
    check("alpha-only stamp, hole and soft edge", frame("custom").getpixel((96,48)) ==
          (0,0,255,255) and a("custom") == 0 and 126 <= a("custom",96,80) <= 129)
    check("custom stamp follows the current frame and rewinds",
          a("stampFilled") == 255 and same("custom","stampRewind"))
    check("no assigned layer bypasses mask", same("custom","unassignedMask"))
    check("external alpha independent of stamp", a("mask",32,48) == a("inverted",160,48) == 255 and
          a("mask",160,48) == a("inverted",32,48) == 0 and same("custom","unmasked"))
    check("background", frame("background").getpixel((64,64)) == (255,255,255,255)
          and frame("background").getpixel((96,64)) == (0,0,255,255))
    check("exactly two background entries",["backgroundMenu","1","2","1"] in rows)
    for depth in ("8","16","32"):
        clear="clearDots"+depth
        orig="overInput"+depth
        masked="maskedInput"+depth
        check(depth+" bpc source-over, mask only dots, restore transparent",
              same(clear,"clearAgain"+depth) and a(clear,60)==0 and a(orig,130)==0
              and abs(a(orig,32)-191)<=1 and abs(a(orig,60)-128)<=1
              and abs(a(orig,160)-128)<=1 and abs(a(masked,32)-159)<=2
              and a(masked,160)==0 and a(masked,60)==a(orig,60))
        # AE exports premultiplied PNG samples here and may apply viewer
        # exposure at 32 bpc. Verify against a native stack at the same depth.
        actual=frame(orig).getpixel((32,64))
        native=frame("nativePartial"+depth).getpixel((32,64))
        metrics.setdefault("source_over",{})[depth] = dict(
            result=actual,native=native,delta=[c-v for c,v in zip(actual,native)])
        # At 8 bpc AE's native two-layer blend adds two red codes (66).
        # Retain that discrepancy above. Use the higher precision 16 bpc
        # composite and the exact 8-bit premultiplied result as independent
        # controls. Both 8 and 16 bpc are exported without viewer exposure.
        reference=frame("nativePartial16").getpixel((32,64)) if depth=="8" else native
        check(depth+" bpc blue over translucent red vs 16/32 bpc native stack",
              all(abs(c-v)<=1 for c,v in zip(actual,reference)) and actual[2]>actual[0]>0)
    check("8 bpc premultiplied output",frame("overInput8").getpixel((32,64))==(64,0,128,192))
    check("rotation modes", all(not same("rotation"+i,"rotation"+j) for i,j in ("12","13","23")))
    check("seed and time", same("seed77","seed77again") and not same("seed77","seed78"))
    check("luminance diameter", abs(area("luma")/area("shape1") - .25**2) < .005 and
          abs(area("lumaInv")/area("shape1") - .75**2) < .01)
    check("half-alpha gray keeps straight luma", 19 <= sum(
          a("partialGrey", x)/255 for x in range(64,128)) <= 21)
    check("half-alpha gray scales map strength", abs(a("partialMap") - 255*.75) <= 1)
    check("source mask vs none", a("defaultMask",32) == a("noMask",160) == 255 and a("defaultMask",160) == 0)
    check("alpha halftone", a("alpha",32) == a("alphaInv",160) == 255 and
          a("alpha",160) == a("alphaInv",32) == 0)
    for source,label in (("2","luma"),("3","alpha")):
        for name in ("ramp","reversed"):
            values = []
            for k in range(6):
                box = (32*k,32,32*(k+1),96)
                hist = frame(name+source).getchannel("A").crop(box).histogram()
                values.append(sum(i*n for i,n in enumerate(hist))/(255*math.pi*12**2))
            metrics.setdefault("disk_area_ratios", {})[name+source] = values
            levels = range(6) if name == "ramp" else reversed(range(6))
            check(label+" "+name+" diameter at six levels",
                  all(abs(v-(k/5)**2) < .01 for v,k in zip(values,levels)))
    for k in ("keys","copy","reopened"):
        values = next(row[1:] for row in rows if row[0] == k)
        check(k + " sub-step interpolation and seed", close_values("10.123,22.625,35.127,77", ",".join(values)))
    check("copy and reopen pixels", area("middle") > 0 and same("middle","copied") and same("middle","reopened"))
    check("field defaults", properties["MY Dot-0701"][1] == "0" and
          close_values("96,64", properties["MY Dot-0702"][1]) and
          all(float(properties["MY Dot-%04d" % i][1]) == expected
              for i,expected in ((703,200),(705,100),(706,2))))
    check("zero amounts, missing map and zero range", all(same("off",k) for k in ("zero","field1","mapZero")))
    def profile(name, expected):
        return all(abs(a(name,x) - 255*v) <= 1.01 for x,v in zip((32,96,160), expected))
    check("field map uses red luminance", profile("map", (.7874, .8937, 1)))
    check("E02 translates sampling without moving grid",
          profile("mapRight", (1,.7874,.8937)) and profile("mapOrigin",(1,1,1))
          and same("map","mapReset"))
    check("G04 moves dots independently of the field",
          ["independent","80,64","96,64"] in rows and a("gridMoved") == 0 and
          abs(a("gridMoved",80) - 255*.7874) <= 1)
    selection = [row[1:] for row in rows if row[0] == "selection"]
    metrics["effect_selection"] = selection
    phases = [("midBefore","0"), ("midAfter","0"), ("selectedBefore","1"), ("selectedAfter","1")]
    check("effect selection does not appear in output",
          len(selection) == len(phases) and
          all(label == phase and target == active == selection[0][1] and viewer == layer == "1" and
              effect == expected and float(t) == .5
              for (label,target,active,viewer,layer,effect,t), (phase,expected) in zip(selection,phases)) and
          same("selected","mid"))
    check("radial weights", profile("field2", (.5,0,.5)) and a("field2",96,0) in (127,128))
    check("ring weights", profile("field3", (0,1,0)))
    check("linear weights", profile("field4", (.15625,.5,.84375)))
    check("mirrored linear weights", profile("field5", (.5,0,.5)) and a("field5",96,0) == 0)
    check("effector size and rotation", a("off",113) == 0 and a("double",113) == 255 and
          not same("upright","turn") and abs(area("upright")-area("turn")) < 10)
    check("effector HSV", frame("hue").getpixel((96,64)) == (0,255,0,255) and
          frame("sat").getpixel((96,64)) == (255,255,255,255) and
          frame("value").getpixel((96,64))[0] in (127,128))
    animation = {int(r[1]):r[2] for r in rows if r[0] == "anim"}
    refs = [r[1:] for r in rows if r[0] == "reference"]
    metrics["point_control_comparison"] = refs
    check("position matches AE Point Control at five times", len(refs) == 5 and
          all(close_values(ref, measured) for t,ref,measured in refs) and
          close_values(refs[2][1], animation[702]) and close_values(refs[0][1], "64,64") and
          close_values(refs[-1][1], "128,64"))
    check("field keyframes", all(close_values(expected, animation[k]) for k,expected in
          ((703,"128"),(704,"0"),(705,"75"))) and profile("mid",(0,7/27,1)) and
          not same("start","mid") and not same("mid","end") and same("end","repeat") and
          same("mid","reopenField"))
    for file, factor in (("half",2), ("quarter",4)):
        with Image.open(folder / (file+".png")) as preview:
            alpha = preview.getchannel("A")
            check(file + " resolution field, centers and bounds", preview.size == (192//factor,128//factor)
                  and all(abs(alpha.getpixel((x//factor,64//factor))-a("mid",x)) <= 1 for x in (32,96,160))
                  and all(abs(v*factor-full) <= factor for v,full in zip(
                      alpha.getbbox(),frame("mid").getchannel("A").getbbox())))
    samples = {int(r[1]):r[2:] for r in rows if r[0] == "alpha"}
    colors = {int(r[1]):r[2:] for r in rows if r[0] == "rgb"}
    metrics["alpha_samples"] = samples
    metrics["color_samples"] = colors
    for depth, tolerance in ((8, .5/255 + 1e-6), (16, .5/32768 + 1e-6), (32, 1e-6)):
        alpha_diff = {}
        for t in ("start","mid","end"):
            ch = frame("anim%d_%s" % (depth,t)).getchannel("A")
            alpha_diff[t] = ImageChops.difference(ch,frame(t).getchannel("A")).getextrema()[1]
        metrics.setdefault("animation_max_alpha_delta", {})[depth] = alpha_diff
        check(str(depth) + " bpc animated field alpha across all pixels", max(alpha_diff.values()) <= 1)
        value, opacity, error = samples[depth]
        check(str(depth) + " bpc alpha probe", not error and
              abs(float(value) - float(opacity)/100) <= tolerance and
              abs(a("depth" + str(depth))/255 - .37123) < .005)
        actual, control = [list(map(float, s.split(","))) for s in colors[depth]]
        target = (0.38917, 0.76253, 0.17851, 1)
        check(str(depth) + " bpc RGB probe", len(actual) == 3 and len(control) == 4 and
              all(abs(v-e) <= 1e-6 for v,e in zip(control,target)) and
              all(abs(v-e) <= tolerance for v,e in zip(actual,control)) and
              all(abs(v-e) <= tolerance for v,e in zip(actual,target)))
        reference = frame("native" + str(depth)).getpixel((96,64))
        result = frame("depth" + str(depth)).getpixel((96,64))
        background = frame("overWhite" + str(depth)).getpixel((96,64))
        # The 32 bpc viewer can apply exposure when exporting a PNG. Use a
        # same-depth native AE solid for each background, plus numeric probes.
        native_over = frame("nativeOver" + str(depth)).getpixel((96,64))
        metrics.setdefault("transparent_blue", {})[depth] = [reference, result, native_over, background]
        check(str(depth) + " bpc transparent blue vs native and over white",
              all(abs(r-c) <= 1 for r,c in zip(reference,result)) and
              all(abs(r-c) <= 1 for r,c in zip(background,native_over)) and
              background[2] > background[0] > 0 and background[3] == 255)
    with Image.open(folder / "orbit.png") as demo:
        check("sample project and frame", demo.size == (960,540) and
              (folder / "MY Dot - Orbit.aep").stat().st_size > 0 and
              all(hi-lo > 100 for lo, hi in demo.getextrema()[:3]))


try:
    verify()
finally:
    (folder / "metrics.json").write_text(json.dumps(metrics, indent=2), encoding="utf-8")
sys.exit(0 if all(results.values()) else 1)
