#include "mydot/overlay.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace mydot::overlay;
using mydot::Effector;
using mydot::Field;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error( \
    std::string("line ") + std::to_string(__LINE__) + ": " #expr); } while (false)

void near(double a, double b) { CHECK(std::abs(a-b) < 1e-7); }
void near(Point a, Point b) { near(a.x,b.x); near(a.y,b.y); }

// Affine panel simulator. Layer positions remain full-resolution doubles.
struct Transform {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    bool invertible = true;
    Point operator()(double x, double y) const {
        return {a*x+b*y+tx,c*x+d*y+ty};
    }
    View view() {
        return {this,
            [](void* ctx, Point p, Point& out) {
                out = (*static_cast<Transform*>(ctx))(p.x,p.y);
                return true;
            },
            [](void* ctx, Point p, Point& out) {
                const auto& m = *static_cast<Transform*>(ctx);
                const auto det = m.a*m.d-m.b*m.c;
                if (!m.invertible || det == 0) return false;
                const double x = p.x-m.tx, y = p.y-m.ty;
                out = {(m.d*x-m.b*y)/det,(m.a*y-m.c*x)/det};
                return true;
            }};
    }
};

Effector fixture(Field field) {
    Effector e;
    e.enabled = true;
    e.field = field;
    e.x = 480;
    e.y = 270;
    e.diameter = 200;
    return e;
}
Point knob(const Geometry& g, Handle kind) {
    for (const auto& k : g.knobs) if (k.kind == kind) return k.point;
    throw std::runtime_error("missing grip");
}
const std::vector<Point>& path(const Geometry& g, Guide kind) {
    for (const auto& line : g.lines) if (line.kind == kind) return line.points;
    throw std::runtime_error("missing guide");
}

void visibility() {
    Transform t;
    auto e = fixture(Field::Linear);
    e.enabled = false;
    const auto hidden = build(e,t.view(),960,540);
    CHECK(hidden.knobs.empty() && hidden.lines.empty());
    CHECK(hit(hidden,{480,270}) == Handle::None);
    e.enabled = true;
    // The overlay must still be editable when all six influences are zero.
    CHECK(!e.active());
    const auto g = build(e,t.view(),960,540);
    CHECK(g.knobs.size() == 4);
    Drag d;
    CHECK(begin(e,t.view(),g,{606,270},d));
    e.field = Field::Radial;
    CHECK(!drag(d,t.view(),{480,396},e));
    near(e.angle,0);
    CHECK(hit(build(e,t.view(),960,540),{606,270}) == Handle::None);
    e.x = e.y = 0;
    near(knob(build(e,t.view(),960,540),Handle::Center),{0,0});
}

void rings() {
    // Zoom, pan, rotation, and distinct scales on the two axes.
    Transform t{0,-2,.5,0,600,30};
    auto e = fixture(Field::Radial);
    e.angle = 70;
    auto g = build(e,t.view(),960,540);
    CHECK(g.knobs.size() == 2 && g.lines.size() == 1);
    near(knob(g,Handle::Positive), t(580,270));
    auto& boundary = path(g,Guide::Range);
    near(boundary.front(),boundary.back());
    near(boundary[boundary.size()/4],t(480,370));
    e.field = Field::RadialMirror;
    g = build(e,t.view(),960,540);
    CHECK(g.lines.size() == 2);
    const auto& peak = path(g,Guide::Peak);
    near(peak.front(),t(530,270));
    near(peak[peak.size()/4],t(480,320));
    near(knob(g,Handle::Positive),t(580,270));
}

void linearGuides() {
    Transform t;
    auto e = fixture(Field::Linear);
    e.angle = 90;
    auto g = build(e,t.view(),960,540);
    near(knob(g,Handle::Positive),{480,370});
    near(knob(g,Handle::Negative),{480,170});
    near(knob(g,Handle::Angle),{480,396});
    CHECK(hit(g,{100,270}) == Handle::None);
    e.field = Field::LinearMirror;
    g = build(e,t.view(),960,540);
    CHECK(g.knobs.size() == 4);
    const auto& axis = path(g,Guide::Axis);
    near(axis.front(),{960,270});
    near(axis.back(),{0,270});
    CHECK(hit(g,{100,274}) == Handle::Center);
    CHECK(hit(g,{100,276}) == Handle::None);
    Drag d;
    CHECK(begin(e,t.view(),g,{100,274},d));
    CHECK(drag(d,t.view(),{112,263},e));
    near({e.x,e.y},{492,259});
}

void mapBounds() {
    Transform t{1.5,0,0,.5,-40,20};
    auto e = fixture(Field::Map);
    const Rect map{-17,35,303,215};
    auto g = build(e,t.view(),960,540,map);
    CHECK(g.knobs.size() == 1 && g.lines.size() == 1);
    const auto& border = path(g,Guide::Map);
    CHECK(border.size() == 5);
    near(border.front(),t(-17,35));
    near(border[2],t(303,215));
    near(border.front(),border.back());
    Drag d;
    CHECK(begin(e,t.view(),g,t(482,273),d));
    CHECK(drag(d,t.view(),t(490,270),e));
    near({e.x,e.y},{488,267});
    CHECK(build(e,t.view(),960,540).lines.empty());
    e.diameter = 0;
    g = build(e,t.view(),960,540,map);
    CHECK(g.lines.empty() && g.knobs.size() == 1);
}

void hitAndMove() {
    auto e = fixture(Field::Radial);
    Transform small{.125,0,0,.125};
    auto roundedView = small.view();
    roundedView.toView = [](void* ctx,Point p,Point& result) {
        const auto q = (*static_cast<Transform*>(ctx))(p.x,p.y);
        result = {std::round(q.x),std::round(q.y)};
        return true;
    };
    auto smallGeometry = build(e,roundedView,960,540);
    CHECK(hit(smallGeometry,{60,34}) == Handle::Center);
    CHECK(hit(smallGeometry,{78,34}) == Handle::Positive);
    for (const double zoom : {0.25,0.5,1.,2.,8.}) {
        Transform t{0,zoom*1.5,-zoom,0,135,440};
        const auto g = build(e,t.view(),960,540);
        const Point c = t(e.x,e.y);
        CHECK(hit(g,{c.x+8,c.y}) == Handle::Center);
        CHECK(hit(g,{c.x+8.01,c.y}) == Handle::None);
        const Point r = knob(g,Handle::Positive);
        CHECK(hit(g,{r.x+7,r.y}) == Handle::Positive);
        CHECK(hit(g,{r.x+9,r.y}) == Handle::None);
        Drag d;
        const Point start{c.x+3,c.y-4};
        CHECK(begin(e,t.view(),g,start,d));
        const auto next = t(127.125,213.017);
        auto moved = e;
        CHECK(drag(d,t.view(),{next.x+3,next.y-4},moved));
        near({moved.x,moved.y},{127.125,213.017});
        near(moved.diameter,200);
        near(moved.angle,0);
    }
}

void diameter() {
    Transform t{0,-2,.5,0,600,30};
    auto e = fixture(Field::RadialMirror);
    auto g = build(e,t.view(),960,540);
    Drag d;
    CHECK(begin(e,t.view(),g,t(584,271),d));
    CHECK(!drag(d,t.view(),t(584,271),e));
    CHECK(drag(d,t.view(),t(514,311),e));
    near(e.diameter,100); // true handle moved to (+30,+40)
    for (Field f : {Field::Linear,Field::LinearMirror}) {
        for (int sign : {-1,1}) {
            e = fixture(f);
            e.angle = 90;
            g = build(e,t.view(),960,540);
            CHECK(begin(e,t.view(),g,t(482,271+100*sign),d));
            CHECK(drag(d,t.view(),t(550,271+120.125*sign),e));
            near(e.diameter,240.25);
            CHECK(drag(d,t.view(),t(482,271-40*sign),e));
            near(e.diameter,0);
            CHECK(drag(d,t.view(),t(482,271+40000*sign),e));
            near(e.diameter,60000);
            near({e.x,e.y},{480,270});
            near(e.angle,90);
        }
    }
}

void angle() {
    Transform t{0,-2,.5,0,600,30};
    auto e = fixture(Field::LinearMirror);
    e.angle = 720;
    const auto g = build(e,t.view(),960,540);
    Drag d;
    CHECK(begin(e,t.view(),g,t(635,271),d)); // (+3,+1) grab offset in layer space
    CHECK(!drag(d,t.view(),t(483,271),e)); // undefined angle
    for (int i = 1; i <= 12; ++i) {
        const double a = i*40.123*3.14159265358979323846/180;
        CHECK(drag(d,t.view(),t(483+152*std::cos(a),271+152*std::sin(a)),e));
        near(e.angle,720+i*40.123);
        near(e.diameter,200);
        near({e.x,e.y},{480,270});
    }
}

void degenerate() {
    Transform t;
    for (Field f : {Field::Radial,Field::RadialMirror,Field::Linear,Field::LinearMirror}) {
        auto e = fixture(f);
        e.diameter = 0;
        auto g = build(e,t.view(),960,540);
        for (const auto& k : g.knobs) CHECK(hit(g,k.point) == k.kind);
        const Point grip = knob(g,Handle::Positive);
        Drag d;
        CHECK(begin(e,t.view(),g,grip,d));
        CHECK(!drag(d,t.view(),grip,e));
        CHECK(drag(d,t.view(),{grip.x+10.0625,grip.y},e));
        near(e.diameter,20.125);
        const auto unchanged = e.diameter;
        t.invertible = false;
        CHECK(!drag(d,t.view(),{grip.x+120,grip.y},e));
        near(e.diameter,unchanged);
        CHECK(build(e,t.view(),960,540).knobs.empty());
        t.invertible = true;
        CHECK(!drag(d,t.view(),{std::numeric_limits<double>::infinity(),0},e));
        e.enabled = false;
        CHECK(!drag(d,t.view(),grip,e));
    }
    Transform flat{1,2,2,4};
    auto e = fixture(Field::Radial);
    CHECK(build(e,flat.view(),960,540).knobs.empty());
    e.x = std::numeric_limits<double>::quiet_NaN();
    CHECK(build(e,t.view(),960,540).knobs.empty());
}
} // namespace

int main() {
    struct Case { const char* name; void (*check)(); };
    const Case cases[] = {
        {"T18 visibility, mode changes and layer origin",visibility},
        {"T18 radial range and mirrored peak",rings},
        {"T18/T19 linear endpoints and draggable center axis",linearGuides},
        {"T18/T19 custom map bounds and center",mapBounds},
        {"T19 view-space hit testing, transforms and grab offset",hitAndMove},
        {"T19 radius to diameter and endpoint projection",diameter},
        {"T19 continuous angle across revolutions",angle},
        {"T19 zero range, non-invertible and invalid inputs",degenerate}
    };
    int failures = 0;
    for (const auto& test : cases) {
        try {
            test.check();
            std::cout << "PASS " << test.name << '\n';
        } catch (const std::exception& err) {
            std::cerr << "FAIL " << test.name << " - " << err.what() << '\n';
            ++failures;
        }
    }
    return failures != 0;
}
