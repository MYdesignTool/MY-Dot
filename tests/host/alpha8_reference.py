"""Extract the byte unpremultiplication rounding rule from one synthetic AE ramp.

Usage: python tests/host/alpha8_reference.py artifacts/host/<composite-run>
Redirect stdout to src/alpha8_rounding.h to regenerate. No MY Dot pixels
are used. The other scenes are independent checks.
"""
from pathlib import Path
import sys
from PIL import Image

root = Path(sys.argv[1]) / "frames"
def ramp(label):
    path = root.parent / "base0.png" if label=="input" else root / (label+"0.png")
    img = Image.open(path)
    if img.mode != "RGBA" or img.size != (256, 256):
        raise ValueError("Expected a 256-square RGBA ramp")
    return img.get_flattened_data() if hasattr(img,"get_flattened_data") else img.getdata()

# Blue at full intensity over red: blue premultiplied = foreground alpha.
# Shift Channels exposes AE's straight RGB by forcing the result opaque.
values = {}
for bg, fg, native, straight in zip(*(ramp(label) for label in
                                      ("input", "ink", "native", "straight"))):
    v, a = fg[3], native[3]
    if bg[2] or fg[2] != v or straight[3] != 255 or a != v + (bg[3]*(255-v)+127)//255:
        raise ValueError("Invalid native ramp")
    if values.setdefault((a,v),straight[2]) != straight[2]:
        raise ValueError("Inconsistent unpremultiplication")

rows = [0]
for a in range(1,256):
    codes = []
    for v in range(a+1):
        delta = (v*255+a-1)//a - values[a,v]
        if delta == 1 and v:
            codes.append(v)
        elif delta:
            raise ValueError("Unexpected byte rounding rule")
    if len(codes)>8:
        raise ValueError("Too many codes in one row")
    rows.append(sum(code<<(8*i) for i,code in enumerate(codes)))

print("""// Generated from AE 23.5 by tests/host/alpha8_reference.py.
// Each row lists the nonzero premultiplied channel codes that AE rounds
// one step below ceil(255 * channel / alpha). Zero bytes are padding.
#pragma once
namespace mydot::detail {
#ifdef __CUDACC_RTC__
__device__ __constant__
#else
inline constexpr
#endif
unsigned long long roundDown8[256] = {""")
for offset in range(0,256,4):
    print("    " + ", ".join(f"0x{v:016x}ULL" for v in rows[offset:offset+4]) + ",")
print("};\n} // namespace mydot::detail")
