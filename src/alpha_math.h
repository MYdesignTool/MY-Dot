#pragma once
#include "sampling.h"

namespace mydot::detail {
template<class Plane>
inline float samplePlane(const Plane& src, double u, double v) {
    const int width=src.width, height=src.height;
    const double x = math::clamp(u*width-0.5, 0., double(width-1));
    const double y = math::clamp(v*height-0.5, 0., double(height-1));
    const int i = int(x), j = int(y);
    const int k = i+1<width ? i+1 : i, l = j+1<height ? j+1 : j;
    return lerp(lerp(src.get(i,j),src.get(k,j),float(x-i)),
                lerp(src.get(i,l),src.get(k,l),float(x-i)),float(y-j));
}

// A destination texel covers [index*src/dst, (index+1)*src/dst). Split
// partial boundary pixels so odd dimensions don't bias the last row/column.
struct Footprint {
    int first, last;
    double firstWeight, lastWeight;

    Footprint(int index, int src, int dst) {
        const auto a = static_cast<long long>(index)*src, b = a+src;
        first = int(a/dst);
        last = int((b-1)/dst);
        firstWeight = 1-double(a%dst)/dst;
        lastWeight = double(b-static_cast<long long>(last)*dst)/dst;
    }

    double weight(int i) const {
        return i == first ? firstWeight : (i == last ? lastWeight : 1);
    }
};

template<class Plane>
inline float areaSample(const Plane& src, const Footprint& rows, const Footprint& cols, double norm) {
    double sum=0;
    for (int j=rows.first; j<=rows.last; ++j) {
        double row=0;
        for (int i=cols.first; i<=cols.last; ++i)
            row += cols.weight(i)*src.get(i,j);
        sum += rows.weight(j)*row;
    }
    return float(norm*sum);
}
} // namespace mydot::detail
