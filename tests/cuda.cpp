// Exercise the exact embedded PTX on a real device before AE export/dithering.
#include "../plugin/gpu/Device.h"
#include "mydot/render.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace mydot;

namespace {
struct Driver {
    HMODULE lib=LoadLibraryExW(L"nvcuda.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    void *context=nullptr, *device=nullptr, *input=nullptr, *output=nullptr;

    template<class... Args> void call(const char* name, Args... args) {
        int (*f)(Args...);
        const auto fn=GetProcAddress(lib,name);
        std::memcpy(&f,&fn,sizeof(f));
        if (!f || f(args...)) throw std::runtime_error(name);
    }

    ~Driver() {
        gpu::dispose(device);
        // The standalone test owns the context and both its allocations.
        if (context) {
            try { call("cuCtxDestroy_v2",context); }
            catch (...) { std::cerr << "Context teardown failed\n"; }
        }
        if (lib) FreeLibrary(lib);
    }
};

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

using Pixel = std::array<float,4>;
constexpr int width=139, height=91, pitch=144;
constexpr size_t bytes=pitch*height*sizeof(Pixel);
constexpr int stride=pitch*sizeof(Pixel);

void exercise(Driver& driver) {
    driver.call("cuInit",0u);
    driver.call("cuCtxCreate_v2",&driver.context,0u,0);
    driver.device=gpu::create(driver.context);
    check(driver.device!=nullptr,"Module setup");
    driver.call("cuMemAlloc_v2",&driver.input,bytes);
    driver.call("cuMemAlloc_v2",&driver.output,bytes);
    std::vector<Pixel> source(pitch*height), cpu(source), gpuResult(source);
    for (int k=0;k<pitch*height;++k) {
        const float a=(k%17)/16.f;
        source[k]={a,.125f,.875f,(k%11)/10.f};
        std::reverse_copy(source[k].begin(),source[k].end(),gpuResult[k].begin());
    }
    driver.call("cuMemcpyHtoD_v2",driver.input,gpuResult.data(),bytes);
    const Image img{source.data(),width,height,stride,Depth::F32,2,4,AlphaMode::Straight};
    const Output dst{cpu.data(),width,height,stride,Depth::F32,7,5,AlphaMode::Straight};
    gpu::Work w{};
    Params p;
    p.shape=Shape::Custom;
    check(!gpu::prepare(w,p,1,1,160,110),"Custom must fall back");
    p.shape=Shape::Circle;
    p.spacingX=p.spacingY=.1;
    check(!gpu::prepare(w,p,1,1,160,110),"Dense grid must fall back");

    float peak=0;
    for (int n=0;n<75;++n) {
        const double sx=n%3==0 ? .5 : 1, sy=n%4==0 ? .5 : 1;
        const int lx=int(160/sx), ly=int(110/sy);
        p.shape=Shape(1+n%5);
        p.mask=Mask(1+n%3);
        p.sizeMode=SizeMode(1+(n/5)%3);
        p.rotation=Rotation(1+(n/3)%3);
        p.invertMask=n%7==1;
        p.invertSample=n%4==1;
        p.size=n%9==1 ? .3 : 13;
        p.roundness=.67;
        p.color={.14f,.98f,.75f};
        p.angle=31.25;
        p.opacity=.71;
        p.transparent=n%3!=0;
        p.background={.56f,.12f,.93f};
        p.centerX=76.25/sx;
        p.centerY=43.5/sy;
        p.spacingX=12;
        p.spacingY=13;
        p.gridAngle=11.7*n;
        p.seed=-373+n;
        p.randomX=3; p.randomY=1;
        p.randomHue=45; p.randomValue=.11; p.randomSat=.17;
        p.randomSize=.4; p.randomOpacity=.43; p.randomAngle=77;
        auto& e=p.effector;
        e.enabled=true;
        e.x=79.25/sx; e.y=53.75/sy;
        e.field=Field(1+(n/5)%5);
        e.angle=n%2 ? 90 : -63.7;
        e.diameter=95;
        e.falloff=n%4 ? .74 : 0;
        e.size=.62; e.opacity=.19; e.rotation=177; e.hue=91;
        check(render(p,{img,{},img,img},dst,{sx,sy,nullptr,nullptr,lx,ly})==Status::Ok,"CPU render");
        check(gpu::prepare(w,p,sx,sy,lx,ly),"Unexpected CPU fallback");
        w.source=w.mask=w.map={driver.input,width,height,stride,2,4};
        w.selectedMask=1;
        w.dst={driver.output,width,height,stride,7,5};
        check(gpu::render(driver.device,driver.context,nullptr,w),"GPU render");
        driver.call("cuMemcpyDtoH_v2",gpuResult.data(),driver.output,bytes);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const int k=y*pitch+x;
            for (int ch=0;ch<4;++ch) {
                const float error=std::abs(cpu[k][ch]-gpuResult[k][3-ch]);
                if (!(error<=.00001f)) {
                    std::cerr << "case " << n << " at " << x << "," << y << " ch " << ch
                              << " CPU " << cpu[k][ch] << " CUDA " << gpuResult[k][3-ch] << '\n';
                    throw std::runtime_error("Straight F32 pixel mismatch");
                }
                peak=std::max(peak,error);
            }
        }
    }
    std::cout << "PASS 75 FP32 comparisons, peak absolute error " << peak << '\n';
}
} // namespace

int main() {
    try {
        Driver driver;
        if (!driver.lib) return 77;
        exercise(driver);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
