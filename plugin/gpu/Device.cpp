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
    void *fixed=nullptr, *bounds=nullptr, *layout=nullptr, *down=nullptr;
    void *stars=nullptr, *starPixels=nullptr;
    void *makeCells=nullptr, *rasterCells=nullptr, *repeat=nullptr;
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

    bool native=false;
    const void* imageForDevice() {
        int (*getDevice)(int*);
        int (*attribute)(int*,int,int);
        int device=0,major=0,minor=0;
        constexpr int capabilityMajor=75, capabilityMinor=76;
        if (!bind(getDevice,"cuCtxGetDevice") || !bind(attribute,"cuDeviceGetAttribute") ||
            getDevice(&device) || attribute(&major,capabilityMajor,device) ||
            attribute(&minor,capabilityMinor,device)) return nullptr;
        return nativeImage(major*10+minor);
    }

    bool open(void* ctx,bool portableOnly) {
        if (!driver || !ctx || !bind(init,"cuInit") || !bind(push,"cuCtxPushCurrent_v2") ||
            !bind(pop,"cuCtxPopCurrent_v2") || !bind(load,"cuModuleLoadData") ||
            !bind(unload,"cuModuleUnload") || !bind(function,"cuModuleGetFunction") ||
            !bind(launch,"cuLaunchKernel") || !bind(sync,"cuStreamSynchronize") ||
            init(0) || push(ctx)) return false;
        context = ctx;
        const auto* image=portableOnly ? nullptr : imageForDevice();
        native=image && !load(&module,image);
        const bool ready = (native || !load(&module,mydotPTX)) && !function(&kernel,module,"mydotRender") &&
            !function(&fixed,module,"mydotFixed") && !function(&bounds,module,"alphaBounds") &&
            !function(&layout,module,"alphaLayout") && !function(&down,module,"alphaScale") &&
            !function(&makeCells,module,"mydotCells") && !function(&rasterCells,module,"mydotCached") &&
            !function(&stars,module,"mydotStars") && !function(&starPixels,module,"mydotStarPixels") &&
            !function(&repeat,module,"mydotRepeat");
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

void* create(void* context,bool portableOnly) {
    auto device = std::make_unique<Device>();
    return device->open(context,portableOnly) ? device.release() : nullptr;
}

bool usesNativeCode(const void* device) { return device && static_cast<const Device*>(device)->native; }

void dispose(void* device) { delete static_cast<Device*>(device); }

#ifdef MYDOT_QA
// Only diagnostic runs drain prior host work before timing this frame.
bool waitForInputs(const void* device, void* context, void* stream) {
    const auto* d=static_cast<const Device*>(device);
    if (!d || d->context!=context || d->push(context)) return false;
    const int error=d->sync(stream);
    void* previous=nullptr;
    return !d->pop(&previous) && !error;
}
#endif

bool prepare(Work& w, const Params& p, double sx, double sy, int width, int height) {
    w={};
    if (!validParams(p,{sx,sy}) || width<=0 || height<=0 ||
        double(width)*height*sx*sy>128000000.) return false;
    w.p=p;
    w.layerWidth=width; w.layerHeight=height;
    w.scaleX=sx; w.scaleY=sy;
    w.invScaleX=1/sx; w.invScaleY=1/sy;
    w.invPitchX=1/p.spacingX; w.invPitchY=1/p.spacingY;
    w.tileW=blockWidth; w.tileH=blockHeight;
    w.maxCandidates=1;
    const bool field=p.effector.active();
    if (p.size==0 || (p.opacity<=0 && !p.randomOpacity && !(field && p.effector.opacity>0))) {
        w.mode=Mode::Blank;
        return true;
    }
    const bool uniform=!field && p.sizeMode==SizeMode::Fixed && !p.randomSize &&
        !p.randomOpacity && !p.randomX && !p.randomY && !p.randomHue &&
        !p.randomSat && !p.randomValue &&
        (p.shape==Shape::Circle || (!p.randomAngle && p.rotation!=Rotation::TowardCenter));
    w.mode=uniform ? Mode::Fixed : Mode::General;
    const double scale=std::min(sx,sy);
    // When even the farthest cell corner is fully inside an opaque circle,
    // every pixel is the same tint, including all the overlapping circles.
    if (uniform && p.shape==Shape::Circle && p.opacity>=1 &&
        p.size>std::hypot(p.spacingX,p.spacingY)+1/scale+1e-6) {
        w.mode=Mode::Solid;
        return true;
    }

    constexpr double pi=3.14159265358979323846;
    w.gridC=std::cos(p.gridAngle*(pi/180));
    w.gridS=std::sin(p.gridAngle*(pi/180));
    const double gain=field ? 1+std::max(0.,p.effector.size) : 1;
    const double r=p.size*.5*(1+std::abs(p.randomSize))*gain;
    const double radius=p.shape==Shape::Circle || p.shape==Shape::Star ? r : r*1.414213562373096;
    const double reach=std::max(radius+.5/scale,1.414213562373096/scale);
    const double c=std::abs(w.gridC), s=std::abs(w.gridS);
    // Inflate the cached footprint to cover rounding of reciprocal pitch.
    const double margin=(std::abs(p.centerX)+std::abs(p.centerY)+width+height+reach)*1.e-14;
    w.reachX=reach+std::abs(p.randomX)+margin;
    w.reachY=reach+std::abs(p.randomY)+margin;
    auto estimate=[&]() {
        const double hw=uniform ? 0 : w.tileW*.5/sx;
        const double hh=uniform ? 0 : w.tileH*.5/sy;
        w.extentX=c*hw+s*hh+reach+std::abs(p.randomX);
        w.extentY=s*hw+c*hh+reach+std::abs(p.randomY);
        return (std::floor(2*w.extentX/p.spacingX)+2)*(std::floor(2*w.extentY/p.spacingY)+2);
    };
    if (!uniform && estimate()>64) {
        w.tileW=8; w.tileH=4;
    }
    const double candidates=estimate();
    const double range=std::abs(p.centerX)+std::abs(p.centerY)+width+height+w.extentX+w.extentY;
    // Avoid an unbounded inner loop even when expressions provide pathological
    // dimensions. The normal software safety limits still apply to rejected work.
    if (candidates>262144 || range/std::min(p.spacingX,p.spacingY)>=1.e12) return false;
    // With disjoint support, one nearest center is sufficient. The margin
    // protects the rounding boundary for large, translated grids.
    if (uniform && 2*reach+range*1e-14<std::min(p.spacingX,p.spacingY)) {
        w.mode=Mode::Nearest;
        w.maxCandidates=1;
    } else w.maxCandidates=int(candidates);
    return true;
}

// The cropped dimensions are not known on the CPU. Bound each mip by the
// untrimmed half-size, clamped to 1024 on its longest side at the first step.
template<class F> static void mipExtents(const Surface& input,F visit) {
    int w=input.width,h=input.height;
    for (int i=1;i<maxLevels && (w>1 || h>1);++i) {
        w=std::min(1024,(w+1)/2);
        h=std::min(1024,(h+1)/2);
        visit(i,w,h);
    }
}

std::size_t scratchBytes(const Surface& custom) {
    if (!custom.data || custom.width<=0 || custom.height<=0) return 0;
    std::size_t bytes=sizeof(Pyramid);
    mipExtents(custom,[&](int,int w,int h){ bytes+=sizeof(float)*w*h; });
    return bytes;
}

// A uniform axis-aligned grid repeats after an exact integer number of
// pixels. Require an exact match to the rational pitch (including 0.1).
// Never round an animated value to a nearby repeating grid.
static int period(double pitch,double scale,double center) {
    if (scale!=1 && scale!=.5 && scale!=.25 && scale!=.125) return 0;
    if (std::abs(center)>65536) return 0;
    const double size=pitch*scale;
    for (int dots=1; dots<=256 && size*dots<=256; ++dots) {
        const double pixels=std::round(size*dots);
        if (pixels>=1 && size==pixels/dots) return int(pixels);
    }
    return 0;
}

// Above one device pixel in diameter the point-splat terms vanish.
// Bound the per-pixel loop separately from the larger shared tile footprint.
static bool compactStars(const Work& w) {
    const auto& p=w.p;
    if (p.shape!=Shape::Star || w.maxCandidates<=64 || p.sizeMode!=SizeMode::Fixed) return false;
    const double gain=p.effector.active() ? 1+std::min(0.,p.effector.size) : 1;
    if (gain<=0 || std::abs(p.randomSize)>=1 || p.size*(1-std::abs(p.randomSize))*gain*std::min(w.scaleX,w.scaleY)<1.000001) return false;
    return (std::floor(2*w.reachX/p.spacingX)+2)*(std::floor(2*w.reachY/p.spacingY)+2)<=64;
}

// Each launch gathers just the grid cells overlapping this output tile.
// The same allocation is reused in stream order, including the final crop.
static std::size_t cellBounds(Work& w,int x,int y,int width,int height,int cellSize) {
    const double hw=width*.5/w.scaleX, hh=height*.5/w.scaleY;
    const double dx=(w.dst.originX+double(x))/w.scaleX+hw-w.p.centerX;
    const double dy=(w.dst.originY+double(y))/w.scaleY+hh-w.p.centerY;
    const double rx=std::abs(w.gridC)*hw+std::abs(w.gridS)*hh+w.reachX;
    const double ry=std::abs(w.gridS)*hw+std::abs(w.gridC)*hh+w.reachY;
    const double cols=std::ceil(2*rx/w.p.spacingX)+3;
    const double rows=std::ceil(2*ry/w.p.spacingY)+3;
    if (cols*rows*cellSize>cacheLimit) return 0;
    w.firstX=std::floor((w.gridC*dx+w.gridS*dy-rx)/w.p.spacingX)-1;
    w.firstY=std::floor((w.gridC*dy-w.gridS*dx-ry)/w.p.spacingY)-1;
    w.cols=int(cols);
    w.rows=int(rows);
    return std::size_t(w.cols)*w.rows*cellSize;
}

// Rotated grids can need more cells than an unrotated tile. Keep the
// per-frame ceiling even when the compact rejection data would exceed it.
static std::size_t starStorage(Work& w,int& side) {
    for (side=starTile;side>=64;side/=2) {
        const auto bytes=cellBounds(w,0,0,std::min(side,w.dst.width),
                                   std::min(side,w.dst.height),starBytes);
        if (bytes) return bytes;
    }
    return 0;
}

// A per-frame buffer stores either one period of unmasked ink, or the
// shaded cells shared between tiles. Both paths have a bounded-memory
// alternative if the host cannot grant the optional allocation.
std::size_t cacheBytes(Work& w) {
    w.cache=nullptr;
    const double pixels=double(w.dst.width)*w.dst.height;
    if (pixels<8192 || w.dst.height>65535*8) return 0;
    if ((w.mode==Mode::Nearest || w.mode==Mode::Fixed) && !w.p.gridAngle) {
        w.cols=period(w.p.spacingX,w.scaleX,w.p.centerX);
        w.rows=period(w.p.spacingY,w.scaleY,w.p.centerY);
        const int area=w.cols*w.rows;
        if (area<=0 || area*16>pixels || w.cols>w.dst.width || w.rows>w.dst.height) return 0;
        return area*4*sizeof(float);
    }
    if (w.mode!=Mode::General) return 0;
    const bool stars=compactStars(w);
    if (!stars && w.maxCandidates>64) return 0;
    int side;
    if (stars) return starStorage(w,side);
    return cellBounds(w,0,0,w.dst.width,w.dst.height,itemBytes);
}

static Result dispatch(const Device& d, void* stream, Work& w, Cancel cancel, void* user) {
    auto run=[&](void* f,int gx,int gy,int bx,int by,void** args,unsigned shared=0) {
        return !d.launch(f,gx,gy,1,bx,by,1,shared,stream,args,nullptr);
    };
    if (w.p.shape==Shape::Custom && w.mode!=Mode::Blank) {
        const auto& v=w.custom;
        if (!v.data || !v.width || !v.height) w.mode=Mode::Blank;
        else {
            if (!w.pyramid || v.width<=0 || v.height<=0 || v.width>128000000/v.height)
                return Result::Failed;
            int groups=std::min(maxReductions,(v.width*v.height+255)/256);
            void* args[]={&w,&groups};
            if (!run(d.bounds,groups,1,256,1,args) || !run(d.layout,1,1,256,1,args))
                return Result::Failed;
            bool ok=true;
            mipExtents(v,[&](int level,int width,int height) {
                void* mipArgs[]={&w.pyramid,&level};
                if (ok) ok=run(d.down,(width+15)/16,(height+15)/16,16,16,mipArgs);
            });
            if (!ok) return Result::Failed;
        }
    }
    if (w.cache && w.mode==Mode::General) {
        void* args[]={&w};
        if (compactStars(w)) {
            int side, batches=0;
            if (!starStorage(w,side)) return Result::Failed;
            for (int y=0;y<w.dst.height;y+=side) for (int x=0;x<w.dst.width;x+=side) {
                if (batches++==4) {
                    if (d.sync(stream)) return Result::Failed;
                    if (cancel && cancel(user)) return Result::Cancelled;
                    batches=1;
                }
                const int cols=std::min(side,w.dst.width-x), rows=std::min(side,w.dst.height-y);
                w.startX=x; w.startY=y;
                if (!cellBounds(w,x,y,cols,rows,starBytes) ||
                    !run(d.stars,(w.cols*w.rows+127)/128,1,128,1,args) ||
                    !run(d.starPixels,(cols+15)/16,(rows+7)/8,16,8,args)) return Result::Failed;
            }
            return Result::Ok;
        }
        if (!run(d.makeCells,(w.cols*w.rows+127)/128,1,128,1,args) ||
            !run(d.rasterCells,(w.dst.width+15)/16,(w.dst.height+7)/8,16,8,args))
            return Result::Failed;
        return Result::Ok;
    }
    const bool periodic=w.cache && (w.mode==Mode::Fixed || w.mode==Mode::Nearest);
    if (!periodic) w.cache=nullptr;
    const int bw=w.tileW, bh=w.tileH;
    const int nx=((periodic ? w.cols : w.dst.width)+bw-1)/bw;
    const int ny=((periodic ? w.rows : w.dst.height)+bh-1)/bh;
    const bool general=w.mode==Mode::General;
    // Split expensive requests into watchdog-safe launches. No partial sum or
    // scratch surface is shared across launches, and every output pixel has
    // exactly one owner. Check the AE abort flag between expensive slices.
    const int budget=general ? 32000000 : 16000000;
    const int blocks=std::max(1,budget/(bw*bh*w.maxCandidates));
    const int gx=std::min(nx,blocks), gy=std::min(65535,std::max(1,blocks/gx));
    for (int by=0;by<ny;by+=gy) {
        for (int bx=0;bx<nx;bx+=gx) {
            w.startX=bx*bw; w.startY=by*bh;
            void* args[]={&w};
            if (!run(general ? d.kernel : d.fixed,std::min(nx-bx,gx),std::min(ny-by,gy),
                     bw,bh,args,general ? bw*bh*itemBytes : 0)) return Result::Failed;
            if (by+gy<ny || bx+gx<nx) {
                if (d.sync(stream)) return Result::Failed;
                if (cancel && cancel(user)) return Result::Cancelled;
            }
        }
    }
    if (periodic) {
        void* args[]={&w};
        if (!run(d.repeat,(w.dst.width+15)/16,(w.dst.height+7)/8,16,8,args))
            return Result::Failed;
    }
    return Result::Ok;
}

Result render(const void* device, void* context, void* stream, Work w, Cancel cancel, void* user) {
    const auto* d=static_cast<const Device*>(device);
    if (cancel && cancel(user)) return Result::Cancelled;
    if (!d || !w.dst.data || w.dst.width<=0 || w.dst.height<=0 || !w.maxCandidates ||
        !w.tileW || !w.tileH || d->context!=context || d->push(context)) return Result::Failed;
    const auto result=dispatch(*d,stream,w,cancel,user);
    // Also drain on failed/cancelled setup before AE releases any scratch.
    const int error=d->sync(stream);
    void* previous=nullptr;
    return d->pop(&previous) || error ? Result::Failed : result;
}
} // namespace mydot::gpu
