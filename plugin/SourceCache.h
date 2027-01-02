#pragma once

#include "AE_HashSuite.h"
#include "mydot/render.h"
#include <cstring>
#include <limits>
#include <exception>
#include <memory>

// Only the host owns the lifetime and eviction of cached images. A receipt
// pins immutable packed ARGB8 until the last row in this request is done.
namespace mydot {
class SourceCache {
    static constexpr auto name = "mydot." MYDOT_NAME ".input.argb8.v1";
    // AE serializes global setup and setdown with all other selectors.
    static inline bool registered=false;
    SPBasicSuite* api=nullptr;
    const AEGP_ComputeCacheSuite1* suite=nullptr;
    AEGP_CCCheckoutReceiptP receipt=nullptr;
    struct Copy {
        AEGP_GUID key{};
        DWORD thread{};
        int width=0,height=0;
        void* owner=nullptr;
        Image (*fetch)(void*)=nullptr;
        Image image;
        std::exception_ptr error;
        bool fetched=false;
    } copy;
    struct Value {
        std::unique_ptr<unsigned char[]> pixels;
        int width,height;
    };
    static A_Err key(void* data,AEGP_CCComputeKeyP out) {
        *out=static_cast<Copy*>(data)->key;
        return 0;
    }
    static A_Err compute(void* data,void** out) {
        auto& request=*static_cast<Copy*>(data);
        // Layer checkout is valid only on the thread handling this selector.
        if (request.thread!=GetCurrentThreadId()) return A_Err_GENERIC;
        try {
            request.image=request.fetch(request.owner);
            request.fetched=true;
        } catch (...) {
            request.error=std::current_exception();
            return A_Err_GENERIC;
        }
        const auto& src=request.image;
        if (!src.data || src.depth!=Depth::U8 || src.alphaMode!=AlphaMode::Straight ||
            src.originX || src.originY || src.width!=request.width || src.height!=request.height ||
            4LL*src.width*src.height>64LL*1024*1024 ||
            (src.rowBytes<4*src.width && src.rowBytes>-4*src.width)) return A_Err_GENERIC;
        const auto stride=std::size_t(src.width)*4;
        try {
            auto value=std::make_unique<Value>();
            value->width=src.width;
            value->height=src.height;
            value->pixels.reset(new unsigned char[stride*src.height]);
            for (int y=0;y<src.height;++y)
                std::memcpy(value->pixels.get()+stride*y,
                            static_cast<const char*>(src.data)+y*src.rowBytes,stride);
            *out=value.release();
            return 0;
        } catch (...) { return A_Err_ALLOC; }
    }
    static std::size_t size(void* data) {
        const auto& v=*static_cast<Value*>(data);
        return sizeof(v)+std::size_t(v.width)*4*v.height;
    }
    static void destroy(void* data) { delete static_cast<Value*>(data); }

    template<class T>
    static const T* acquire(SPBasicSuite* api,const char* id,int version) {
        const void* ptr=nullptr;
        return api && !api->AcquireSuite(id,version,&ptr) ? static_cast<const T*>(ptr) : nullptr;
    }
public:
    static bool makeKey(PF_InData* in,const PF_PreRenderInput& req,AEGP_GUID& id,bool& animated) {
        auto* api=in->pica_basicP;
        animated=false;
        const auto& r=req.output_request;
        if (req.bitdepth!=8 || in->time_step<=0 || !in->time_scale ||
            in->current_time<0 || in->current_time>std::numeric_limits<A_long>::max()-in->time_step ||
            r.rect.left>0 || r.rect.top>0 || r.rect.right<in->width || r.rect.bottom<in->height ||
            in->width<=0 || in->height<=0 || 4LL*in->width*in->height>64LL*1024*1024 ||
            A_long(in->downsample_x.num)!=A_long(in->downsample_x.den) ||
            A_long(in->downsample_y.num)!=A_long(in->downsample_y.den))
            return false;
        // Param 0 is the complete input stack before this effect. Ask AE for
        // the current interval every time, including when time runs backwards.
        // Never key by the layer name, pointer, or the all-time state alone.
        const auto* params=acquire<PF_ParamUtilsSuite3>(api,kPFParamUtilsSuite,kPFParamUtilsSuiteVersion3);
        if (!params) return false;
        const A_Time t{in->current_time,in->time_scale}, span{in->time_step,in->time_scale};
        const A_Time other{in->current_time>=in->time_step ? in->current_time-in->time_step :
                                                            in->current_time+in->time_step,in->time_scale};
        PF_State now{},adjacent{},all{},blank{};
        A_Boolean same=FALSE;
        const bool compared=!params->PF_GetCurrentState(in->effect_ref,0,&t,&span,&now) &&
            !params->PF_GetCurrentState(in->effect_ref,0,&other,&span,&adjacent) &&
            !params->PF_AreStatesIdentical(in->effect_ref,&now,&adjacent,&same);
        animated=compared && !same;
        const bool stable=compared && same && registered &&
            !params->PF_GetCurrentState(in->effect_ref,0,nullptr,nullptr,&all);
        api->ReleaseSuite(kPFParamUtilsSuite,kPFParamUtilsSuiteVersion3);
        if (!stable || !std::memcmp(&now,&blank,sizeof(now)) || !std::memcmp(&all,&blank,sizeof(all))) return false;
        const auto* hashes=acquire<AEGP_HashSuite1>(api,kAEGPHashSuite,kAEGPHashSuiteVersion1);
        if (!hashes) return false;
        const A_long desc[]={in->width,in->height,in->quality,in->field,r.field,
            r.preserve_rgb_of_zero_alpha,in->time_step,A_long(in->time_scale),
            in->pixel_aspect_ratio.num,A_long(in->pixel_aspect_ratio.den),req.what_gpu};
        const bool ok=!hashes->AEGP_CreateHashFromPtr(sizeof(now),&now,&id) &&
            !hashes->AEGP_HashMixInPtr(sizeof(all),&all,&id) &&
            !hashes->AEGP_HashMixInPtr(sizeof(desc),desc,&id);
        api->ReleaseSuite(kAEGPHashSuite,kAEGPHashSuiteVersion1);
        return ok;
    }
    SourceCache()=default;
    SourceCache(const SourceCache&)=delete;
    SourceCache& operator=(const SourceCache&)=delete;
    ~SourceCache() {
        if (receipt) suite->AEGP_CheckinComputeReceipt(receipt);
        if (suite) api->ReleaseSuite(kAEGPComputeCacheSuite,kAEGPComputeCacheSuiteVersion1);
    }
    static void configure(PF_InData* in,bool enable) {
        if (enable==registered) return;
        auto* api=in->pica_basicP;
        if (const auto* s=acquire<AEGP_ComputeCacheSuite1>(api,kAEGPComputeCacheSuite,kAEGPComputeCacheSuiteVersion1)) {
            static const AEGP_ComputeCacheCallbacks callbacks{key,compute,size,destroy};
            if (enable) registered=!s->AEGP_ClassRegister(name,&callbacks);
            else { s->AEGP_ClassUnregister(name); registered=false; }
            api->ReleaseSuite(kAEGPComputeCacheSuite,kAEGPComputeCacheSuiteVersion1);
        }
    }
    template<class Fetch>
    Image read(PF_InData* in,const AEGP_GUID& id,Fetch fetch) {
        api=in->pica_basicP;
        copy.key=id;
        suite=acquire<AEGP_ComputeCacheSuite1>(api,kAEGPComputeCacheSuite,kAEGPComputeCacheSuiteVersion1);
        if (!suite) return fetch();
        // One host-owned computation per input key. Other MFR frames share
        // its result instead of scheduling duplicate GPU readbacks. The
        // checkout is synchronous and never retains a host pixel pointer.
        copy.thread=GetCurrentThreadId();
        copy.width=in->width;
        copy.height=in->height;
        copy.owner=&fetch;
        copy.fetch=[](void* f) { return (*static_cast<Fetch*>(f))(); };
        AEGP_CCCheckoutReceiptP found=nullptr;
        if (!suite->AEGP_ComputeIfNeededAndCheckout(name,&copy,true,&found) && found) {
            receipt=found;
            void* data=nullptr;
            if (!suite->AEGP_GetReceiptComputeValue(receipt,&data) && data) {
                const auto& v=*static_cast<const Value*>(data);
                if (v.width==in->width && v.height==in->height)
                    return {v.pixels.get(),v.width,v.height,4*v.width,Depth::U8,0,0,AlphaMode::Straight};
            }
        }
        if (copy.error) std::rethrow_exception(copy.error);
        // Never check out a SmartFX input twice if caching failed after fetching it.
        return copy.fetched ? copy.image : fetch();
    }
};
} // namespace mydot
