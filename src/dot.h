#pragma once
#include "stamp.h"

namespace mydot::detail {
using U64 = unsigned long long;

// Stateless random lanes. Changing a control never advances another lane's
// sequence, and clipping a tile never renumbers the signed grid coordinates.
enum class Lane { X = 1, Y, Size, Angle, Opacity, Hue, Saturation, Value };
inline U64 mix(U64 x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

struct Random {
    U64 key;
    Random(long long i, long long j, int seed)
        : key(mix(mix(U64(i)) ^ U64(j)) ^ unsigned(seed)) {}

    double offset(Lane lane, double amplitude) const {
        if (!amplitude) return 0;
        const auto bits = mix(key + U64(lane)*0x9e3779b97f4a7c15ULL);
        return amplitude*(double(bits >> 11)*(1./4503599627370496.)-1.);
    }
};

inline Color shiftHSV(Color color, double hue, double saturation, double value) {
    if (!hue && !saturation && !value) return color;
    const double r = unit(color.r), g = unit(color.g), b = unit(color.b);
    const double peak = math::max(math::max(r,g),b), range = peak-math::min(math::min(r,g),b);
    double h = 0;
    if (range > 0) {
        if (r == peak) h = (g-b)/range;
        else if (g == peak) h = 2+(b-r)/range;
        else h = 4+(r-g)/range;
    }
    h += hue/60;
    h -= 6*math::floor(h/6);
    const double sat = math::clamp((peak > 0 ? range/peak : 0)+saturation,0.,1.);
    const double val = math::clamp(peak+value,0.,1.);
    auto channel = [&](double k) {
        k += h;
        if (k >= 6) k -= 6;
        return float(val*(1-sat*math::clamp(math::min(k,4-k),0.,1.)));
    };
    return {channel(5),channel(3),channel(1)};
}

inline double direction(const Params& p, double dx, double dy, const Random& rng) {
    if (p.shape == Shape::Circle) return 0;
    double angle = p.angle + rng.offset(Lane::Angle,p.randomAngle);
    if (p.rotation == Rotation::Fixed) return angle;
    if (p.rotation == Rotation::TowardCenter && (dx || dy))
        return angle + 90 + math::atan2(-dy,-dx)*(180/pi);
    return angle + p.gridAngle;
}

// Evaluate once at the displaced dot center, never at individual output
// pixels. Procedural fields live in full-resolution layer coordinates.
struct SpatialField {
    const Effector& e;
    const Image& map;
    bool active = e.active() && (e.field != Field::Map || (map.width && map.height));
    Basis axis = fieldAxis(active ? e.angle : 0);

    static Basis fieldAxis(double angle) {
        Basis b(angle);
        // At a hard edge even the tiny residual cosine of 90 degrees can
        // flip the weight. Preserve all non-cardinal animation values.
        if (math::fmod(angle,90.) == 0) {
            b.c = math::round(b.c);
            b.s = math::round(b.s);
        }
        return b;
    }

    double fade(double t) const {
        if (t >= 1) return 0;
        const double f = math::clamp(e.falloff,0.,1.);
        if (f == 0) return 1;
        const double u = math::clamp((1-t)/f,0.,1.);
        return u*u*(3-2*u);
    }

    double weight(double x, double y, const Control& ctl) const {
        if (!active) return 0;
        if (e.field == Field::Map) {
            const Pixel texel = sample(map, (x-e.mapOffsetX(ctl.layerWidth))*ctl.scaleX,
                                            (y-e.mapOffsetY(ctl.layerHeight))*ctl.scaleY);
            return luminance(texel)*texel.a;
        }
        const double dx = x-e.x, dy = y-e.y;
        if (e.field == Field::Radial || e.field == Field::RadialMirror) {
            const double t = 2*math::hypot(dx,dy)/e.diameter;
            return fade(e.field == Field::Radial ? t : math::abs(2*t-1));
        }
        const double d = 2*(dx*axis.c+dy*axis.s)/e.diameter;
        return fade(e.field == Field::Linear ? (d+1)*0.5 : math::abs(d));
    }
};

struct Dot {
    double cx, cy, dx, dy, r, weight;
    float opacity;
};

inline Dot place(const Params& p, const Control& ctl, const Image& input, Basis grid,
                 const SpatialField& field, const Random& rng, long long i, long long j) {
    const double u = i*p.spacingX + rng.offset(Lane::X,p.randomX);
    const double v = j*p.spacingY + rng.offset(Lane::Y,p.randomY);
    const double dx = grid.c*u-grid.s*v, dy = grid.s*u+grid.c*v;
    const double fullX = p.centerX+dx, fullY = p.centerY+dy;
    const double cx = fullX*ctl.scaleX, cy = fullY*ctl.scaleY;
    double r = p.size*0.5*(1+rng.offset(Lane::Size,p.randomSize));
    if (p.sizeMode != SizeMode::Fixed) {
        const auto source = sample(input,cx,cy);
        const double value = p.sizeMode == SizeMode::Alpha ? source.a : luminance(source);
        r *= p.invertSample ? 1-value : value;
    }
    const auto& e = p.effector;
    const double w = field.weight(fullX,fullY,ctl);
    float opacity = unit(float(p.opacity+rng.offset(Lane::Opacity,p.randomOpacity)));
    if (w > 0) {
        r *= math::max(0.,1+w*e.size);
        opacity = unit(float(opacity+w*e.opacity));
    }
    return {cx,cy,dx,dy,r,w,opacity};
}

struct Style { double angle; Color color; };

inline Style shade(const Params& p, const Random& rng, const Dot& dot) {
    const double w = dot.weight;
    const auto& e = p.effector;
    double angle = direction(p,dot.dx,dot.dy,rng);
    auto color = shiftHSV(p.color,rng.offset(Lane::Hue,p.randomHue),
                          rng.offset(Lane::Saturation,p.randomSat),rng.offset(Lane::Value,p.randomValue));
    if (w > 0) {
        angle += w*e.rotation;
        color = shiftHSV(color,w*e.hue,w*e.saturation,w*e.value);
    }
    return {angle,color};
}

} // namespace mydot::detail
