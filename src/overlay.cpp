#include "mydot/overlay.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace mydot::overlay {
namespace {

static_assert(std::is_trivially_copyable_v<Drag> && sizeof(Drag) <= 32);
constexpr double pi = 3.14159265358979323846;
constexpr double hitRadius = 8, minSeparation = 18, angleGap = 26;

Point operator+(Point a, Point b) { return {a.x+b.x,a.y+b.y}; }
Point operator-(Point a, Point b) { return {a.x-b.x,a.y-b.y}; }
Point operator*(Point a, double k) { return {a.x*k,a.y*k}; }
double dot(Point a, Point b) { return a.x*b.x + a.y*b.y; }
double length(Point a) { return std::hypot(a.x,a.y); }
bool finite(Point a) { return std::isfinite(a.x) && std::isfinite(a.y); }
Point normal(Point a) { return {-a.y,a.x}; }
Point direction(double degrees) {
    const auto a = std::remainder(degrees,360.) * (pi/180);
    return {std::cos(a),std::sin(a)};
}
double degrees(Point a) { return std::atan2(a.y,a.x) * (180/pi); }
bool linear(Field f) { return f == Field::Linear || f == Field::LinearMirror; }
bool valid(const Effector& e) {
    return e.enabled && e.field >= Field::Map && e.field <= Field::LinearMirror &&
           finite({e.x,e.y}) && std::isfinite(e.diameter) && e.diameter >= 0 &&
           (!linear(e.field) || std::isfinite(e.angle));
}

bool project(const View& view, Point layer, Point& p) {
    return finite(layer) && view.toView && view.toView(view.context,layer,p) && finite(p);
}
bool unproject(const View& view, Point screen, Point& p) {
    return finite(screen) && view.toLayer && view.toLayer(view.context,screen,p) && finite(p);
}

// A one-pixel baseline may round to zero at low zoom. Use a longer baseline
// and try the opposite direction at the host's fixed-point limits.
bool projectedAxis(const View& view, Point c, Point center, Point axis, Point& result) {
    for (double step : {64.,-64.,1.,-1.}) {
        Point end;
        if (!project(view,c+axis*step,end)) continue;
        result = (end-center)*(1/step);
        if (finite(result) && length(result) > 1e-8) return true;
    }
    return false;
}

// Sample in layer space so that the guide follows nonuniform transforms.
// Use a multiple of four segments to include all four cardinal points.
void ring(Geometry& g, const View& view, Point center, Guide kind, double r, double scale) {
    if (r <= 0) return;
    const int n = 4 * int(std::clamp(std::ceil(std::sqrt(r*scale)), 12., 256.));
    Line line{kind,{}};
    line.points.reserve(n+1);
    for (int i = 0; i < n; ++i) {
        Point p;
        if (!project(view,center+direction(i*360./n)*r,p)) return;
        line.points.push_back(p);
    }
    line.points.push_back(line.points.front());
    g.lines.push_back(std::move(line));
}

// Clip a draggable mirror axis to the layer. If the center is at or beyond
// the boundary, retain a short grab area on either side of its knob.
void mirrorAxis(Geometry& g, const View& view, Point c, Point axis, double width, double height,
                double viewScale) {
    double first = -std::hypot(width,height), last = -first;
    auto clip = [&](double pos, double slope, double extent) {
        if (std::abs(slope) < 1e-12) return;
        const double a = -pos/slope, b = (extent-pos)/slope;
        first = std::max(first,std::min(a,b));
        last = std::min(last,std::max(a,b));
    };
    clip(c.x,axis.x,width);
    clip(c.y,axis.y,height);
    const double margin = 24/viewScale;
    Point a, b;
    if (project(view,c+axis*std::min(first,-margin),a) &&
        project(view,c+axis*std::max(last,margin),b))
        g.lines.push_back({Guide::Axis,{a,b}});
}

} // namespace

Geometry build(const Effector& e, const View& view, double width, double height, Rect map) {
    if (!valid(e) || !finite({width,height}) || width <= 0 || height <= 0) return {};
    const Point c{e.x,e.y};
    const Point axis = linear(e.field) ? direction(e.angle) : Point{1,0};
    Point center, a, b, inverse;
    if (!project(view,c,center) || !unproject(view,center,inverse) ||
        !projectedAxis(view,c,center,axis,a) || !projectedAxis(view,c,center,normal(axis),b)) return {};
    const double sx = length(a), sy = length(b);
    if (std::abs(dot(normal(a),b)) <= 1e-8*sx*sy) return {};

    Geometry g;
    g.knobs.push_back({Handle::Center,center});
    if (e.field == Field::Map) {
        if (e.diameter > 0 && map.left < map.right && map.top < map.bottom) {
            Point tl, tr, br, bl;
            if (project(view,{map.left,map.top},tl) && project(view,{map.right,map.top},tr) &&
                project(view,{map.right,map.bottom},br) && project(view,{map.left,map.bottom},bl))
                g.lines.push_back({Guide::Map,{tl,tr,br,bl,tl}});
        }
        return g;
    }

    const double r = e.diameter*0.5;
    const Point forward = a*(1/sx);
    // Keep the actual boundary at its true radius. Pull only the grip away
    // from the center when the field is tiny or the view is zoomed out.
    const auto grip = [&](Handle kind, double sign) {
        Point p;
        if (!project(view,c+axis*(sign*r),p)) return;
        if (length(p-center) < minSeparation) {
            const Point displaced = center+forward*(sign*minSeparation);
            g.lines.push_back({Guide::Range,{p,displaced}});
            p = displaced;
        }
        g.knobs.push_back({kind,p});
    };
    if (!linear(e.field)) {
        ring(g,view,c,Guide::Range,r,std::max(sx,sy));
        if (e.field == Field::RadialMirror)
            ring(g,view,c,Guide::Peak,r*0.5,std::max(sx,sy));
        grip(Handle::Positive,1);
        return g;
    }

    Point negative, positive;
    if (project(view,c-axis*r,negative) && project(view,c+axis*r,positive)) {
        g.lines.push_back({Guide::Range,{negative,positive}});
        if (e.field == Field::LinearMirror)
            mirrorAxis(g,view,c,normal(axis),width,height,sy);
        grip(Handle::Negative,-1);
        grip(Handle::Positive,1);
        const auto end = g.knobs.back().point;
        const Point tip = end+forward*angleGap;
        const Point wing = normal(forward)*4;
        g.lines.push_back({Guide::Direction,{end,tip}});
        g.lines.push_back({Guide::Direction,{tip-forward*9+wing,tip,tip-forward*9-wing}});
        g.knobs.push_back({Handle::Angle,tip});
    }
    return g;
}

Handle hit(const Geometry& g, Point mouse) {
    if (!finite(mouse)) return Handle::None;
    for (const auto& k : g.knobs)
        if (length(mouse-k.point) <= hitRadius) return k.kind;
    for (const auto& l : g.lines) {
        if (l.kind != Guide::Axis || l.points.size() < 2) continue;
        const Point a = l.points.front(), v = l.points.back()-a;
        const double vv = dot(v,v);
        if (vv <= 0) continue;
        const double t = std::clamp(dot(mouse-a,v)/vv,0.,1.);
        if (length(mouse-(a+v*t)) <= 5) return Handle::Center;
    }
    return Handle::None;
}

bool begin(const Effector& e, const View& view, const Geometry& g, Point mouse, Drag& d) {
    d = {};
    const Handle h = hit(g,mouse);
    Point start;
    if (!valid(e) || h == Handle::None || !unproject(view,mouse,start)) return false;
    const Point c{e.x,e.y};
    if (h == Handle::Angle) {
        const auto knob = std::find_if(g.knobs.begin(),g.knobs.end(),
            [](const Knob& k) { return k.kind == Handle::Angle; });
        Point tip;
        if (knob == g.knobs.end() || !unproject(view,knob->point,tip) || length(tip-c) < 1e-8)
            return false;
        d = {h,e.field,start-tip,e.angle-degrees(tip-c)};
    } else if (h == Handle::Center) {
        d = {h,e.field,start-c,0};
    } else {
        d = {h,e.field,start,e.diameter*0.5};
    }
    return true;
}

bool drag(const Drag& d, const View& view, Point mouse, Effector& e) {
    Point p;
    if (!valid(e) || d.field != e.field || !unproject(view,mouse,p)) return false;
    const Point delta = p-d.offset;
    if (!finite(delta) || !std::isfinite(d.value)) return false;
    switch (d.handle) {
    case Handle::Center:
        if (delta.x == e.x && delta.y == e.y) return false;
        e.x = delta.x;
        e.y = delta.y;
        return true;
    case Handle::Positive:
    case Handle::Negative: {
        if (e.field == Field::Map) return false;
        // Endpoints slide only along the gradient direction. For circles,
        // measure from the true rim, even when the grip has been displaced.
        const double sign = d.handle == Handle::Positive ? 1 : -1;
        const double r = linear(e.field) ? d.value+sign*dot(delta,direction(e.angle))
                                         : length(delta+Point{d.value,0});
        if (!std::isfinite(r)) return false;
        const double size = std::clamp(2*r,0.,60000.);
        if (size == e.diameter) return false;
        e.diameter = size;
        return true;
    }
    case Handle::Angle: {
        const Point vector = delta-Point{e.x,e.y};
        if (!linear(e.field) || length(vector) < 1e-8) return false;
        // Preserve revolutions and allow repeated crossings of atan2's branch cut.
        const double step = std::remainder(degrees(vector)+d.value-e.angle,360.);
        if (std::abs(step) < 1e-12) return false;
        e.angle += step;
        return true;
    }
    default: return false;
    }
}

} // namespace mydot::overlay
