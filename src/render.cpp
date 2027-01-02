#include "dot.h"
#include "periodic8.h"

#include <array>
#include <new>
#include <numeric>

namespace mydot {
bool validParams(const Params& p, const Control& ctl) {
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
    for (float v : {p.color.r,p.color.g,p.color.b})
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

namespace {
using namespace detail;
constexpr int tileW = 128, tileH = 64;
constexpr std::int64_t cellBudget = 32'000'000, pixelBudget = 512'000'000;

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
        const auto dot = place(p,ctl,in.source,grid,field,rng,i,j);
        const double r = dot.r, cx = dot.cx, cy = dot.cy;
        const float opacity = dot.opacity;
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

        const auto style = shade(p,rng,dot);
        const Stamp stamp(p,custom,r,style.angle,ctl);
        for (int y = y0; y < y1; ++y) {
            // Always derive sample coordinates from the absolute pixel index,
            // never an increment from the clipped edge of the tile.
            const double py = (double(out.originY)+t.y+y+0.5-cy)/ctl.scaleY;
            for (int x = x0; x < x1; ++x) {
                const double px = (double(out.originX)+t.x+x+0.5-cx)/ctl.scaleX;
                const float a = opacity*stamp.coverage(px,py);
                if (!a) continue;
                over(buffer[y*tileW+x],style.color,a);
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

    void finish8(const Tile& t) const {
        for (int y=0;y<t.height;++y) {
            for (int x=0;x<t.width;x+=4) {
                const int count=std::min(4,t.width-x);
                const auto* dots=&buffer[y*tileW+x];
                float masks[4]{};
                bool clear=true, opaque=true;
                for (int lane=0;lane<count;++lane) {
                    masks[lane]=dots[lane].a ? maskAt(t.x+x+lane,t.y+y) : 1;
                    const int alpha=code8(dots[lane].a*masks[lane]);
                    clear &= alpha==0;
                    opaque &= alpha==255;
                }
                for (int lane=0;lane<count;++lane) {
                    const int dx=t.x+x+lane, dy=t.y+y;
                    const auto base=loadPixel(in.source,out.originX+dx-in.source.originX,
                                                        out.originY+dy-in.source.originY);
                    store(out,dx,dy,overOriginal8(dots[lane],masks[lane],base,clear||opaque));
                }
            }
        }
    }

    void finish(const Tile& t) const {
        if (p.onOriginal && out.depth==Depth::U8 && out.alphaMode==AlphaMode::Straight &&
            in.source.alphaMode==AlphaMode::Straight) return finish8(t);
        for (int y = 0; y < t.height; ++y) {
            for (int x = 0; x < t.width; ++x) {
                Pixel d = buffer[y*tileW+x];
                // Mask the composite once so overlaps cannot amplify the mask.
                const float m = d.a ? maskAt(t.x+x,t.y+y) : 1;
                const int ox=out.originX+t.x+x, oy=out.originY+t.y+y;
                write(out,t.x+x,t.y+y,composite(d,m,p,in.source,ox,oy));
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

Status renderPeriodic8(Params p,const Image& source,const Output& dst,const Control& ctl,int sx,int sy) {
    static_assert(sizeof(Bytes8)==4);
    const int cols=int(p.spacingX*ctl.scaleX), rows=int(p.spacingY*ctl.scaleY);
    const int stride=std::lcm(cols,4);
    std::vector<Bytes8> pattern(stride*rows);
    std::vector<Pixel> raw(stride*rows);
    const bool useMask=p.mask==Mask::Default;
    const Output tile{pattern.data(),cols,rows,stride*4,Depth::U8,dst.originX,dst.originY,AlphaMode::Straight};
    p.onOriginal=false;
    p.mask=Mask::None;
    const Inputs empty{};
    Renderer renderer(p,empty,tile,ctl);
    for (int y=0;y<rows;y+=tileH) {
        const Tile t{0,y,cols,std::min(tileH,rows-y)};
        std::fill_n(renderer.buffer.begin(),t.height*tileW,Pixel{});
        if (renderer.draw) {
            const auto status=renderer.drawTile(t);
            if (status!=Status::Ok) return status;
        }
        renderer.finish(t);
        for (int k=0;k<t.height;++k) {
            auto* row=pattern.data()+(y+k)*stride;
            auto* dots=raw.data()+(y+k)*stride;
            std::copy_n(renderer.buffer.data()+k*tileW,cols,dots);
            for (int x=cols;x<stride;x+=cols) {
                std::copy_n(row,cols,row+x);
                std::copy_n(dots,cols,dots+x);
            }
        }
    }
    // Bound per-frame scratch on large pitches. Fully opaque inputs use
    // the SIMD path and need no lookup table.
    std::vector<InkByAlpha> tables;
    if (useMask && stride*rows<=2048) {
        tables.resize(stride*rows);
        for (int i=0;i<stride*rows;++i) {
            const auto d=raw[i];
            if (!d.a) continue;
            for (int a=1;a<256;++a) {
                const float m=a/255.f;
                const float opacity=d.a*m;
                const auto fg=code8(opacity);
                if (fg) tables[i][a]={fg,code8(d.r*m/opacity),code8(d.g*m/opacity),code8(d.b*m/opacity)};
            }
        }
    }
    constexpr int chunk=32;
    auto stripe=[&](int index) {
        const int end=std::min(dst.height,(index+1)*chunk);
        for (int y=index*chunk;y<end;++y) {
            const auto* base=static_cast<const char*>(source.data)+(sy+y)*source.rowBytes+4*sx;
            auto* out=static_cast<char*>(dst.data)+y*dst.rowBytes;
            compositeRow8(base,out,dst.width,pattern.data()+(y%rows)*stride,stride,
                          raw.data()+(y%rows)*stride,useMask,
                          tables.empty() ? nullptr : tables.data()+(y%rows)*stride);
        }
    };
    const int count=(dst.height+chunk-1)/chunk;
    if (ctl.parallel && count>1) {
        ctl.parallel(ctl.context,count,[](void* ptr,int i) { (*static_cast<decltype(stripe)*>(ptr))(i); },&stripe);
    } else for (int i=0;i<count;++i) {
        if (cancelled(ctl)) return Status::Cancelled;
        stripe(i);
    }
    return Status::Ok;
}

} // namespace

bool periodicOriginal8(const Params& p,double sx,double sy) {
    auto exact=[](double pitch,double scale) {
        const double pixels=pitch*scale;
        return (scale==1 || scale==.5 || scale==.25 || scale==.125) &&
               pixels>=1 && pixels<=128 && pixels==std::floor(pixels);
    };
    return p.onOriginal && (p.mask==Mask::None || (p.mask==Mask::Default && !p.invertMask)) && !p.effector.active() &&
           p.sizeMode==SizeMode::Fixed && p.shape!=Shape::Custom &&
           (p.shape==Shape::Circle || (!p.randomAngle && p.rotation!=Rotation::TowardCenter)) &&
           !p.gridAngle && !p.randomSize && !p.randomOpacity && !p.randomX &&
           !p.randomY && !p.randomHue && !p.randomSat && !p.randomValue &&
           p.size<=4*std::min(p.spacingX,p.spacingY) &&
           std::abs(p.centerX)<=65536 && std::abs(p.centerY)<=65536 &&
           exact(p.spacingX,sx) && exact(p.spacingY,sy);
}

Status render(const Params& p, const Inputs& in, const Output& out, const Control& ctl) {
    if (!validParams(p,ctl)) return Status::InvalidInput;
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
        const auto& src=in.source;
        if (ctl.byteComposite && out.depth==Depth::U8 && src.depth==Depth::U8 &&
            src.alphaMode==AlphaMode::Straight && out.alphaMode==AlphaMode::Straight &&
            periodicOriginal8(p,ctl.scaleX,ctl.scaleY)) {
            const auto x=std::int64_t(out.originX)-src.originX, y=std::int64_t(out.originY)-src.originY;
            if (x>=0 && y>=0 && x+out.width<=src.width && y+out.height<=src.height)
                return renderPeriodic8(p,src,out,ctl,int(x),int(y));
        }
        return Renderer(p,in,out,ctl).run();
    } catch (const std::bad_alloc&) {
        return Status::LimitExceeded;
    }
}

} // namespace mydot
