#pragma once
#include "Work.h"

namespace mydot::gpu {
bool prepare(Work&, const Params&, double sx, double sy, int width, int height);
void* create(void* context);
void dispose(void* device);
bool render(const void* device, void* context, void* stream, Work&);
} // namespace mydot::gpu
