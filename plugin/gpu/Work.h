#pragma once
#include "mydot/params.h"

namespace mydot::gpu {
constexpr int blockWidth = 16, blockHeight = 8;
struct Surface {
    void* data;
    int width, height, rowBytes, originX, originY;
};

// Passed by value to the kernel. Addresses always refer to AE device memory.
struct Work {
    Params p;
    Surface dst, source, mask, map;
    double scaleX, scaleY, gridC, gridS, extentX, extentY;
    int layerWidth, layerHeight, selectedMask;
};
static_assert(sizeof(Surface)==32 && sizeof(void*)==8, "Requires x64");
static_assert(sizeof(Work)==504 && alignof(Work)==8, "Host and PTX must agree on kernel arguments");
} // namespace mydot::gpu
