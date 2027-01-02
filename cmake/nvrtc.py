"""Compile the device kernel at build time. No toolkit dependency in the AEX."""
import ctypes as c
import os
from pathlib import Path
import sys

dll, destination = map(Path,sys.argv[1:])
root = Path(__file__).resolve().parents[1]
with os.add_dll_directory(str(dll.resolve().parent)):
    # NVRTC 11 loads its builtins by base name with LoadLibrary.
    os.environ["PATH"] = str(dll.resolve().parent)+os.pathsep+os.environ["PATH"]
    nv = c.WinDLL(str(dll.resolve()))
    program = c.c_void_p()

    def check(code):
        if code:
            nv.nvrtcGetErrorString.restype = c.c_char_p
            raise RuntimeError(nv.nvrtcGetErrorString(code).decode())

    def strings(values):
        return (c.c_char_p*len(values))(*values)

    def result(kind):
        size = c.c_size_t()
        check(getattr(nv,"nvrtcGet"+kind+"Size")(program,c.byref(size)))
        data = c.create_string_buffer(size.value)
        check(getattr(nv,"nvrtcGet"+kind)(program,data))
        return data.raw

    src = root/"plugin/gpu/Dots.cu"
    flags = [b"--std=c++17",b"--gpu-architecture=compute_75",b"--fmad=false",
             b"--device-as-default-execution-space"]
    headers = [root/"include/mydot/params.h",src.parent/"Work.h",src.parent/"Pyramid.cuh",
               *(root/"src"/name for name in ("sampling.h","stamp.h","dot.h","alpha_math.h",
                                           "composite8.h","alpha8_rounding.h"))]
    names = [b"mydot/params.h"]+[f.name.encode() for f in headers[1:]]
    check(nv.nvrtcCreateProgram(c.byref(program),src.read_bytes(),src.name.encode(),
                                len(names),strings([f.read_bytes() for f in headers]),strings(names)))
    try:
        status = nv.nvrtcCompileProgram(program,len(flags),strings(flags))
        log = result("ProgramLog").rstrip(b"\0")
        if log:
            print(log.decode(errors="replace"),file=sys.stderr)
        check(status)
        code = result("PTX")
        kernels=(b"mydotRender",b"mydotFixed",b"alphaBounds",b"alphaLayout",b"alphaScale",
                 b"mydotCells",b"mydotCached",b"mydotRepeat",b"mydotStars",b"mydotStarPixels")
        if b".extern .func" in code or any(b".entry "+k+b"(" not in code for k in kernels):
            raise RuntimeError("Kernel entry missing or PTX requires an external device function")
    finally:
        check(nv.nvrtcDestroyProgram(c.byref(program)))

with destination.open("w",encoding="ascii") as header:
    header.write("static const unsigned char mydotPTX[] = {\n")
    for i in range(0,len(code),32):
        header.write(",".join(str(b) for b in code[i:i+32])+",\n")
    header.write("};\n")
