#pragma once
#include "mydot/params.h"

namespace mydot::gpu {
constexpr int blockWidth=16, blockHeight=8;
constexpr int itemBytes=144, starBytes=56, cacheLimit=16*1024*1024;
constexpr int starTile=256;
struct Surface {
    void* data;
    int width, height, rowBytes, originX, originY, bitDepth;
};

// The pyramid lives entirely on the device, including its descriptors.
// Level zero reads the cropped AE world. All smaller levels use packed alpha.
constexpr int maxLevels=12, maxReductions=1024;
struct Level {
    const float* alpha;
    int width, height, stride, step;
};
struct Bounds {
    int left, top, right, bottom;
    double mass;
};
struct Pyramid {
    Bounds partial[maxReductions];
    Level levels[maxLevels];
    int count;
    double aspectX, aspectY, meanAlpha;
};

enum class Mode { Blank, Solid, Nearest, Fixed, General };

// All frame-specific state is copied into the launch, never stored in the module.
struct Work {
    Params p;
    Surface dst, source, mask, map, custom;
    double scaleX, scaleY, gridC, gridS, extentX, extentY;
    double invScaleX, invScaleY, invPitchX, invPitchY;
    Pyramid* pyramid;
    int layerWidth, layerHeight, selectedMask, startX, startY;
    int tileW, tileH, maxCandidates;
    Mode mode;
    void* cache;
    double firstX, firstY, reachX, reachY;
    int cols, rows;
};
static_assert(sizeof(Surface)==32 && sizeof(void*)==8, "Requires x64");
static_assert(sizeof(Work)==640 && alignof(Work)==8, "Kernel argument layout changed");
} // namespace mydot::gpu
