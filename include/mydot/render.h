#pragma once

#include "params.h"
#include <cstddef>
#include <cstdint>

namespace mydot {

// ARGB in memory order. Unity is 255, 32768 or 1.0.
// Each view is a tile. origin is its top-left edge in downsampled layer pixels.
// A missing image is {}. The caller owns all memory for the duration of render().
template<class Pointer> struct View {
    Pointer data = nullptr;
    int width = 0, height = 0;
    std::ptrdiff_t rowBytes = 0;
    Depth depth = Depth::U8;
    int originX = 0, originY = 0;
    AlphaMode alphaMode = AlphaMode::Premultiplied;
};
using Image = View<const void*>;
using Output = View<void*>;
struct Inputs { Image source, custom, mask, map; };
struct Control {
    // Downsampled pixels per full-resolution pixel. All Params lengths are full resolution.
    double scaleX = 1, scaleY = 1;
    bool (*cancelled)(void*) = nullptr;
    void* context = nullptr;
    // Supply both dimensions to translate a custom map relative to the layer center.
    int layerWidth = 0, layerHeight = 0;
    // Enable direct 8-bit composition when sampling a periodic grid.
    bool byteComposite = false;
    // Optional synchronous host scheduler. Each task writes disjoint rows.
    using Task = void (*)(void*, int);
    void (*parallel)(void* context, int count, Task task, void* data) = nullptr;
};

// Percentage controls are fractions. Random amplitudes are symmetric about zero.
// Luminance uses straight Rec.709 RGB. Diameter scales linearly with the sample.
bool periodicOriginal8(const Params&, double sx, double sy);
bool validParams(const Params&, const Control&);
Status render(const Params&, const Inputs&, const Output&, const Control& = {});

} // namespace mydot
