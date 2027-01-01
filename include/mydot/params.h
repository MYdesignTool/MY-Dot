#pragma once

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

    int seed = 0;
    double randomSize = 0, randomAngle = 0, randomOpacity = 0;
    double randomX = 0, randomY = 0;
    double randomHue = 0, randomSat = 0, randomValue = 0;

    bool transparent = true;
    Color background{0, 0, 0};
    Effector effector{};
};

} // namespace mydot
