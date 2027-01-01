#include "Work.h"
namespace mydot { using Image = gpu::Surface; }
#include "sampling.h"

namespace mydot {
struct Control {
    double scaleX, scaleY;
    int layerWidth, layerHeight;
};
namespace detail {
// Only analytic shapes are scheduled on CUDA.
struct CustomShape { double aspectX=1, aspectY=1, meanAlpha=0; };

inline float4& bgra(const Image& v, int x, int y) {
    auto* row = static_cast<char*>(v.data) + (long long)y*v.rowBytes;
    return reinterpret_cast<float4*>(row)[x];
}

inline Pixel pixelAt(const Image& v, int x, int y) {
    if (x<0 || y<0 || x>=v.width || y>=v.height) return {};
    const float4 c = bgra(v,x,y);
    if (!isfinite(c.w) || c.w<=0) return {};
    const float a = unit(c.w);
    return {a,c.z*a,c.y*a,c.x*a};
}
}
} // namespace mydot

#include "dot.h"

namespace mydot::gpu {
using namespace detail;
struct Item {
    double cx, cy, bound;
    float opacity;
    Color color;
    Stamp stamp;
};

inline float maskAt(const Work& job, int x, int y) {
    if (job.p.mask == Mask::None || (job.p.mask == Mask::Layer && !job.selectedMask)) return 1;
    const Image& v = job.p.mask == Mask::Layer ? job.mask : job.source;
    const float a = pixelAt(v,x-v.originX,y-v.originY).a;
    return job.p.invertMask ? 1-a : a;
}

// One block per tile. The first lanes prepare one stamp per candidate.
// All pixels composite the same list in stable grid order, without atomics.
extern "C" __global__ void mydotRender(Work job) {
    __shared__ Item items[blockWidth*blockHeight];
    const Params& p = job.p;
    const int bx = blockIdx.x*blockWidth, by = blockIdx.y*blockHeight;
    const double dx = (job.dst.originX+bx+blockWidth*0.5)/job.scaleX-p.centerX;
    const double dy = (job.dst.originY+by+blockHeight*0.5)/job.scaleY-p.centerY;
    Basis grid;
    grid.c = job.gridC;
    grid.s = job.gridS;
    const double u = grid.c*dx+grid.s*dy, v = grid.c*dy-grid.s*dx;
    const auto left = ceil((u-job.extentX)/p.spacingX);
    const auto top = ceil((v-job.extentY)/p.spacingY);
    const int cols = int(floor((u+job.extentX)/p.spacingX)-left+1);
    const int rows = int(floor((v+job.extentY)/p.spacingY)-top+1);
    const int lane = threadIdx.y*blockWidth+threadIdx.x;
    const int count = rows*cols; // bounded by the host before scheduling
    if (lane<count) {
        const long long i = (long long)left+lane%cols, j = (long long)top+lane/cols;
        const Random rng(i,j,p.seed);
        const Control ctl{job.scaleX,job.scaleY,job.layerWidth,job.layerHeight};
        const SpatialField field{p.effector,job.map};
        const auto dot = place(p,ctl,job.source,grid,field,rng,i,j);
        auto& item = items[lane];
        item.opacity = 0;
        if (dot.r>0 && dot.opacity>0) {
            const auto style = shade(p,rng,dot);
            item.cx = dot.cx;
            item.cy = dot.cy;
            const double scale = fmin(ctl.scaleX,ctl.scaleY);
            const double radius = p.shape==Shape::Circle || p.shape==Shape::Star
                                ? dot.r : dot.r*1.414213562373096;
            item.bound = fmax(radius+0.5/scale,1.414213562373096/scale);
            item.opacity = dot.opacity;
            item.color = style.color;
            item.stamp = Stamp(p,CustomShape{},dot.r,style.angle,ctl);
        }
    }
    __syncthreads();

    const int x = bx+threadIdx.x, y = by+threadIdx.y;
    if (x>=job.dst.width || y>=job.dst.height) return;
    const int ox = job.dst.originX+x, oy = job.dst.originY+y;
    Pixel d{};
    for (int k=0; k<count; ++k) {
        const auto& s = items[k];
        if (s.opacity<=0) continue;
        const double px=(ox+0.5-s.cx)/job.scaleX, py=(oy+0.5-s.cy)/job.scaleY;
        if (fabs(px)>s.bound || fabs(py)>s.bound) continue;
        const float a = s.opacity*s.stamp.coverage(px,py);
        if (a>0) over(d,s.color,a);
    }
    d = composite(d,maskAt(job,ox,oy),p);
    bgra(job.dst,x,y) = d.a>0 ? make_float4(d.b/d.a,d.g/d.a,d.r/d.a,d.a)
                              : make_float4(0,0,0,0);
}
} // namespace mydot::gpu
