#pragma once
#include "composite8.h"
#include <algorithm>
#include <array>
#include <cstring>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace mydot::detail {
// AE supplies straight ARGB8 on the host. When the backdrop is opaque
// there is no unpremultiply step, and each signed delta fits a magnitude
// of 65025. Use unsigned 16-bit intermediates even for decreasing channels.
#if defined(_M_X64) || defined(__SSE2__)
inline __m128i blendPair(__m128i base,__m128i ink,__m128i fullAlpha=_mm_setzero_si128()) {
    const auto bias=_mm_set1_epi16(128), factor=_mm_set1_epi16(257);
    const auto alpha=_mm_shufflehi_epi16(_mm_shufflelo_epi16(ink,0),0);
    ink=_mm_or_si128(ink,fullAlpha);
    const auto rise=_mm_mullo_epi16(_mm_subs_epu16(ink,base),alpha);
    const auto fall=_mm_mullo_epi16(_mm_subs_epu16(base,ink),alpha);
    const auto inc=_mm_mulhi_epu16(_mm_add_epi16(rise,bias),factor);
    const auto dec=_mm_mulhi_epu16(_mm_subs_epu16(fall,bias),factor);
    return _mm_add_epi16(base,_mm_sub_epi16(inc,dec));
}
#endif

// Repeating grids revisit the same ink for many backdrop colors. Cache
// only its dependence on backdrop alpha. RGB still comes from every pixel.
using InkByAlpha=std::array<Bytes8,256>;
#if defined(_M_X64) || defined(__SSE2__)
struct StraightLookup {
    unsigned char channel[256][256]{};
    StraightLookup() {
        channel[0][0]=255; // AE's hidden white when a mixed group reaches zero alpha.
        for (unsigned a=1;a<256;++a)
            for (unsigned v=0;v<=a;++v) channel[a][v]=straight8(v,a);
    }
};

// Normal AE 8-bit over, including the four-pixel endpoint convention.
// Gather the ink for each input alpha, then do both multiplications (base
// premultiplication and signed interpolation) in eight unsigned lanes.
inline __m128i overPair(__m128i bg,__m128i fg) {
    const auto fullAlpha=_mm_set_epi16(0,0,0,255,0,0,0,255);
    const auto a=_mm_shufflehi_epi16(_mm_shufflelo_epi16(bg,0),0);
    const auto product=_mm_mullo_epi16(_mm_or_si128(bg,fullAlpha),a);
    const auto base=_mm_mulhi_epu16(_mm_add_epi16(product,_mm_set1_epi16(128)),_mm_set1_epi16(257));
    return blendPair(base,fg,fullAlpha);
}

inline __m128i mixedPixels(__m128i bg,__m128i fg,const char* src,const InkByAlpha* tables) {
    static const StraightLookup straight;
    if (tables) {
        const auto* bytes=reinterpret_cast<const unsigned char*>(src);
        Bytes8 ink[4];
        for (int i=0;i<4;++i) ink[i]=tables[i][bytes[i*4]];
        fg=_mm_loadu_si128(reinterpret_cast<const __m128i*>(ink));
    }
    const auto zero=_mm_setzero_si128(), alpha=_mm_set1_epi32(255);
    const auto opacity=_mm_and_si128(fg,alpha);
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(opacity,zero))==65535)
        return _mm_andnot_si128(_mm_cmpeq_epi32(_mm_and_si128(bg,alpha),zero),bg);
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(opacity,alpha))==65535) return fg;
    const auto lo=overPair(_mm_unpacklo_epi8(bg,zero),_mm_unpacklo_epi8(fg,zero));
    const auto hi=overPair(_mm_unpackhi_epi8(bg,zero),_mm_unpackhi_epi8(fg,zero));
    alignas(16) Bytes8 out[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(out),_mm_packus_epi16(lo,hi));
    for (auto& value:out) {
        const auto* row=straight.channel[value.a];
        value={value.a,row[value.r],row[value.g],row[value.b]};
    }
    return _mm_load_si128(reinterpret_cast<const __m128i*>(out));
}
#endif

inline void mixedGroup8(const char* base,char* dst,int count,const Pixel* ink,bool useMask) {
    Pixel src[4]{};
    float mask[4]{};
    bool clear=true, opaque=true;
    for (int k=0;k<count;++k) {
        Bytes8 b;
        std::memcpy(&b,base+4*k,4);
        if (b.a) src[k]={b.a/255.f,b.r/255.f,b.g/255.f,b.b/255.f};
        mask[k]=useMask ? src[k].a : 1.f;
        const auto a=code8(ink[k].a*mask[k]);
        clear &= !a;
        opaque &= a==255;
    }
    for (int k=0;k<count;++k) {
        const auto result=overOriginal8(ink[k],mask[k],src[k],clear||opaque);
        std::memcpy(dst+4*k,&result,4);
    }
}

// Repeat only unmasked ink. Source colors are read for each pixel, even
// for a uniform solid layer. Each group of four follows AE's endpoint rule.
inline void compositeRow8(const char* base,char* dst,int width,const Bytes8* ink,int period,
                          const Pixel* raw,bool useMask,const InkByAlpha* tables) {
    int x=0, i=0;
#if defined(_M_X64) || defined(__SSE2__)
    const auto zero=_mm_setzero_si128(), alpha=_mm_set1_epi32(255);
    for (;x+4<=width;x+=4) {
        const auto fg=_mm_loadu_si128(reinterpret_cast<const __m128i*>(ink+i));
        const auto bg=_mm_loadu_si128(reinterpret_cast<const __m128i*>(base+4*x));
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_and_si128(bg,alpha),alpha))!=65535) {
            if (tables || !useMask) {
                const auto result=mixedPixels(bg,fg,base+4*x,tables ? tables+i : nullptr);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+4*x),result);
            } else mixedGroup8(base+4*x,dst+4*x,4,raw+i,useMask);
            i+=4;
            if (i==period) i=0;
            continue;
        }
        __m128i result=fg;
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_and_si128(fg,alpha),alpha))!=65535) {
            const auto lo=blendPair(_mm_unpacklo_epi8(bg,zero),_mm_unpacklo_epi8(fg,zero));
            const auto hi=blendPair(_mm_unpackhi_epi8(bg,zero),_mm_unpackhi_epi8(fg,zero));
            result=_mm_or_si128(_mm_packus_epi16(lo,hi),alpha);
        }
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+4*x),result);
        i+=4;
        if (i==period) i=0;
    }
#endif
    for (;x<width;x+=4) {
        const int count=std::min(width-x,4);
        mixedGroup8(base+4*x,dst+4*x,count,raw+i,useMask);
        i+=4;
        if (i==period) i=0;
    }
}

} // namespace mydot::detail
