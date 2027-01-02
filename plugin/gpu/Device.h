#pragma once
#include "Work.h"
#include <cstddef>

namespace mydot::gpu {
bool prepare(Work&, const Params&, double sx, double sy, int width, int height);
std::size_t scratchBytes(const Surface& custom);
std::size_t cacheBytes(Work& work);
void* create(void* context,bool portableOnly=false);
bool usesNativeCode(const void* device);
void dispose(void* device);
#ifdef MYDOT_QA
bool waitForInputs(const void* device, void* context, void* stream);
#endif
enum class Result { Ok, Cancelled, Failed };
using Cancel = bool (*)(void*);
Result render(const void* device, void* context, void* stream, Work work,
              Cancel cancel=nullptr, void* user=nullptr);
} // namespace mydot::gpu
