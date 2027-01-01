#pragma once

#include "mydot/render.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace mydot::detail {

struct Pixel { float a, r, g, b; };
template<class T> struct Argb { T a, r, g, b; };
constexpr int maxViewPixels = 128'000'000;

inline float unit(float x) { return std::clamp(x, 0.f, 1.f); }

template<class T>
Status validate(const View<T>& v) {
    if (v.width < 0 || v.height < 0) return Status::InvalidInput;
    if (!v.width || !v.height) return Status::Ok;
    if (!v.data) return Status::InvalidInput;
    if (v.height > maxViewPixels / v.width) return Status::LimitExceeded;
    int bytes;
    switch (v.depth) {
        case Depth::U8:  bytes = 4; break;
        case Depth::U16: bytes = 8; break;
        case Depth::F32: bytes = 16; break;
        default: return Status::InvalidInput;
    }
    const auto rowSize = std::ptrdiff_t(v.width) * bytes;
    const auto maxStride = std::numeric_limits<std::ptrdiff_t>::max() / v.height;
    if ((v.rowBytes > -rowSize && v.rowBytes < rowSize) ||
        v.rowBytes > maxStride || v.rowBytes < -maxStride) return Status::InvalidInput;
    return Status::Ok;
}

// AE worlds can be padded or unaligned. Keep row strides signed, and use
// memcpy for type-safe loads from memory owned by the host.
template<class T>
T read(const Image& v, int x, int y, size_t pixelBytes) {
    T value;
    auto row = static_cast<const char*>(v.data) + y*v.rowBytes;
    std::memcpy(&value, row + x*pixelBytes, sizeof(value));
    return value;
}

inline float alphaAt(const Image& v, int x, int y) {
    switch (v.depth) {
        case Depth::U8: return read<std::uint8_t>(v,x,y,4) / 255.f;
        case Depth::U16: return unit(read<std::uint16_t>(v,x,y,8) / 32768.f);
        default: {
            float a = read<float>(v,x,y,16);
            return std::isfinite(a) ? unit(a) : 0.f;
        }
    }
}

inline Pixel loadPixel(const Image& v, int x, int y) {
    if (x < 0 || y < 0 || x >= v.width || y >= v.height) return {};
    // Hosts can retain hidden RGB under zero alpha. It must not brighten
    // the adjacent sample when the dot center falls between texels.
    if (v.depth == Depth::U8) {
        auto p = read<Argb<std::uint8_t>>(v,x,y,4);
        if (!p.a) return {};
        return {p.a/255.f,p.r/255.f,p.g/255.f,p.b/255.f};
    }
    if (v.depth == Depth::U16) {
        auto p = read<Argb<std::uint16_t>>(v,x,y,8);
        if (!p.a) return {};
        return {unit(p.a/32768.f),p.r/32768.f,p.g/32768.f,p.b/32768.f};
    }
    auto p = read<Pixel>(v,x,y,16);
    if (!std::isfinite(p.a) || p.a <= 0) return {};
    p.a = unit(p.a);
    return p;
}

inline Pixel pixelAt(const Image& v, int x, int y) {
    const Pixel p = loadPixel(v, x, y);
    if (v.alphaMode == AlphaMode::Straight) return {p.a, p.r*p.a, p.g*p.a, p.b*p.a};
    return p;
}

inline float lerp(float x, float y, float t) { return x + (y-x)*t; }

inline Pixel lerp(Pixel x, Pixel y, float t) {
    return {lerp(x.a,y.a,t),lerp(x.r,y.r,t),lerp(x.g,y.g,t),lerp(x.b,y.b,t)};
}

// Interpolate premultiplied samples before unpremultiplying for luminance.
inline Pixel sample(const Image& v, double x, double y) {
    x -= v.originX + 0.5;
    y -= v.originY + 0.5;
    if (x <= -1 || y <= -1 || x >= v.width || y >= v.height) return {};
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    const float u = float(x-ix), w = float(y-iy);
    return lerp(lerp(pixelAt(v,ix,iy), pixelAt(v,ix+1,iy), u),
                lerp(pixelAt(v,ix,iy+1), pixelAt(v,ix+1,iy+1), u), w);
}

inline double luminance(Pixel p) {
    if (p.a <= 0) return 0;
    const double luma = (0.2126*p.r + 0.7152*p.g + 0.0722*p.b) / p.a;
    return std::isfinite(luma) ? std::clamp(luma, 0., 1.) : 0.;
}

template<class T>
void store(const Output& dst, int x, int y, const T& value) {
    auto row = static_cast<char*>(dst.data) + y*dst.rowBytes;
    std::memcpy(row + x*sizeof(T), &value, sizeof(T));
}

template<class T, int max>
Argb<T> pack(Pixel p) {
    auto convert = [](float c) { return T(unit(c)*max + 0.5f); };
    return {convert(p.a),convert(p.r),convert(p.g),convert(p.b)};
}

inline void write(const Output& dst, int x, int y, Pixel p) {
    // Stamp compositing and masking are premultiplied. Convert only once,
    // before quantization, for hosts that apply alpha when stacking layers.
    if (dst.alphaMode == AlphaMode::Straight && p.a < 1) {
        if (p.a <= 0 || (dst.depth == Depth::U8 && p.a < 0.5f/255) ||
            (dst.depth == Depth::U16 && p.a < 0.5f/32768)) p = {};
        else p = {p.a,p.r/p.a,p.g/p.a,p.b/p.a};
    }
    switch (dst.depth) {
        case Depth::U8: store(dst,x,y,pack<std::uint8_t,255>(p)); break;
        case Depth::U16: store(dst,x,y,pack<std::uint16_t,32768>(p)); break;
        case Depth::F32: store(dst,x,y,p); break;
    }
}

inline bool cancelled(const Control& ctl) {
    return ctl.cancelled && ctl.cancelled(ctl.context);
}

} // namespace mydot::detail
