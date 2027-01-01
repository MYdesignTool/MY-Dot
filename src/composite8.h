#pragma once
#include "sampling.h"
#include "alpha8_rounding.h"

namespace mydot::detail {
struct Bytes8 {
    unsigned char a,r,g,b;
};

inline unsigned char code8(float value) {
    return static_cast<unsigned char>(unit(value)*255.f+.5f);
}

// AE's 8-bit normal blend rounds a signed delta toward zero after biasing.
// For decreasing channels this differs from rounding a floating-point lerp.
inline int blend8(int base,int ink,int opacity) {
    return base+(((ink-base)*opacity+128)*257)/65536;
}

inline unsigned char straight8(unsigned v,unsigned a) {
    if (!v || a==255) return static_cast<unsigned char>(v);
    const auto candidates=roundDown8[a];
    // Match v against the eight packed byte values in a single operation.
    constexpr auto ones=0x0101010101010101ULL;
    const auto mismatch=candidates^(v*ones);
    const bool down=((mismatch-ones)&~mismatch&0x8080808080808080ULL)!=0;
    return static_cast<unsigned char>((255*v+a-1)/a-int(down));
}

// Mirror a transparent dots layer stacked over the input. Quantize its
// straight color and masked alpha once, independently of the backdrop.
// src and the return value use straight channels. d is premultiplied.
// AE copies fully clear or opaque four-pixel spans directly. Within mixed
// spans it applies the same signed interpolation to all four channels.
inline Bytes8 overOriginal8(Pixel d,float mask,Pixel src,bool uniformEndpoint) {
    const int fg=code8(d.a*mask), bg=code8(src.a);
    if (!fg && uniformEndpoint)
        return {static_cast<unsigned char>(bg),code8(src.r),code8(src.g),code8(src.b)};
    const auto a=static_cast<unsigned char>(blend8(bg,255,fg));
    auto channel=[&](float ink,float base) {
        const auto front=fg ? code8(ink*mask/(d.a*mask)) : static_cast<unsigned char>(0);
        if (fg==255 && uniformEndpoint) return front;
        if (!a) return static_cast<unsigned char>(255); // AE's straight RGB at zero alpha.
        const int back=(code8(base)*bg+127)/255;
        return straight8(blend8(back,front,fg),a);
    };
    return {a,channel(d.r,src.r),channel(d.g,src.g),channel(d.b,src.b)};
}
} // namespace mydot::detail
