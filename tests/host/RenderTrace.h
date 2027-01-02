#pragma once
// Only compiled for the isolated QA identity. Serialise the append, never the render.
#include <cstdio>
#include <mutex>

namespace qa {
inline void record(const char* kind, long t, long scale, long w, long h, long long begin, long long end) {
    wchar_t path[2048]{};
    DWORD len = GetEnvironmentVariableW(L"MYDOT_RENDER_LOG",path,2048);
    if (!len || len>=2048) return;
    static std::mutex writes;
    std::lock_guard<std::mutex> lock(writes);
    FILE* f=nullptr;
    if (_wfopen_s(&f,path,L"a")) return;
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    std::fprintf(f,"%s\t%lu\t%ld\t%ld\t%ld\t%ld\t%lld\t%lld\t%lld\n",kind,GetCurrentThreadId(),
                 t,scale,w,h,begin,end,frequency.QuadPart);
    std::fclose(f);
}
struct RenderTrace {
    PF_InData* in;
    const char* kind;
    LARGE_INTEGER start{}, checkpoints[6]{};
    const char* stages[6]{};
    int used=0,cacheHit=-1;
    void stage(const char* name) {
        if (used==6 || (in->width<3840 && in->width!=512)) return;
        stages[used]=name;
        QueryPerformanceCounter(&checkpoints[used++]);
    }
    RenderTrace(PF_InData* data, const char* path):in(data),kind(path) {
        QueryPerformanceCounter(&start);
    }
    ~RenderTrace() {
        LARGE_INTEGER stop{};
        QueryPerformanceCounter(&stop);
        record(kind, in->current_time,in->time_scale,in->width,in->height,start.QuadPart,stop.QuadPart);
        if (cacheHit>=0)
            record("cache",in->current_time,in->time_scale,in->width,in->height,cacheHit,0);
        // Emit only after taking the end timestamp. Avoid file access inside measured spans.
        auto prev=start.QuadPart;
        for (int i=0;i<used;++i) {
            record(stages[i],in->current_time,in->time_scale,in->width,in->height,prev,checkpoints[i].QuadPart);
            prev=checkpoints[i].QuadPart;
        }
    }
};
}
