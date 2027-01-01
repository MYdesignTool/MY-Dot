#pragma once

#include <cstddef>
#include <cstdint>

namespace mydot {

// Menu values are one-based to match AE. Angles are clockwise degrees in Y-down space.
enum class Shape { Circle = 1, Rectangle, Rounded, Cross, Star, Custom };
enum class Rotation { Default = 1, TowardCenter, Fixed };
enum class SizeMode { Fixed = 1, Luminance, Alpha };
enum class Mask { Default = 1, None, Layer };
enum class Field { Map = 1, Radial, RadialMirror, Linear, LinearMirror };
enum class Depth { U8, U16, F32 };
enum class AlphaMode { Premultiplied, Straight };
enum class Status { Ok, InvalidInput, LimitExceeded, Cancelled };

struct Color { float r, g, b; };
struct Effector {
    bool enabled = false;
    double x = 0, y = 0; // initialized by the host, independent of the grid center
    double diameter = 200, angle = 0, falloff = 1;
    Field field = Field::Radial;
    double size = 0, opacity = 0, rotation = 0;
    double hue = 0, saturation = 0, value = 0;

    bool active() const {
        return enabled && diameter > 0 &&
            (size || opacity || rotation || hue || saturation || value);
    }
    // A map keeps its original registration until E02 moves. The frame
    // dimensions here are full-resolution layer dimensions, never ROI bounds.
    double mapOffsetX(double width) const { return width > 0 ? x - width * 0.5 : 0; }
    double mapOffsetY(double height) const { return height > 0 ? y - height * 0.5 : 0; }
};
struct Params {
    Shape shape = Shape::Circle;
    double roundness = 0.25;  // fraction of half the side
    Color color{1, 1, 1};
    double size = 10;
    double angle = 0;
    Rotation rotation = Rotation::Default;
    double opacity = 1;

    double spacingX = 20, spacingY = 20;
    double centerX = 0, centerY = 0; // host supplies the layer center by default
    double gridAngle = 0;

    SizeMode sizeMode = SizeMode::Fixed;
    bool invertSample = false;
    Mask mask = Mask::Default;
    bool invertMask = false;

    std::int32_t seed = 0;
    double randomSize = 0, randomAngle = 0, randomOpacity = 0;
    double randomX = 0, randomY = 0;
    double randomHue = 0, randomSat = 0, randomValue = 0;

    bool transparent = true;
    Color background{0, 0, 0};
    Effector effector{};
};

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
};

// Percentage controls are fractions. Random amplitudes are symmetric about zero.
// Luminance uses straight Rec.709 RGB. Diameter scales linearly with the sample.
Status render(const Params&, const Inputs&, const Output&, const Control& = {});

} // namespace mydot
