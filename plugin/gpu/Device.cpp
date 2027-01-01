#include "Device.h"
#include "DotsPTX.h"
#include "mydot/render.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <type_traits>

namespace mydot::gpu {
static_assert(std::is_trivially_copyable_v<Work>);
namespace {
// Resolve the x64 driver ABI once per AE device. We never own the host's
// context, stream or buffers. The installed plug-in does not load NVRTC.
struct Device {
    HMODULE driver = LoadLibraryExW(L"nvcuda.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    void *context=nullptr, *module=nullptr, *kernel=nullptr;
    int (*init)(unsigned);
    int (*push)(void*);
    int (*pop)(void**);
    int (*load)(void**,const void*);
    int (*unload)(void*);
    int (*function)(void**,void*,const char*);
    int (*launch)(void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,void*,void**,void**);
    int (*sync)(void*);

    template<class F> bool bind(F& f, const char* name) {
        const auto address = GetProcAddress(driver,name);
        static_assert(sizeof(address)==sizeof(f));
        std::memcpy(&f,&address,sizeof(f));
        return address!=nullptr;
    }

    bool open(void* ctx) {
        if (!driver || !ctx || !bind(init,"cuInit") || !bind(push,"cuCtxPushCurrent_v2") ||
            !bind(pop,"cuCtxPopCurrent_v2") || !bind(load,"cuModuleLoadData") ||
            !bind(unload,"cuModuleUnload") || !bind(function,"cuModuleGetFunction") ||
            !bind(launch,"cuLaunchKernel") || !bind(sync,"cuStreamSynchronize") ||
            init(0) || push(ctx)) return false;
        context = ctx;
        const bool ready = !load(&module,mydotPTX) && !function(&kernel,module,"mydotRender");
        void* previous = nullptr;
        return !pop(&previous) && ready;
    }

    ~Device() {
        if (module && !push(context)) {
            void* previous = nullptr;
            unload(module);
            pop(&previous);
        }
        if (driver) FreeLibrary(driver);
    }
};
} // namespace

void* create(void* context) {
    auto device = std::make_unique<Device>();
    return device->open(context) ? device.release() : nullptr;
}

void dispose(void* device) { delete static_cast<Device*>(device); }

bool prepare(Work& w, const Params& p, double sx, double sy, int width, int height) {
    if (p.shape==Shape::Custom || !validParams(p,{sx,sy}) || width<=0 || height<=0 ||
        double(width)*height*sx*sy>128000000.) return false;
    w.p=p;
    w.layerWidth=width;
    w.layerHeight=height;
    w.scaleX=sx;
    w.scaleY=sy;
    constexpr double pi = 3.14159265358979323846;
    w.gridC=std::cos(p.gridAngle*(pi/180));
    w.gridS=std::sin(p.gridAngle*(pi/180));
    const double gain=p.effector.active() ? 1+std::max(0.,p.effector.size) : 1;
    const double r=p.size*0.5*(1+std::abs(p.randomSize))*gain;
    const double radius=p.shape==Shape::Circle || p.shape==Shape::Star ? r : r*std::sqrt(2.);
    const double reach=std::max(radius+0.5/std::min(sx,sy),std::sqrt(2.)/std::min(sx,sy));
    const double c=std::abs(w.gridC), s=std::abs(w.gridS);
    w.extentX=c*blockWidth*0.5/sx+s*blockHeight*0.5/sy+reach+std::abs(p.randomX);
    w.extentY=s*blockWidth*0.5/sx+c*blockHeight*0.5/sy+reach+std::abs(p.randomY);
    // Reserve an extra row and column for floating-point boundary rounding.
    // Dense requests retain the CPU's budget and cancellation checks.
    const double cols=std::floor(2*w.extentX/p.spacingX)+2;
    const double rows=std::floor(2*w.extentY/p.spacingY)+2;
    const double range=std::abs(p.centerX)+std::abs(p.centerY)+width+height+w.extentX+w.extentY;
    return range/std::min(p.spacingX,p.spacingY)<1.e12 &&
           cols*rows<=blockWidth*blockHeight && cols*rows*width*sx*height*sy<=512000000.;
}

bool render(const void* device, void* context, void* stream, Work& w) {
    const auto* d=static_cast<const Device*>(device);
    if (!d || d->context!=context || d->push(context)) return false;
    void* args[]={&w};
    const unsigned nx=(w.dst.width+blockWidth-1)/blockWidth;
    const unsigned ny=(w.dst.height+blockHeight-1)/blockHeight;
    const bool ok=!d->launch(d->kernel,nx,ny,1,blockWidth,blockHeight,1,0,stream,args,nullptr) &&
                  !d->sync(stream);
    void* previous=nullptr;
    return !d->pop(&previous) && ok;
}
} // namespace mydot::gpu
