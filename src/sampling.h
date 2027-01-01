#pragma once
#include "mydot/params.h"

// The same sampling and compositing math runs on CPU and with NVRTC.
// NVRTC has device intrinsics but does not require a host standard library.
#ifndef __CUDACC_RTC__
#include "mydot/render.h"
#include <algorithm>
#include <cmath>
#endif

namespace mydot::detail {
#ifdef __CUDACC_RTC__
namespace math {
using ::atan2; using ::copysign; using ::cos; using ::floor; using ::fmod;
using ::hypot; using ::isfinite; using ::round; using ::sin; using ::sqrt;
inline double abs(double x) { return fabs(x); }
inline double min(double a, double b) { return fmin(a,b); }
inline double max(double a, double b) { return fmax(a,b); }
template<class T> inline T clamp(T x, T lo, T hi) { return x<lo ? lo : x>hi ? hi : x; }
}
#else
namespace math = std;
#endif

struct Pixel { float a, r, g, b; };
inline float unit(float x) { return math::clamp(x, 0.f, 1.f); }

inline float lerp(float x, float y, float t) { return x + (y-x)*t; }

inline Pixel lerp(Pixel x, Pixel y, float t) {
    return {lerp(x.a,y.a,t),lerp(x.r,y.r,t),lerp(x.g,y.g,t),lerp(x.b,y.b,t)};
}

// Interpolate premultiplied samples before unpremultiplying for luminance.
inline Pixel pixelAt(const Image& v, int x, int y);
inline Pixel sample(const Image& v, double x, double y) {
    x -= v.originX + 0.5;
    y -= v.originY + 0.5;
    if (x <= -1 || y <= -1 || x >= v.width || y >= v.height) return {};
    const int ix = int(math::floor(x)), iy = int(math::floor(y));
    const float u = float(x-ix), w = float(y-iy);
    return lerp(lerp(pixelAt(v,ix,iy), pixelAt(v,ix+1,iy), u),
                lerp(pixelAt(v,ix,iy+1), pixelAt(v,ix+1,iy+1), u), w);
}

inline double luminance(Pixel p) {
    if (p.a <= 0) return 0;
    const double luma = (0.2126*p.r + 0.7152*p.g + 0.0722*p.b) / p.a;
    return math::isfinite(luma) ? math::clamp(luma, 0., 1.) : 0.;
}

inline void over(Pixel& dst, Color color, float a) {
    dst = {a+dst.a*(1-a), color.r*a+dst.r*(1-a), color.g*a+dst.g*(1-a), color.b*a+dst.b*(1-a)};
}

inline Pixel composite(Pixel d, float mask, const Params& p, const Image& source, int x, int y) {
    d = {d.a*mask,d.r*mask,d.g*mask,d.b*mask};
    // Only the dots are masked. The original can itself be translucent,
    // cropped or HDR. Composite in premultiplied space exactly once.
    if (p.onOriginal && d.a < 1) {
        const auto base = pixelAt(source,x-source.originX,y-source.originY);
        const float b = 1-d.a;
        d = {d.a+b*base.a,d.r+b*base.r,d.g+b*base.g,d.b+b*base.b};
    }
    return d;
}

} // namespace mydot::detail
