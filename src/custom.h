#pragma once

#include "pixels.h"

#include <vector>

namespace mydot::detail {

// The original alpha stays in the host's world. Each smaller level is
// averaged in source-pixel space so even thin strokes contribute to tiny dots.
struct AlphaPlane {
    int width = 0, height = 0;
    int left = 0, top = 0;
    const Image* original = nullptr;
    std::vector<float> data;

    float get(int x, int y) const {
        return original ? alphaAt(*original,x+left,y+top) : data[y*width+x];
    }

    float sample(double u, double v) const {
        const double x = std::clamp(u*width-0.5, 0., double(width-1));
        const double y = std::clamp(v*height-0.5, 0., double(height-1));
        const int i = int(x), j = int(y);
        const int k = std::min(i+1,width-1), l = std::min(j+1,height-1);
        return lerp(lerp(get(i,j),get(k,j),float(x-i)),
                    lerp(get(i,l),get(k,l),float(x-i)),float(y-j));
    }
};

struct CustomSampler {
    const AlphaPlane* fine;
    const AlphaPlane* coarse;
    float blend;

    float operator()(double u, double v) const {
        if (blend <= 0) return fine->sample(u,v);
        if (blend >= 1) return coarse->sample(u,v);
        return lerp(fine->sample(u,v),coarse->sample(u,v),blend);
    }
};

// A destination texel covers [index*src/dst, (index+1)*src/dst). Split
// partial boundary pixels so odd dimensions don't bias the last row/column.
struct Footprint {
    int first, last;
    double firstWeight, lastWeight;

    Footprint(int index, int src, int dst) {
        const auto a = std::int64_t(index)*src, b = a+src;
        first = int(a/dst);
        last = int((b-1)/dst);
        firstWeight = 1-double(a%dst)/dst;
        lastWeight = double(b-std::int64_t(last)*dst)/dst;
    }

    double weight(int i) const {
        return i == first ? firstWeight : (i == last ? lastWeight : 1);
    }
};

struct CustomShape {
    std::vector<AlphaPlane> levels;
    double aspectX = 1, aspectY = 1, meanAlpha = 0;

    Status prepare(const Image& view, const Control& ctl) {
        if (!view.width || !view.height) return Status::Ok;
        int left = view.width, right = 0, top = view.height, bottom = 0;
        double mass = 0;
        for (int y = 0; y < view.height; ++y) {
            if (y % 64 == 0 && cancelled(ctl)) return Status::Cancelled;
            for (int x = 0; x < view.width; ++x) {
                const float alpha = alphaAt(view,x,y);
                if (alpha <= 0) continue;
                mass += alpha;
                left = std::min(left,x);
                right = std::max(right,x+1);
                top = std::min(top,y);
                bottom = y+1;
            }
        }
        if (left >= right) return Status::Ok;
        meanAlpha = mass/((right-left)*(bottom-top));
        levels.push_back({right-left, bottom-top, left, top, &view, {}});
        const double w = (right-left)/ctl.scaleX, h = (bottom-top)/ctl.scaleY;
        aspectX = w/std::max(w,h);
        aspectY = h/std::max(w,h);

        // Limit extra alpha memory to a 1024² plane plus its mip chain.
        while (levels.back().width > 1 || levels.back().height > 1) {
            const AlphaPlane& src = levels.back();
            const int stride = std::max(2, (std::max(src.width,src.height)+1023)/1024);
            AlphaPlane dst;
            dst.width = (src.width+stride-1)/stride;
            dst.height = (src.height+stride-1)/stride;
            dst.data.resize(dst.width*dst.height);
            const double norm = double(dst.width*dst.height)/(src.width*src.height);
            for (int y = 0; y < dst.height; ++y) {
                if (y % 16 == 0 && cancelled(ctl)) return Status::Cancelled;
                const Footprint rows(y,src.height,dst.height);
                for (int x = 0; x < dst.width; ++x) {
                    const Footprint cols(x,src.width,dst.width);
                    double sum = 0;
                    for (int j = rows.first; j <= rows.last; ++j) {
                        double row = 0;
                        for (int i = cols.first; i <= cols.last; ++i)
                            row += cols.weight(i)*src.get(i,j);
                        sum += rows.weight(j)*row;
                    }
                    dst.data[y*dst.width+x] = float(norm*sum);
                }
            }
            levels.push_back(std::move(dst));
        }
        return Status::Ok;
    }

    // Smooth the transition between levels as an animated dot changes size.
    CustomSampler sampler(double diameterPx) const {
        auto extent = [](const AlphaPlane& p) { return std::max(p.width,p.height); };
        const AlphaPlane* fine = &levels.front();
        for (size_t i = 1; i < levels.size(); ++i) {
            const AlphaPlane* next = &levels[i];
            if (diameterPx >= extent(*next)) {
                const double t = (extent(*fine)-diameterPx)/(extent(*fine)-extent(*next));
                return {fine,next,float(t)};
            }
            fine = next;
        }
        return {fine,fine,0};
    }
};

} // namespace mydot::detail
