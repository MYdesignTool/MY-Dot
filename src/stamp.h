#pragma once

#ifndef __CUDACC_RTC__
#include "custom.h"
#endif

namespace mydot::detail {

constexpr double pi = 3.14159265358979323846;

struct Basis {
    double c, s;
    Basis() = default;
    explicit Basis(double degrees) :
        c(math::cos(degrees*(pi/180))), s(math::sin(degrees*(pi/180))) {}
};

// Distances are signed, negative inside, measured in full-resolution pixels.
inline double boxDistance(double x, double y, double w, double h) {
    const double dx = math::abs(x)-w, dy = math::abs(y)-h;
    if (dx <= 0 || dy <= 0) return math::max(dx,dy);
    return math::sqrt(dx*dx+dy*dy);
}

inline double starDistance(double x, double y, double r) {
    // Select the nearest of the five tips by projection and fold its
    // 72-degree sector about the tip. Only one edge segment remains.
    x = math::abs(x);
    y = -y;
    double u = x, v = y;
    auto fold = [&](double s, double c) {
        const double projection = s*x+c*y;
        if (projection > v) {
            u = math::abs(c*x-s*y);
            v = projection;
        }
    };
    fold(0.951056516295154, 0.309016994374947);
    fold(0.587785252292473,-0.809016994374947);
    // Unit tangent from the tip to the inner corner of a regular pentagram.
    constexpr double tx = 0.309016994374947, ty = -0.951056516295154;
    v -= r;
    const double along = math::clamp(tx*u+ty*v, 0., 0.726542528005361*r);
    const double du = u-along*tx, dv = v-along*ty;
    return math::copysign(math::sqrt(du*du+dv*dv),tx*v-ty*u);
}

struct Stamp {
    Shape shape;
    double radius, corner, scale;
    Basis basis;
    double halfWidth, halfHeight;
    double scaleX, scaleY;
    float pointBlend, pointArea;
#ifndef __CUDACC_RTC__
    CustomSampler texture{};
#endif

    Stamp() = default;
    Stamp(const Params& p, const CustomShape& custom, double r, double angle, const Control& ctl)
        : shape(p.shape), radius(r), corner(math::clamp(p.roundness,0.,1.)*r),
          scale(math::min(ctl.scaleX,ctl.scaleY)), basis(angle),
          halfWidth(r*custom.aspectX), halfHeight(r*custom.aspectY),
          scaleX(ctl.scaleX), scaleY(ctl.scaleY),
          pointBlend(unit(float(2-4*r*math::max(scaleX,scaleY)))), pointArea(0) {
        if (pointBlend > 0) {
            double fraction = 1;
            switch (shape) {
                case Shape::Circle: fraction = pi/4; break;
                case Shape::Rectangle: break;
                case Shape::Rounded: fraction -= (1-pi/4)*((corner/r)*(corner/r)); break;
                case Shape::Cross: fraction = 5./9; break;
                case Shape::Star: fraction = 0.280642485362241; break;
                case Shape::Custom: fraction = custom.meanAlpha; break;
            }
            pointArea = float(4*halfWidth*halfHeight*scaleX*scaleY*fraction);
        }
#ifndef __CUDACC_RTC__
        if (shape == Shape::Custom) texture = custom.sampler(2*r*scale);
#endif
    }

    float coverage(double dx, double dy) const {
        // A tiny dot between sample centers must not disappear. In the
        // point limit the tent sums to one for every subpixel translation.
        float point = 0;
        if (pointBlend > 0) {
            point = pointArea*unit(float(1-math::abs(dx)*scaleX))*unit(float(1-math::abs(dy)*scaleY));
            if (pointBlend == 1) return point;
        }
        const double x = basis.c*dx + basis.s*dy;
        const double y = basis.c*dy - basis.s*dx;
        double d = 0;
        switch (shape) {
            case Shape::Circle: d = math::sqrt(dx*dx+dy*dy)-radius; break;
            case Shape::Rectangle:
            case Shape::Custom:
                d = boxDistance(x,y,halfWidth,halfHeight);
                break;
            case Shape::Rounded:
                d = boxDistance(x,y,radius-corner,radius-corner)-corner;
                break;
            case Shape::Cross:
                d = math::min(boxDistance(x,y,radius,radius/3),
                             boxDistance(x,y,radius/3,radius));
                break;
            case Shape::Star: d = starDistance(x,y,radius); break;
        }
        // A one-pixel reconstruction ramp, with area attenuation as either
        // dimension becomes subpixel. Fully uncovered samples touch no RGB.
        float a = unit(float(0.5-d*scale));
        if (a == 0) return point*pointBlend;
        a *= unit(float(2*halfWidth*scale))*unit(float(2*halfHeight*scale));
#ifndef __CUDACC_RTC__
        if (shape == Shape::Custom)
            a *= texture(0.5+x/(2*halfWidth),0.5+y/(2*halfHeight));
#endif
        return lerp(a,point,pointBlend);
    }
};

} // namespace mydot::detail
