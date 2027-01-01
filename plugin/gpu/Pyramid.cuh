#pragma once
#include "alpha_math.h"

namespace mydot::detail {
struct Plane {
    gpu::Level data;
    int width, height;
    explicit Plane(gpu::Level v) : data(v), width(v.width), height(v.height) {}
    inline float get(int x, int y) const {
        const float a=data.alpha[(long long)y*data.stride+x*data.step];
        return isfinite(a) ? unit(a) : 0;
    }
};

struct CustomSampler {
    const gpu::Level* fine;
    float blend;

    float operator()(double u, double v) const {
        if (blend>=1) return samplePlane(Plane(fine[1]),u,v);
        const float a=samplePlane(Plane(*fine),u,v);
        return blend<=0 ? a : lerp(a,samplePlane(Plane(fine[1]),u,v),blend);
    }
};

struct CustomShape {
    const gpu::Pyramid* pyramid;
    double aspectX, aspectY, meanAlpha;
    explicit CustomShape(const gpu::Pyramid* m)
        : pyramid(m), aspectX(m ? m->aspectX : 1), aspectY(m ? m->aspectY : 1),
          meanAlpha(m ? m->meanAlpha : 0) {}

    CustomSampler sampler(double size) const {
        const auto* fine=pyramid->levels;
        for (int i=1; i<pyramid->count; ++i, ++fine) {
            const int next=max(fine[1].width,fine[1].height);
            if (size>=next) {
                const int extent=max(fine->width,fine->height);
                return {fine,float((extent-size)/(extent-next))};
            }
        }
        return {fine,0};
    }
};
} // namespace mydot::detail

namespace mydot::gpu {
using namespace detail;
inline Bounds merge(Bounds a, Bounds b) {
    return {min(a.left,b.left),min(a.top,b.top),max(a.right,b.right),max(a.bottom,b.bottom),
            a.mass+b.mass};
}

// A fixed reduction tree keeps fractional alpha accumulation repeatable under MFR.
inline void reduce(Bounds value, Bounds* result) {
    __shared__ Bounds lanes[256];
    const int lane=threadIdx.x;
    lanes[lane]=value;
    for (int size=128; size; size/=2) {
        __syncthreads();
        if (lane<size) lanes[lane]=merge(lanes[lane],lanes[lane+size]);
    }
    if (!lane) *result=lanes[0];
}

extern "C" __global__ void alphaBounds(Work job) {
    const auto& img=job.custom;
    Bounds b{img.width,img.height,0,0,0};
    for (int pos=blockIdx.x*256+threadIdx.x; pos<img.width*img.height;
         pos+=gridDim.x*256) {
        const int y=pos/img.width, x=pos-y*img.width;
        const float a=bgra(img,x,y).w;
        if (isfinite(a) && a>0) b=merge(b,{x,y,x+1,y+1,double(unit(a))});
    }
    reduce(b,&job.pyramid->partial[blockIdx.x]);
}

extern "C" __global__ void alphaLayout(Work job, int blocks) {
    auto& m=*job.pyramid;
    const auto& img=job.custom;
    Bounds b{img.width,img.height,0,0,0};
    for (int i=threadIdx.x;i<blocks;i+=256) b=merge(b,m.partial[i]);
    __syncthreads();
    reduce(b,m.partial);
    if (threadIdx.x!=0) return;
    b=m.partial[0];
    int w=b.right-b.left,h=b.bottom-b.top;
    m.count=0;
    if (w<=0 || h<=0) return;
    const double width=w/job.scaleX, height=h/job.scaleY;
    m.aspectX=width/fmax(width,height);
    m.aspectY=height/fmax(width,height);
    m.meanAlpha=b.mass/(w*h);
    m.levels[m.count++]={&bgra(img,b.left,b.top).w,w,h,img.rowBytes/4,4};
    float* tail=reinterpret_cast<float*>(&m+1);
    while ((w>1 || h>1) && m.count<maxLevels) {
        const int stride=max(2,(max(w,h)+1023)/1024);
        w=(w+stride-1)/stride;
        h=(h+stride-1)/stride;
        m.levels[m.count++]={tail,w,h,w,1};
        tail+=w*h;
    }
}

// All levels use the same area filter as the CPU, including odd source extents.
extern "C" __global__ void alphaScale(Pyramid* pyramid, int index) {
    if (index>=pyramid->count) return;
    const int x=blockIdx.x*blockDim.x+threadIdx.x, y=blockIdx.y*blockDim.y+threadIdx.y;
    const auto& dst=pyramid->levels[index];
    if (x>=dst.width || y>=dst.height) return;
    const Plane src(pyramid->levels[index-1]);
    const double norm=double(dst.width*dst.height)/(src.width*src.height);
    const Footprint rows(y,src.height,dst.height), cols(x,src.width,dst.width);
    const_cast<float*>(dst.alpha)[y*dst.stride+x]=areaSample(src,rows,cols,norm);
}
} // namespace mydot::gpu
