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
    def compile_image(arch):
        check(nv.nvrtcCreateProgram(c.byref(program),src.read_bytes(),src.name.encode(),
                                    len(names),strings([f.read_bytes() for f in headers]),strings(names)))
        try:
            options = flags.copy()
            if arch:
                options[1] = f"--gpu-architecture=sm_{arch}".encode()
            status = nv.nvrtcCompileProgram(program,len(options),strings(options))
            log = result("ProgramLog").rstrip(b"\0")
            if log:
                print(log.decode(errors="replace"),file=sys.stderr)
            check(status)
            return result("CUBIN" if arch else "PTX")
        finally:
            check(nv.nvrtcDestroyProgram(c.byref(program)))

    images = {0:compile_image(0)}
    # Preassemble common desktop architectures so first use need not JIT.
    # Retain the portable PTX on older toolchains and for other devices.
    if hasattr(nv,"nvrtcGetSupportedArchs") and hasattr(nv,"nvrtcGetCUBIN"):
        count = c.c_int()
        check(nv.nvrtcGetNumSupportedArchs(c.byref(count)))
        supported = (c.c_int*count.value)()
        check(nv.nvrtcGetSupportedArchs(supported))
        for arch in (75,80,89):
            if arch in supported:
                images[arch] = compile_image(arch)
    for arch,code in images.items():
        kernels=(b"mydotRender",b"mydotFixed",b"alphaBounds",b"alphaLayout",b"alphaScale",
                 b"mydotCells",b"mydotCached",b"mydotRepeat",b"mydotStars",b"mydotStarPixels")
        if arch:
            if not code.startswith(b"\x7fELF") or any(k+b"\0" not in code for k in kernels):
                raise RuntimeError(f"Incomplete CUDA binary for sm_{arch}")
        elif b".extern .func" in code or any(b".entry "+k+b"(" not in code for k in kernels):
            raise RuntimeError("Kernel entry missing or PTX requires an external device function")

with destination.open("w",encoding="ascii") as header:
    for arch,code in images.items():
        symbol = f"mydotSM{arch}" if arch else "mydotPTX"
        header.write(f"alignas(16) static const unsigned char {symbol}[] = {{\n")
        for i in range(0,len(code),32):
            header.write(",".join(str(b) for b in code[i:i+32])+",\n")
        header.write("};\n")
    header.write("static const unsigned char* nativeImage(int arch) {\n")
    for arch in sorted(images,reverse=True):
        if arch:
            header.write(f"    if (arch>={arch} && arch<{arch//10*10+10}) return mydotSM{arch};\n")
    header.write("    return nullptr;\n}\n")
