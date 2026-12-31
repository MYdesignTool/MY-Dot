#include "mydot/render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace mydot;

// Keep all checks enabled in Release, including calls to the renderer.
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error( \
    std::string("line ") + std::to_string(__LINE__) + ": " #expr); } while (false)

void near(double actual, double expected, double tolerance = 1e-5) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        throw std::runtime_error("got " + std::to_string(actual) +
            ", expected " + std::to_string(expected) + " +/- " + std::to_string(tolerance));
    }
}

template<class T> constexpr Depth format = Depth::F32;
template<> constexpr Depth format<std::uint8_t> = Depth::U8;
template<> constexpr Depth format<std::uint16_t> = Depth::U16;

template<class T = float>
struct Frame {
    using Pixel = std::array<T, 4>;
    int w, h;
    std::vector<Pixel> pixels;

    // Three pixels of padding make a wrong row stride observable.
    Frame(int width, int height, Pixel value = {}) :
        w(width), h(height), pixels((w + 3) * h, value) {}
    std::ptrdiff_t stride() const { return (w + 3) * sizeof(Pixel); }
    Image view(int x = 0, int y = 0) const {
        return {pixels.data(), w, h, stride(), format<T>, x, y};
    }
    Output target(int x = 0, int y = 0) {
        return {pixels.data(), w, h, stride(), format<T>, x, y};
    }
    Pixel& at(int x, int y) { return pixels.at(y * (w + 3) + x); }
    const Pixel& at(int x, int y) const { return pixels.at(y * (w + 3) + x); }
    T alpha(int x, int y) const { return at(x, y)[0]; }
};

Params oneDot() {
    Params p;
    p.mask = Mask::None;
    p.centerX = p.centerY = 32;
    p.spacingX = p.spacingY = 256;
    p.size = 48;
    return p;
}

Frame<> draw(const Params& p, const Inputs& images = {}, int w = 64, int h = 64,
             Control control = {}, int x = 0, int y = 0) {
    Frame<> out(w, h, {-1, -1, -1, -1});
    CHECK(render(p, images, out.target(x, y), control) == Status::Ok);
    for (int row = 0; row < h; ++row) {
        CHECK(out.alpha(w, row) == -1);
        for (int col = 0; col < w; ++col) {
            const auto& pixel = out.at(col, row);
            CHECK(pixel[0] >= 0 && pixel[0] <= 1);
            for (int i = 1; i < 4; ++i)
                CHECK(pixel[i] >= 0 && pixel[i] <= pixel[0] + 1e-6f);
        }
    }
    return out;
}

double mass(const Frame<>& f) {
    double sum = 0;
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) sum += f.alpha(x, y);
    return sum;
}

void shapes() {
    Params p = oneDot();
    auto circle = draw(p);
    near(mass(circle), 3.14159265 * 24 * 24, 15);
    near(circle.alpha(32, 32), 1);
    near(circle.alpha(11, 11), 0);
    CHECK(std::any_of(circle.pixels.begin(), circle.pixels.end(),
                      [](const auto& c) { return c[0] > 0 && c[0] < 1; }));
    p.shape = Shape::Rectangle;
    auto square = draw(p);
    near(square.alpha(11, 11), 1);
    near(mass(square), 48 * 48, 4);
    p.shape = Shape::Rounded;
    p.roundness = 0.5;
    auto rounded = draw(p);
    near(rounded.alpha(9, 9), 0);
    near(rounded.alpha(12, 12), 1);
    CHECK(mass(rounded) > mass(circle) && mass(rounded) < mass(square));
    p.roundness = 1;
    near(mass(draw(p)), mass(circle), 2);
    p.shape = Shape::Cross;
    auto cross = draw(p);
    near(cross.alpha(32, 12), 1);
    near(cross.alpha(12, 32), 1);
    near(cross.alpha(21, 21), 0);
    near(mass(cross), 2 * 48 * 16 - 16 * 16, 5);
    p.shape = Shape::Star;
    auto star = draw(p);
    near(star.alpha(32, 32), 1);
    // Five tips separated by five gaps at 75% of the outer radius.
    for (int i = 0; i < 10; ++i) {
        const double angle = i * 3.14159265 / 5;
        const int x = int(32 + 18 * std::sin(angle));
        const int y = int(32 - 18 * std::cos(angle));
        near(star.alpha(x, y), i % 2 ? 0 : 1, 0.1);
    }
    p.size = 0;
    near(mass(draw(p)), 0);
}

void customAlpha() {
    auto p = oneDot();
    p.shape = Shape::Custom;
    p.color = {0, 0, 1};
    Frame<> stamp(24, 16);
    near(mass(draw(p)), 0);
    near(mass(draw(p, {{}, stamp.view()})), 0);
    // Asymmetric padding around a red 12x6 stamp with a transparent hole.
    for (int y = 1; y < 7; ++y) {
        for (int x = 2; x < 14; ++x) {
            float a = x < 6 ? 0.5f : 1;
            if (x >= 6 && x < 10 && y >= 3 && y < 5) a = 0;
            stamp.at(x, y) = {a, a, 0, 0};
        }
    }
    Inputs inputs{{}, stamp.view()};
    auto out = draw(p, inputs);
    near(out.alpha(32, 32), 0);
    near(out.alpha(16, 32), 0.5);
    near(out.at(16, 32)[1], 0);
    near(out.at(16, 32)[3], 0.5);
    near(out.alpha(48, 32), 1);
    near(out.alpha(16, 16), 0);
    for (auto& pixel : stamp.pixels) std::swap(pixel[1], pixel[2]);
    CHECK(draw(p, inputs).pixels == out.pixels);
    p.angle = 90;
    near(draw(p, inputs).alpha(32, 16), 0.5);
    for (auto& pixel : stamp.pixels)
        for (auto& channel : pixel) channel *= 0.5f;
    near(draw(p, inputs).alpha(32, 16), 0.25);
}

void rotation() {
    auto p = oneDot();
    p.shape = Shape::Star;
    p.gridAngle = 90;
    auto rotated = draw(p);
    near(rotated.alpha(50, 32), 1);
    near(rotated.alpha(32, 14), 0);
    p.rotation = Rotation::Fixed;
    near(draw(p).alpha(32, 14), 1);
    p.angle = 90;
    CHECK(draw(p).pixels == rotated.pixels);
    p.angle = 0;
    p.rotation = Rotation::TowardCenter;
    CHECK(draw(p).pixels == rotated.pixels); // center falls back to Default
    p.gridAngle = 0;
    p.spacingX = 64;
    auto toward = draw(p, {}, 128, 64);
    near(toward.alpha(78, 32), 1);
    near(toward.alpha(114, 32), 0);
    p.angle = 90;
    near(draw(p, {}, 128, 64).alpha(96, 14), 1);
}

void layout() {
    auto p = oneDot();
    p.spacingX = 18;
    p.spacingY = 12;
    p.size = 4;
    p.centerX = 23;
    p.centerY = 26;
    for (const double size : {4., 8.}) {
        p.size = size;
        auto frame = draw(p);
        near(frame.alpha(23, 26), 1);
        near(frame.alpha(41, 14), 1);
        near(frame.alpha(5, 50), 1);
        near(frame.alpha(32, 26), 0);
    }
    p.gridAngle = 90;
    near(draw(p).alpha(35, 44), 1);
    p.shape = Shape::Rectangle;
    p.centerX += 0.5;
    near(draw(p).alpha(19, 26), 0.5, 0.02);
    // Keyframed values finer than the suggested 0.1 px UI step are preserved.
    p.centerX += 0.027;
    near(draw(p).alpha(19, 26), 0.473, 0.005);
}

void halftone() {
    auto p = oneDot();
    p.shape = Shape::Rectangle;
    p.spacingX = 32;
    p.size = 24;
    p.centerX = 16;
    Frame<> source(128, 64);
    // Premultiplied greys ramp up, alpha ramps down, last cell is red.
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 128; ++x) {
            const float v = (1 + x / 32) * 0.25f;
            const float a = 1 - v;
            source.at(x, y) = x < 96 ? Frame<>::Pixel{a, v*a, v*a, v*a}
                                     : Frame<>::Pixel{1, 1, 0, 0};
        }
    }
    auto check = [&](SizeMode mode, bool invert, std::array<double, 4> diameters) {
        p.sizeMode = mode;
        p.invertSample = invert;
        auto f = draw(p, {source.view()}, 128, 64);
        for (int cell = 0; cell < 4; ++cell) {
            double diameter = 0;
            for (int x = 0; x < 32; ++x) diameter += f.alpha(cell * 32 + x, 32);
            near(diameter, diameters[cell], 0.4);
        }
    };
    check(SizeMode::Fixed, true, {24, 24, 24, 24});
    check(SizeMode::Luminance, false, {6, 12, 18, 24 * 0.2126});
    check(SizeMode::Luminance, true, {18, 12, 6, 24 * 0.7874});
    check(SizeMode::Alpha, false, {18, 12, 6, 24});
    check(SizeMode::Alpha, true, {6, 12, 18, 0});
}

void compositing() {
    auto p = oneDot();
    p.shape = Shape::Rectangle;
    p.spacingX = 36;
    p.color = {1, 0, 0};
    p.opacity = 0.5;
    Frame<> source(64, 64, {0.25f, 0, 0, 0});
    Frame<> mask(16, 16, {0.6f, 0, 0, 0});
    Inputs inputs{source.view(), {}, mask.view(40, 24)};
    // Two 50% dots overlap at (50, 32). The mask applies after source-over.
    auto check = [&](Mask mode, bool invert, double factor) {
        p.mask = mode;
        p.invertMask = invert;
        auto out = draw(p, inputs);
        near(out.alpha(50, 32), 0.75 * factor);
        near(out.at(50, 32)[1], 0.75 * factor);
    };
    check(Mask::Default, false, 0.25);
    check(Mask::Default, true, 0.75);
    check(Mask::None, false, 1);
    check(Mask::None, true, 1);
    check(Mask::Layer, false, 0.6);
    near(draw(p, inputs).alpha(32, 32), 0); // outside the mask view
    check(Mask::Layer, true, 0.4);
    inputs.mask = {};
    check(Mask::Layer, true, 1);
    p.transparent = false;
    p.background = {0, 0, 1};
    auto solid = draw(p, inputs);
    near(solid.alpha(50, 32), 1);
    near(solid.at(50, 32)[1], 0.75);
    near(solid.at(50, 32)[3], 0.25);
    near(solid.at(32, 0)[3], 1);
}

void separateInputs() {
    auto p = oneDot();
    p.shape = Shape::Custom;
    p.sizeMode = SizeMode::Luminance;
    p.mask = Mask::Layer;
    p.color = {0, 1, 0};
    Frame<> source(64, 64, {0.4f, 0.1f, 0.1f, 0.1f});
    Frame<> stamp(4, 4, {0.5f, 0.5f, 0, 0});
    Frame<> mask(64, 64, {0.8f, 0, 0, 0});
    const Inputs images{source.view(), stamp.view(), mask.view()};
    // Straight luminance 0.25 produces a 12x12 square, alpha 0.5 * 0.8.
    auto small = draw(p, images);
    near(small.at(32, 32)[1], 0);
    near(small.at(32, 32)[2], 0.4);
    near(small.alpha(39, 32), 0);
    p.invertSample = true;
    near(draw(p, images).alpha(39, 32), 0.4);
    p.invertMask = true;
    near(draw(p, images).alpha(39, 32), 0.1);
}

void randomization() {
    Params p;
    p.mask = Mask::None;
    p.color = {0.7f, 0.5f, 0.2f};
    p.opacity = 0.65;
    p.shape = Shape::Star;
    auto initial = draw(p);
    p.seed = -31;
    CHECK(draw(p).pixels == initial.pixels);
    auto expectChange = [&](double Params::*member, double value) {
        auto varied = p;
        varied.*member = value;
        CHECK(draw(varied).pixels != initial.pixels);
    };
    expectChange(&Params::randomSize, 0.5);
    expectChange(&Params::randomAngle, 30);
    expectChange(&Params::randomOpacity, 0.2);
    expectChange(&Params::randomX, 3);
    expectChange(&Params::randomY, 3);
    expectChange(&Params::randomHue, 120);
    expectChange(&Params::randomSat, 0.4);
    expectChange(&Params::randomValue, 0.4);

    p.randomX = p.randomY = 3;
    p.randomSize = 0.3;
    p.randomAngle = 30;
    p.randomOpacity = 0.2;
    auto baseline = draw(p);
    p.randomHue = 240;
    p.randomSat = p.randomValue = 0.5;
    auto colored = draw(p);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            CHECK(baseline.alpha(x, y) == colored.alpha(x, y));
    p.seed = 123;
    CHECK(draw(p).pixels != colored.pixels);
    p.seed = -31;
    CHECK(draw(p).pixels == colored.pixels);
}

void tiles() {
    Params p;
    p.centerX = 41.2;
    p.centerY = -2.7;
    p.gridAngle = 27.5;
    p.shape = Shape::Rounded;
    p.sizeMode = SizeMode::Alpha;
    p.mask = Mask::Layer;
    p.color = {1, 0.2f, 0.4f};
    p.opacity = 0.7;
    p.size = 38;
    p.spacingX = 15.7;
    p.spacingY = 11.4;
    p.randomX = p.randomY = 5;
    p.randomHue = 180;
    p.randomAngle = 45;
    Frame<> source(180, 140);
    Frame<> mask(101, 67);
    for (int y = 0; y < source.h; ++y)
        for (int x = 0; x < source.w; ++x)
            source.at(x, y)[0] = (x + y) / 320.f;
    for (int y = 0; y < mask.h; ++y)
        for (int x = 0; x < mask.w; ++x)
            mask.at(x, y)[0] = x / 100.f;
    Inputs inputs{source.view(-40, -40), {}, mask.view(-5, -3)};
    for (const Control scale : {Control{}, Control{0.5, 0.25}}) {
        const auto full = draw(p, inputs, 101, 67, scale, -5, -3);
        CHECK(mass(full) > 100);
        for (const int x0 : {0, 37}) {
            for (const int y0 : {0, 31}) {
                auto tile = draw(p, inputs, x0 ? 64 : 37, y0 ? 36 : 31,
                                 scale, x0 - 5, y0 - 3);
                for (int y = 0; y < tile.h; ++y)
                    for (int x = 0; x < tile.w; ++x)
                        CHECK(tile.at(x, y) == full.at(x + x0, y + y0));
            }
        }
    }
}

void preview() {
    Params p;
    p.mask = Mask::None;
    p.centerX = p.centerY = 32;
    p.spacingX = p.spacingY = 64;
    p.size = 28;
    p.randomX = 10;
    p.randomY = 9;
    p.seed = 788;
    // Compare alpha-weighted centroids in full-resolution layer coordinates.
    std::array<double, 6> xs{}, ys{};
    for (int step : {1, 2, 4}) {
        const int w = 64 / step;
        auto out = draw(p, {}, 3*w, 2*w, {1.0/step, 1.0/step});
        for (int i = 0; i < 6; ++i) {
            double weight = 0, cx = 0, cy = 0;
            for (int y = 0; y < w; ++y)
                for (int x = 0; x < w; ++x) {
                    double a = out.alpha(x + w*(i%3), y + w*(i/3));
                    weight += a;
                    cx += a * (x + 0.5) * step;
                    cy += a * (y + 0.5) * step;
                }
            CHECK(weight > 0);
            if (step == 1) {
                xs[i] = cx / weight;
                ys[i] = cy / weight;
                CHECK(std::abs(xs[i] - 32) <= 10.1 && std::abs(ys[i] - 32) <= 9.1);
            } else {
                near(cx / weight, xs[i], 0.4);
                near(cy / weight, ys[i], 0.4);
            }
        }
    }
}

void tinyDots() {
    auto p = oneDot();
    for (const double diameter : {0.4, 0.5}) {
        p.size = diameter;
        const double area = 3.14159265 * diameter * diameter / 4;
        for (const double center : {32., 32.25, 32.5}) {
            p.centerX = p.centerY = center;
            near(mass(draw(p)), area, 0.01 * area);
        }
    }
}

template<class T>
void integerDepth(const Params& p, const Frame<>& reference, int unity) {
    Frame<T> source(64, 64, {T(unity / 2), 0, 0, 0});
    Frame<T> out(64, 64);
    auto output = out.target();
    output.data = &out.at(0, 63);
    output.rowBytes = -out.stride();
    CHECK(render(p, {source.view()}, output) == Status::Ok);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            for (int c = 0; c < 4; ++c) {
                // At most one code value for input and output rounding combined.
                near(out.at(x, 63-y)[c] / double(unity),
                     reference.at(x, y)[c], 1.0 / unity + 1e-7);
            }
        }
    }
}

void depths() {
    auto p = oneDot();
    p.mask = Mask::Default;
    p.centerX += 0.37;
    p.centerY -= 4.5;
    p.opacity = 0.77;
    p.color = {0.25f, 1, 0.5f};
    Frame<> source(64, 64, {0.5f, 0, 0, 0});
    auto reference = draw(p, {source.view()});
    near(reference.alpha(32, 32), 0.385);
    near(reference.at(32, 32)[1], 0.385 * 0.25);
    near(reference.at(32, 32)[2], 0.385);
    near(reference.at(32, 32)[3], 0.385 * 0.5);
    integerDepth<std::uint8_t>(p, reference, 255);
    integerDepth<std::uint16_t>(p, reference, 32768);
}

void safety() {
    auto p = oneDot();
    Frame<> out(256, 256);
    CHECK(render(p, {}, {}) == Status::Ok);
    Output broken = out.target();
    broken.rowBytes = 3;
    CHECK(render(p, {}, broken) == Status::InvalidInput);
    CHECK(render(p, {}, out.target(), {0, 1}) == Status::InvalidInput);
    p.spacingX = 0;
    CHECK(render(p, {}, out.target()) == Status::InvalidInput);
    p.spacingX = std::numeric_limits<double>::quiet_NaN();
    CHECK(render(p, {}, out.target()) == Status::InvalidInput);
    p.spacingX = p.spacingY = 1e-6;
    CHECK(render(p, {}, out.target()) == Status::LimitExceeded);
    p.spacingX = p.spacingY = 1;
    p.size = 100000;
    CHECK(render(p, {}, out.target()) == Status::LimitExceeded);
    p = oneDot();
    p.spacingX = p.spacingY = 10;
    bool called = false;
    Control cancel{1, 1, [](void* flag) {
        *static_cast<bool*>(flag) = true;
        return true;
    }, &called};
    CHECK(render(p, {}, out.target(), cancel) == Status::Cancelled);
    CHECK(called);
}
} // namespace

int main() {
    struct Case { const char* name; void (*check)(); };
    const Case tests[] = {
        {"T02 built-in silhouettes and coverage", shapes},
        {"T02 custom alpha, holes, tint and changing inputs", customAlpha},
        {"T03 rotations and center fallback", rotation},
        {"T04 spacing and subpixel center", layout},
        {"T05 linear halftone and inversion", halftone},
        {"T06/T09 overlap, masks and background", compositing},
        {"T02/T05/T06 simultaneous source, custom and mask inputs", separateInputs},
        {"T07/T08 independent randomness and replay", randomization},
        {"T10 tiled vs full output", tiles},
        {"T10 preview centroids", preview},
        {"T05/T10 subpixel halftone coverage vs grid phase", tinyDots},
        {"T11 empty, invalid, excessive and cancelled requests", safety},
        {"T12 ARGB 8/16/32 and negative row stride", depths}
    };
    int failed = 0;
    for (const auto& test : tests) {
        try {
            test.check();
            std::cout << "PASS " << test.name << '\n';
        } catch (const std::exception& e) {
            std::cerr << "FAIL " << test.name << " - " << e.what() << '\n';
            ++failed;
        }
    }
    return failed ? 1 : 0;
}
