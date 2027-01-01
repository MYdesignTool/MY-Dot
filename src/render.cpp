#include "stamp.h"

#include <array>
#include <new>

namespace mydot {
namespace {
using namespace detail;

constexpr int tileW = 128, tileH = 64;
constexpr std::int64_t cellBudget = 32'000'000, pixelBudget = 512'000'000;

bool valid(const Params& p, const Control& ctl) {
    if (p.shape < Shape::Circle || p.shape > Shape::Custom ||
        p.rotation < Rotation::Default || p.rotation > Rotation::Fixed ||
        p.mask < Mask::Default || p.mask > Mask::Layer ||
        p.sizeMode < SizeMode::Fixed || p.sizeMode > SizeMode::Alpha ||
        p.size < 0 || p.spacingX <= 0 || p.spacingY <= 0 ||
        !(ctl.scaleX >= 1e-9 && ctl.scaleX <= 1) ||
        !(ctl.scaleY >= 1e-9 && ctl.scaleY <= 1)) return false;
    // Keep derived extents finite even for malformed expression values.
    for (double v : {p.roundness,p.size,p.angle,p.opacity,p.spacingX,p.spacingY,
                     p.centerX,p.centerY,p.gridAngle,p.randomSize,p.randomAngle,
                     p.randomOpacity,p.randomX,p.randomY,p.randomHue,p.randomSat,p.randomValue})
        if (!std::isfinite(v) || std::abs(v) > 1e12) return false;
    for (float v : {p.color.r,p.color.g,p.color.b,p.background.r,p.background.g,p.background.b})
        if (!std::isfinite(v)) return false;
    const auto& e = p.effector;
    if (e.enabled && (!std::isfinite(e.diameter) || e.diameter < 0)) return false;
    if (e.active()) {
        if (e.field < Field::Map || e.field > Field::LinearMirror) return false;
        for (double v : {e.x,e.y,e.diameter,e.angle,e.falloff,e.size,e.opacity,
                         e.rotation,e.hue,e.saturation,e.value})
            if (!std::isfinite(v) || std::abs(v) > 1e12) return false;
    }
    return true;
}

// Stateless random lanes. Changing a control never advances another lane's
// sequence, and clipping a tile never renumbers the signed grid coordinates.
enum class Lane { X = 1, Y, Size, Angle, Opacity, Hue, Saturation, Value };
std::uint64_t mix(std::uint64_t x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

struct Random {
    std::uint64_t key;
    Random(std::int64_t i, std::int64_t j, std::int32_t seed)
        : key(mix(mix(std::uint64_t(i)) ^ std::uint64_t(j)) ^ std::uint32_t(seed)) {}

    double offset(Lane lane, double amplitude) const {
        if (!amplitude) return 0;
        const auto bits = mix(key + std::uint64_t(lane)*0x9e3779b97f4a7c15ULL);
        return amplitude*(double(bits >> 11)*(1./4503599627370496.)-1.);
    }
};

Color shiftHSV(Color color, double hue, double saturation, double value) {
    if (!hue && !saturation && !value) return color;
    const double r = unit(color.r), g = unit(color.g), b = unit(color.b);
    const double peak = std::max({r,g,b}), range = peak-std::min({r,g,b});
    double h = 0;
    if (range > 0) {
        if (r == peak) h = (g-b)/range;
        else if (g == peak) h = 2+(b-r)/range;
        else h = 4+(r-g)/range;
    }
    h += hue/60;
    h -= 6*std::floor(h/6);
    const double sat = std::clamp((peak > 0 ? range/peak : 0)+saturation,0.,1.);
    const double val = std::clamp(peak+value,0.,1.);
    auto channel = [&](double k) {
        k += h;
        if (k >= 6) k -= 6;
        return float(val*(1-sat*std::clamp(std::min(k,4-k),0.,1.)));
    };
    return {channel(5),channel(3),channel(1)};
}

double direction(const Params& p, double dx, double dy, const Random& rng) {
    if (p.shape == Shape::Circle) return 0;
    double angle = p.angle + rng.offset(Lane::Angle,p.randomAngle);
    if (p.rotation == Rotation::Fixed) return angle;
    if (p.rotation == Rotation::TowardCenter && (dx || dy))
        return angle + 90 + std::atan2(-dy,-dx)*(180/pi);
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
        if (std::fmod(angle,90.) == 0) {
            b.c = std::round(b.c);
            b.s = std::round(b.s);
        }
        return b;
    }

    double fade(double t) const {
        if (t >= 1) return 0;
        const double f = std::clamp(e.falloff,0.,1.);
        if (f == 0) return 1;
        const double u = std::clamp((1-t)/f,0.,1.);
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
            const double t = 2*std::hypot(dx,dy)/e.diameter;
            return fade(e.field == Field::Radial ? t : std::abs(2*t-1));
        }
        const double d = 2*(dx*axis.c+dy*axis.s)/e.diameter;
        return fade(e.field == Field::Linear ? (d+1)*0.5 : std::abs(d));
    }
};

struct Tile {
    int x, y, width, height;
};

struct Span {
    std::int64_t first, count;

    bool set(double center, double extent, double pitch) {
        const double a = std::ceil((center-extent)/pitch);
        const double b = std::floor((center+extent)/pitch);
        // Stay in the range where consecutive integer IDs are exact doubles.
        constexpr double maxId = 4503599627370495.;
        if (a < -maxId || b > maxId || b-a >= double(cellBudget)) return false;
        first = std::int64_t(a);
        count = std::int64_t(b)-first+1;
        return true;
    }
};

struct Renderer {
    const Params& p;
    const Inputs& in;
    const Output& out;
    const Control& ctl;
    Basis grid{p.gridAngle};
    SpatialField field{p.effector,in.map};
    double scale = std::min(ctl.scaleX,ctl.scaleY);
    CustomShape custom;
    std::array<Pixel,tileW*tileH> buffer;
    std::int64_t cellsLeft = cellBudget, pixelsLeft = pixelBudget;
    bool draw = p.size > 0 && (p.opacity > 0 || p.randomOpacity != 0 ||
                               (field.active && p.effector.opacity > 0));

    Renderer(const Params& params, const Inputs& inputs, const Output& output,
             const Control& control) : p(params), in(inputs), out(output), ctl(control) {}

    // Circles and stars fit their circumcircle. The remaining shapes must
    // include the corners of a rotated square, as well as the AA footprint.
    double reach(double r) const {
        constexpr double sqrt2 = 1.414213562373096;
        const auto extent = p.shape == Shape::Circle || p.shape == Shape::Star ? r : r*sqrt2;
        return std::max(extent + 0.5/scale, sqrt2/scale);
    }

    Status drawDot(const Tile& t, std::int64_t i, std::int64_t j) {
        const Random rng(i,j,p.seed);
        const double u = i*p.spacingX + rng.offset(Lane::X,p.randomX);
        const double v = j*p.spacingY + rng.offset(Lane::Y,p.randomY);
        const double dx = grid.c*u-grid.s*v, dy = grid.s*u+grid.c*v;
        const double fullX = p.centerX+dx, fullY = p.centerY+dy;
        const double cx = fullX*ctl.scaleX, cy = fullY*ctl.scaleY;
        double r = p.size*0.5*(1+rng.offset(Lane::Size,p.randomSize));
        if (p.sizeMode != SizeMode::Fixed) {
            const auto source = sample(in.source,cx,cy);
            const double value = p.sizeMode == SizeMode::Alpha ? source.a : luminance(source);
            r *= p.invertSample ? 1-value : value;
        }
        const auto& e = p.effector;
        const double w = field.weight(fullX,fullY,ctl);
        float opacity = unit(float(p.opacity+rng.offset(Lane::Opacity,p.randomOpacity)));
        if (w > 0) {
            r *= std::max(0.,1+w*e.size);
            opacity = unit(float(opacity+w*e.opacity));
        }
        if (r <= 0 || opacity <= 0) return Status::Ok;

        const double bound = reach(r);
        const double localX = cx-out.originX-t.x-0.5, localY = cy-out.originY-t.y-0.5;
        const int x0 = int(std::ceil(std::clamp(localX-bound*ctl.scaleX,0.,double(t.width))));
        const int x1 = int(std::ceil(std::clamp(localX+bound*ctl.scaleX,0.,double(t.width))));
        const int y0 = int(std::ceil(std::clamp(localY-bound*ctl.scaleY,0.,double(t.height))));
        const int y1 = int(std::ceil(std::clamp(localY+bound*ctl.scaleY,0.,double(t.height))));
        if (x0 >= x1 || y0 >= y1) return Status::Ok;
        pixelsLeft -= (x1-x0)*(y1-y0);
        if (pixelsLeft < 0) return Status::LimitExceeded;

        double angle = direction(p,dx,dy,rng);
        auto color = shiftHSV(p.color,rng.offset(Lane::Hue,p.randomHue),
                              rng.offset(Lane::Saturation,p.randomSat),rng.offset(Lane::Value,p.randomValue));
        if (w > 0) {
            angle += w*e.rotation;
            color = shiftHSV(color,w*e.hue,w*e.saturation,w*e.value);
        }
        const Stamp stamp(p,custom,r,angle,ctl);
        for (int y = y0; y < y1; ++y) {
            // Always derive sample coordinates from the absolute pixel index,
            // never an increment from the clipped edge of the tile.
            const double py = (double(out.originY)+t.y+y+0.5-cy)/ctl.scaleY;
            for (int x = x0; x < x1; ++x) {
                const double px = (double(out.originX)+t.x+x+0.5-cx)/ctl.scaleX;
                const float a = opacity*stamp.coverage(px,py);
                if (!a) continue;
                Pixel& dst = buffer[y*tileW+x];
                dst = {a+dst.a*(1-a), color.r*a+dst.r*(1-a),
                       color.g*a+dst.g*(1-a), color.b*a+dst.b*(1-a)};
            }
        }
        return Status::Ok;
    }

    Status drawTile(const Tile& t) {
        // Inverse-rotate the tile bounds into grid space. The expansion is
        // independent of the actual sampled diameter, displacement and angle.
        const double hw = t.width*0.5/ctl.scaleX, hh = t.height*0.5/ctl.scaleY;
        const double dx = (double(out.originX)+t.x)/ctl.scaleX+hw-p.centerX;
        const double dy = (double(out.originY)+t.y)/ctl.scaleY+hh-p.centerY;
        // Include enlarged dots whose centers are outside the tile. Shrink
        // effects cannot reduce this bound because weights may be zero.
        const double growth = field.active ? 1+std::max(0.,p.effector.size) : 1;
        const double extra = reach(0.5*p.size*(1+std::abs(p.randomSize))*growth);
        const double c = std::abs(grid.c), s = std::abs(grid.s);
        Span cols{}, rows{};
        if (!cols.set(grid.c*dx+grid.s*dy, c*hw+s*hh+extra+std::abs(p.randomX), p.spacingX) ||
            !rows.set(grid.c*dy-grid.s*dx, s*hw+c*hh+extra+std::abs(p.randomY), p.spacingY))
            return Status::LimitExceeded;
        if (cols.count <= 0 || rows.count <= 0) return Status::Ok;
        cellsLeft -= rows.count*cols.count;
        if (cellsLeft < 0) return Status::LimitExceeded;
        int interval = 0;
        for (auto j = rows.first; j < rows.first+rows.count; ++j) {
            for (auto i = cols.first; i < cols.first+cols.count; ++i) {
                if (++interval == 256) {
                    if (cancelled(ctl)) return Status::Cancelled;
                    interval = 0;
                }
                const Status status = drawDot(t,i,j);
                if (status != Status::Ok) return status;
            }
        }
        return Status::Ok;
    }

    float maskAt(int x, int y) const {
        if (p.mask == Mask::None) return 1;
        const Image& mask = p.mask == Mask::Default ? in.source : in.mask;
        if (p.mask == Mask::Layer && (!mask.width || !mask.height)) return 1;
        const auto i = std::int64_t(out.originX)+x-mask.originX;
        const auto j = std::int64_t(out.originY)+y-mask.originY;
        const float a = i >= 0 && i < mask.width && j >= 0 && j < mask.height ?
                        alphaAt(mask,int(i),int(j)) : 0;
        return p.invertMask ? 1-a : a;
    }

    void finish(const Tile& t) const {
        for (int y = 0; y < t.height; ++y) {
            for (int x = 0; x < t.width; ++x) {
                Pixel d = buffer[y*tileW+x];
                // Mask the composite once so overlaps cannot amplify the mask.
                if (d.a && p.mask != Mask::None) {
                    const float m = maskAt(t.x+x,t.y+y);
                    d = {d.a*m,d.r*m,d.g*m,d.b*m};
                }
                if (!p.transparent) {
                    const float b = 1-d.a;
                    d = {1,d.r+b*p.background.r,d.g+b*p.background.g,d.b+b*p.background.b};
                }
                write(out,t.x+x,t.y+y,d);
            }
        }
    }

    Status run() {
        if (draw && p.shape == Shape::Custom) {
            const Status status = custom.prepare(in.custom,ctl);
            if (status != Status::Ok) return status;
            draw = !custom.levels.empty();
        }
        for (int y = 0; y < out.height; y += tileH) {
            for (int x = 0; x < out.width; x += tileW) {
                if (cancelled(ctl)) return Status::Cancelled;
                const Tile t{x,y,std::min(tileW,out.width-x),std::min(tileH,out.height-y)};
                std::fill_n(buffer.begin(),t.height*tileW,Pixel{});
                if (draw) {
                    const Status status = drawTile(t);
                    if (status != Status::Ok) return status;
                }
                finish(t);
            }
        }
        return Status::Ok;
    }
};

} // namespace

Status render(const Params& p, const Inputs& in, const Output& out, const Control& ctl) {
    if (!valid(p,ctl)) return Status::InvalidInput;
    for (auto status : {detail::validate(out),detail::validate(in.source),
                        detail::validate(in.custom),detail::validate(in.mask)})
        if (status != Status::Ok) return status;
    if (p.effector.active() && p.effector.field == Field::Map) {
        const auto status = detail::validate(in.map);
        if (status != Status::Ok) return status;
    }
    if (!out.width || !out.height) return Status::Ok;
    if (detail::cancelled(ctl)) return Status::Cancelled;
    try {
        return Renderer(p,in,out,ctl).run();
    } catch (const std::bad_alloc&) {
        return Status::LimitExceeded;
    }
}

} // namespace mydot
