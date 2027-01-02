#include "Work.h"
namespace mydot { using Image = gpu::Surface; }
#include "sampling.h"
#include "composite8.h"

namespace mydot {
struct Control {
    double scaleX, scaleY;
    int layerWidth, layerHeight;
};
namespace detail {

inline float4& bgra(const Image& v, int x, int y) {
    auto* row = static_cast<char*>(v.data) + (long long)y*v.rowBytes;
    return reinterpret_cast<float4*>(row)[x];
}

inline Pixel pixelAt(const Image& v, int x, int y) {
    if (x<0 || y<0 || x>=v.width || y>=v.height) return {};
    float4 c = bgra(v,x,y);
    if (!isfinite(c.w) || c.w<=0) return {};
    if (v.bitDepth==8) {
        // Normalize the host's expanded byte values the same way as ARGB8
        // before interpolating at subpixel centers.
        auto decode=[](float f) { return floorf(unit(f)*255.f+.5f)/255.f; };
        c=make_float4(decode(c.x),decode(c.y),decode(c.z),decode(c.w));
    }
    const float a = unit(c.w);
    return {a,c.z*a,c.y*a,c.x*a};
}
}
} // namespace mydot

#include "Pyramid.cuh"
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

inline void finish(const Work& job,int x,int y,Pixel d) {
    const int ox=job.dst.originX+x, oy=job.dst.originY+y;
    const float mask=d.a>0 ? maskAt(job,ox,oy) : 1;
    if (job.dst.bitDepth==8 && job.p.onOriginal && job.source.data) {
        const auto& src=job.source;
        const int sx=ox-src.originX, sy=oy-src.originY;
        Pixel base{};
        if (sx>=0 && sx<src.width && sy>=0 && sy<src.height) {
            const float4 c=bgra(src,sx,sy);
            if (c.w>0) base={c.w,c.z,c.y,c.x};
        }
        // Match AE's four adjacent pixels, including partial right edges.
        // Every block width is a multiple of four. The ballot excludes the
        // clipped lanes which returned before finish().
        const int lane=(threadIdx.y*blockDim.x+threadIdx.x)&28;
        const int count=min(4,job.dst.width-(x&~3));
        const unsigned group=((1u<<count)-1u)<<lane;
        const int alpha=code8(d.a*mask);
        const bool clear=__all_sync(group,alpha==0);
        const bool opaque=__all_sync(group,alpha==255);
        const auto b=overOriginal8(d,mask,base,clear||opaque);
        bgra(job.dst,x,y)=make_float4(b.b/255.f,b.g/255.f,b.r/255.f,b.a/255.f);
        return;
    }
    d=composite(d,mask,job.p,job.source,ox,oy);
    float4 out=d.a>0 ? make_float4(d.b/d.a,d.g/d.a,d.r/d.a,d.a) : make_float4(0,0,0,0);
    if (job.dst.bitDepth==8) {
        // Match the CPU packer at half-code ties before AE converts the
        // floating-point GPU surface into the project's 8-bit channels.
        auto encode=[](float v) { return floorf(unit(v)*255.f+.5f)/255.f; };
        out=d.a<.5f/255 ? make_float4(0,0,0,0)
                       : make_float4(encode(out.x),encode(out.y),encode(out.z),encode(d.a));
    }
    bgra(job.dst,x,y)=out;
}

inline bool emptyStamp(const Work& job) {
    return job.p.shape==Shape::Custom && (!job.pyramid || !job.pyramid->count);
}

inline void fixedOutput(const Work& job,int x,int y,Pixel d) {
    if (job.cache) static_cast<Pixel*>(job.cache)[y*job.cols+x]=d;
    else finish(job,x,y,d);
}

// The mask and original stay in destination space even for a repeating stamp.
extern "C" __global__ void mydotRepeat(Work job) {
    const int x=blockIdx.x*blockDim.x+threadIdx.x, y=blockIdx.y*blockDim.y+threadIdx.y;
    if (x>=job.dst.width || y>=job.dst.height) return;
    const int k=(y%job.rows)*job.cols+x%job.cols;
    finish(job,x,y,static_cast<const Pixel*>(job.cache)[k]);
}

// No displacement or per-dot variation. Compute the footprint only once for
// the whole block, then gather just the cells that can touch each sample.
extern "C" __global__ void mydotFixed(Work job) {
    const Params& p=job.p;
    const int x=job.startX+blockIdx.x*blockDim.x+threadIdx.x;
    const int y=job.startY+blockIdx.y*blockDim.y+threadIdx.y;
    const bool inside=job.cache ? (x<job.cols && y<job.rows) : (x<job.dst.width && y<job.dst.height);
    if (job.mode==Mode::Blank || emptyStamp(job)) {
        if (inside) fixedOutput(job,x,y,{});
        return;
    }
    if (job.mode==Mode::Solid) {
        if (inside) fixedOutput(job,x,y,{1,p.color.r,p.color.g,p.color.b});
        return;
    }
    const double px=job.dst.originX+x+.5, py=job.dst.originY+y+.5;
    const double dx=px*job.invScaleX-p.centerX, dy=py*job.invScaleY-p.centerY;
    const double u=job.gridC*dx+job.gridS*dy, v=job.gridC*dy-job.gridS*dx;
    const bool nearest=job.mode==Mode::Nearest;
    const double firstX=nearest ? floor(u*job.invPitchX+.5) : ceil((u-job.extentX)/p.spacingX);
    const double firstY=nearest ? floor(v*job.invPitchY+.5) : ceil((v-job.extentY)/p.spacingY);
    if (nearest && p.shape==Shape::Circle && p.size*fmin(job.scaleX,job.scaleY)>=1.) {
        if (!inside) return;
        const double a=firstX*p.spacingX, b=firstY*p.spacingY;
        const double cx=(p.centerX+(job.gridC*a-job.gridS*b))*job.scaleX;
        const double cy=(p.centerY+(job.gridS*a+job.gridC*b))*job.scaleY;
        const double xx=(px-cx)*job.invScaleX, yy=(py-cy)*job.invScaleY;
        const double d=sqrt(xx*xx+yy*yy)-p.size*.5;
        const float alpha=unit(float(p.opacity))*unit(float(.5-d*fmin(job.scaleX,job.scaleY)));
        fixedOutput(job,x,y,{alpha,alpha*p.color.r,alpha*p.color.g,alpha*p.color.b});
        return;
    }
    __shared__ Stamp stamp;
    if (!threadIdx.x && !threadIdx.y) {
        const Control ctl{job.scaleX,job.scaleY,job.layerWidth,job.layerHeight};
        const double angle=p.shape==Shape::Circle ? 0 :
                           p.angle+(p.rotation==Rotation::Fixed ? 0 : p.gridAngle);
        stamp=Stamp(p,CustomShape(job.pyramid),p.size*.5,angle,ctl);
    }
    __syncthreads();
    if (!inside) return;
    const int cols=nearest ? 1 : int(floor((u+job.extentX)/p.spacingX)-firstX+1);
    const int rows=nearest ? 1 : int(floor((v+job.extentY)/p.spacingY)-firstY+1);
    Pixel d{};
    for (int j=0;j<rows;++j) {
        const double b=(firstY+j)*p.spacingY;
        for (int i=0;i<cols;++i) {
            const double a=(firstX+i)*p.spacingX;
            const double cx=(p.centerX+(job.gridC*a-job.gridS*b))*job.scaleX;
            const double cy=(p.centerY+(job.gridS*a+job.gridC*b))*job.scaleY;
            const float alpha=unit(float(p.opacity))*stamp.coverage((px-cx)*job.invScaleX,(py-cy)*job.invScaleY);
            if (alpha>0) over(d,p.color,alpha);
        }
    }
    fixedOutput(job,x,y,d);
}

// Both raster paths must use the same geometric support and draw order.
template<bool clip>
inline void makeItem(Item& item,const Work& job,const Control& ctl,const SpatialField& field,
                     Basis grid,long long i,long long j,int bx=0,int by=0) {
    const Params& p=job.p;
    const Random rng(i,j,p.seed);
    const auto dot=place(p,ctl,job.source,grid,field,rng,i,j);
    item.opacity=0;
    if (dot.r<=0 || dot.opacity<=0) return;
    const double scale=fmin(ctl.scaleX,ctl.scaleY);
    const double r=p.shape==Shape::Circle || p.shape==Shape::Star
                   ? dot.r : dot.r*1.414213562373096;
    const double bound=fmax(r+0.5/scale,1.414213562373096/scale);
    if (clip) {
        const double tx=dot.cx-job.dst.originX-bx-.5, ty=dot.cy-job.dst.originY-by-.5;
        if (tx+bound*ctl.scaleX<=0 || tx-bound*ctl.scaleX>=blockDim.x ||
            ty+bound*ctl.scaleY<=0 || ty-bound*ctl.scaleY>=blockDim.y) return;
    }
    const auto style=shade(p,rng,dot);
    item.cx=dot.cx; item.cy=dot.cy; item.bound=bound;
    item.color=style.color; item.opacity=dot.opacity;
    item.stamp=Stamp(p,CustomShape(job.pyramid),dot.r,style.angle,ctl);
}

inline void paint(Pixel& d,const Item& s,double ox,double oy,const Work& job) {
    if (s.opacity<=0) return;
    const double px=(ox-s.cx)*job.invScaleX, py=(oy-s.cy)*job.invScaleY;
    if (fabs(px)>s.bound || fabs(py)>s.bound) return;
    const float a=s.opacity*s.stamp.coverage(px,py);
    if (a>0) over(d,s.color,a);
}

// A dense star has no texture or rounded corners. Store only the values
// shared by its samples, keeping the same precision and row-major order.
struct StarCell {
    float cellX,cellY,bound2,opacity;
    double cx,cy,r,c,s;
    Color color;
};
static_assert(sizeof(StarCell)==starBytes,"Dense star cache layout");

extern "C" __global__ void mydotStars(Work job) {
    const int k=blockIdx.x*blockDim.x+threadIdx.x;
    if (k>=job.cols*job.rows) return;
    const auto i=(long long)job.firstX+k%job.cols;
    const auto j=(long long)job.firstY+k/job.cols;
    const auto& p=job.p;
    Basis grid;
    grid.c=job.gridC; grid.s=job.gridS;
    const Control ctl{job.scaleX,job.scaleY,job.layerWidth,job.layerHeight};
    const SpatialField field{p.effector,job.map};
    const Random rng(i,j,p.seed);
    const auto dot=place(p,ctl,job.source,grid,field,rng,i,j);
    const auto style=shade(p,rng,dot);
    const Basis b(style.angle);
    // The bound is used for rejection only. Tile-local pixel centers are
    // 0..255. Inflate by more than the float rounding of both axes and radius.
    const float bound=float(dot.r+.5/fmin(job.scaleX,job.scaleY))*1.0005f;
    static_cast<StarCell*>(job.cache)[k]={
        float(dot.cx-job.dst.originX-job.startX-.5),float(dot.cy-job.dst.originY-job.startY-.5),
        bound*bound,dot.opacity,dot.cx,dot.cy,dot.r,b.c,b.s,style.color};
}

// A conservative reject in tile-local coordinates. Fold to the closest
// star tip in float and reject only distant pixels outside the edge.
// All hits (and a guard band) still use the original double distance.
inline bool nearEdge(const StarCell& star,float tx,float ty,float scale) {
    const float c=float(star.c),s=float(star.s),r=float(star.r)*scale;
    const float x=fabsf(c*tx+s*ty)*scale, y=(s*tx-c*ty)*scale;
    float u=x,v=y;
    auto fold=[&](float sn,float cs) {
        const float projection=sn*x+cs*y;
        if (projection>v) {
            u=fabsf(cs*x-sn*y);
            v=projection;
        }
    };
    fold(.9510565163f,.3090169944f);
    fold(.5877852523f,-.8090169944f);
    v-=r;
    const float along=fminf(.726542528f*r,fmaxf(0.f,.3090169944f*u-.9510565163f*v));
    const float ax=u-.3090169944f*along, ay=v+.9510565163f*along;
    return .3090169944f*v+.9510565163f*u<=0.f || ax*ax+ay*ay<=.251f;
}

extern "C" __global__ void mydotStarPixels(Work job) {
    const int x=job.startX+blockIdx.x*blockDim.x+threadIdx.x;
    const int y=job.startY+blockIdx.y*blockDim.y+threadIdx.y;
    if (x>=job.dst.width || y>=job.dst.height) return;
    const double ox=job.dst.originX+x+.5, oy=job.dst.originY+y+.5;
    const double dx=ox*job.invScaleX-job.p.centerX, dy=oy*job.invScaleY-job.p.centerY;
    const double u=job.gridC*dx+job.gridS*dy, v=job.gridC*dy-job.gridS*dx;
    double reachX=job.reachX, reachY=job.reachY;
    // Outside a radial field even the largest affected star cannot
    // contribute beyond the field radius plus its sample support.
    const auto& e=job.p.effector;
    if (e.active() && e.size>0 && (e.field==Field::Radial || e.field==Field::RadialMirror)) {
        const double ex=ox*job.invScaleX-e.x, ey=oy*job.invScaleY-e.y;
        const double limit=e.diameter*.5+fmax(reachX,reachY)+1;
        if (ex*ex+ey*ey>limit*limit) {
            const double radius=job.p.size*.5*(1+fabs(job.p.randomSize));
            // Remove only the maximum extra radius, retaining the original
            // jitter, antialias and large-coordinate rounding margins.
            const double extra=fmax(0.,radius*e.size-1.e-6);
            reachX-=extra;
            reachY-=extra;
        }
    }
    const int left=max(0,int(ceil((u-reachX)*job.invPitchX)-job.firstX));
    const int top=max(0,int(ceil((v-reachY)*job.invPitchY)-job.firstY));
    const int right=min(job.cols-1,int(floor((u+reachX)*job.invPitchX)-job.firstX));
    const int bottom=min(job.rows-1,int(floor((v+reachY)*job.invPitchY)-job.firstY));
    const double scale=fmin(job.scaleX,job.scaleY);
    const float fx=float(x-job.startX), fy=float(y-job.startY);
    // Compact survivors in grid order before doing any double precision
    // geometry. Adjacent threads then process their first hit together.
    // compactStars bounds the full neighborhood, including rounding, to 64.
    unsigned long long hits=0;
    unsigned n=0;
    const auto* cells=static_cast<const StarCell*>(job.cache);
    for (int j=top;j<=bottom;++j) {
        const auto* row=cells+j*job.cols;
        for (int i=left;i<=right;++i) {
            const auto& star=row[i];
            const float tx=(fx-star.cellX)*float(job.invScaleX);
            const float ty=(fy-star.cellY)*float(job.invScaleY);
            if (tx*tx+ty*ty<=star.bound2 &&
                (star.r*scale>4. || nearEdge(star,tx,ty,float(scale)))) hits|=1ULL<<n;
            ++n;
        }
    }
    Pixel d{};
    const unsigned cols=right-left+1;
    while (hits) {
        const unsigned k=__ffsll(hits)-1;
        hits&=hits-1;
        const auto& star=cells[(top+k/cols)*job.cols+left+k%cols];
        const double px=(ox-star.cx)*job.invScaleX, py=(oy-star.cy)*job.invScaleY;
        const double sx=star.c*px+star.s*py, sy=star.c*py-star.s*px;
        const float a=star.opacity*unit(float(.5-starDistance(sx,sy,star.r)*scale));
        if (a>0) over(d,star.color,a);
    }
    finish(job,x,y,d);
}

// Prepare each visible grid cell once per frame, including jitter, field
// evaluation, halftone lookup, HSV conversion and rotation.
extern "C" __global__ void mydotCells(Work job) {
    const int k=blockIdx.x*blockDim.x+threadIdx.x;
    if (k>=job.cols*job.rows || emptyStamp(job)) return;
    Basis grid;
    grid.c=job.gridC; grid.s=job.gridS;
    const Control ctl{job.scaleX,job.scaleY,job.layerWidth,job.layerHeight};
    const SpatialField field{job.p.effector,job.map};
    makeItem<false>(static_cast<Item*>(job.cache)[k],job,ctl,field,grid,
                    (long long)job.firstX+k%job.cols,(long long)job.firstY+k/job.cols);
}

extern "C" __global__ void mydotCached(Work job) {
    const int x=blockIdx.x*blockDim.x+threadIdx.x, y=blockIdx.y*blockDim.y+threadIdx.y;
    if (x>=job.dst.width || y>=job.dst.height) return;
    if (emptyStamp(job)) { finish(job,x,y,{}); return; }
    const double ox=job.dst.originX+x+.5, oy=job.dst.originY+y+.5;
    const double dx=ox*job.invScaleX-job.p.centerX, dy=oy*job.invScaleY-job.p.centerY;
    const double u=job.gridC*dx+job.gridS*dy, v=job.gridC*dy-job.gridS*dx;
    const int left=max(0,int(ceil((u-job.reachX)*job.invPitchX)-job.firstX));
    const int top=max(0,int(ceil((v-job.reachY)*job.invPitchY)-job.firstY));
    const int right=min(job.cols-1,int(floor((u+job.reachX)*job.invPitchX)-job.firstX));
    const int bottom=min(job.rows-1,int(floor((v+job.reachY)*job.invPitchY)-job.firstY));
    Pixel d{};
    for (int j=top;j<=bottom;++j) {
        const auto* row=static_cast<const Item*>(job.cache)+j*job.cols;
        for (int i=left;i<=right;++i) paint(d,row[i],ox,oy,job);
    }
    finish(job,x,y,d);
}

// Rasterize in bounded, row-major batches. All lanes, including those beyond
// a clipped edge, participate in each barrier until the tile is finished.
extern "C" __global__ void mydotRender(Work job) {
    extern __shared__ Item items[];
    const Params& p=job.p;
    const int bx=job.startX+blockIdx.x*blockDim.x, by=job.startY+blockIdx.y*blockDim.y;
    const int x=bx+threadIdx.x, y=by+threadIdx.y;
    const bool inside=x<job.dst.width && y<job.dst.height;
    if (emptyStamp(job)) {
        if (inside) finish(job,x,y,{});
        return;
    }
    const double dx=(job.dst.originX+bx+blockDim.x*.5)*job.invScaleX-p.centerX;
    const double dy=(job.dst.originY+by+blockDim.y*.5)*job.invScaleY-p.centerY;
    Basis grid;
    grid.c=job.gridC;
    grid.s=job.gridS;
    const double u=grid.c*dx+grid.s*dy, v=grid.c*dy-grid.s*dx;
    const double left=ceil((u-job.extentX)/p.spacingX);
    const double top=ceil((v-job.extentY)/p.spacingY);
    const int cols=int(floor((u+job.extentX)/p.spacingX)-left+1);
    const int rows=int(floor((v+job.extentY)/p.spacingY)-top+1);
    const int lane=threadIdx.y*blockDim.x+threadIdx.x;
    const int lanes=blockDim.x*blockDim.y;
    const int count=rows*cols;
    const Control ctl{job.scaleX,job.scaleY,job.layerWidth,job.layerHeight};
    const SpatialField field{p.effector,job.map};
    const double ox=job.dst.originX+x+.5, oy=job.dst.originY+y+.5;
    Pixel d{};
    for (int start=0;start<count;start+=lanes) {
        const int n=min(lanes,count-start);
        if (lane<n) {
            const long long i=(long long)left+(start+lane)%cols;
            const long long j=(long long)top+(start+lane)/cols;
            makeItem<true>(items[lane],job,ctl,field,grid,i,j,bx,by);
        }
        __syncthreads();
        if (inside) for (int k=0;k<n;++k) paint(d,items[k],ox,oy,job);
        if (start+lanes<count) __syncthreads();
    }
    if (inside) finish(job,x,y,d);
}

static_assert(sizeof(Item)<=itemBytes,"Update host shared memory size");
} // namespace mydot::gpu
