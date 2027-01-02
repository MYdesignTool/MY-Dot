#include "mydot/render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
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

void periodicOriginal() {
    // Compare with an independent full raster. Vary group alignment, source
    // origins, color gradients, AA, overlaps, padding and signed strides.
    Frame<std::uint8_t> source(284,85);
    for (int y=0;y<source.h;++y) for (int x=0;x<source.w;++x)
        source.at(x,y)={255,std::uint8_t(x+y),std::uint8_t(3*x-y),std::uint8_t(255-x)};
    for (int j=0;j<35;++j) {
        Params p;
        p.shape=Shape(1+j%5); p.onOriginal=true; p.mask=Mask::None;
        p.centerX=1920.123; p.centerY=1080.047;
        p.color={.17f,.73f,.95f}; p.opacity=j%2 ? .72 : 1.;
        const double scale=j%3 ? 1 : .5;
        p.spacingX=(3+j%9)/scale; p.spacingY=(6+j%5)/scale;
        p.size=(j%3==1 ? 3. : 11.)/scale;
        p.angle=7*j;
        if (j==16) for (int y=0;y<source.h;++y) for (int x=0;x<source.w;++x)
            source.at(x,y)[0]=std::uint8_t(17*x+5*y);
        if (j%2) p.mask=Mask::Default;
        auto img=source.view(16,-11);
        img.alphaMode=AlphaMode::Straight;
        if (j%2) { img.data=&source.at(0,source.h-1); img.rowBytes=-img.rowBytes; }
        Frame<std::uint8_t> a(267+j%4,72),b(a);
        auto dst=a.target(20,-5), fast=b.target(20,-5);
        dst.alphaMode=fast.alphaMode=AlphaMode::Straight;
        Control ctl{scale,scale};
        CHECK(periodicOriginal8(p,scale,scale));
        CHECK(render(p,{img},dst,ctl)==Status::Ok);
        ctl.byteComposite=true;
        ctl.parallel=[](void*,int n,Control::Task task,void* data) { while (n) task(data,--n); };
        CHECK(render(p,{img},fast,ctl)==Status::Ok);
        CHECK(a.pixels==b.pixels);
        p.spacingX+=.0000001;
        CHECK(!periodicOriginal8(p,scale,scale));
        p.spacingX=8; p.randomHue=1;
        CHECK(!periodicOriginal8(p,scale,scale));
    }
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

    // The last column must not get twice the weight of the first two.
    Frame<> odd(3, 3, {1, 0, 0, 0});
    for (int y = 0; y < 3; ++y) odd.at(1, y) = {};
    p.size = 1;
    p.angle = 0;
    p.centerX = p.centerY = 32.5;
    near(draw(p, {{}, odd.view()}).alpha(32, 32), 2.0 / 3);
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

    // A bilinear footprint straddling opaque black and transparent white
    // must discard hidden RGB *before* interpolation.
    Frame<> boundary(64, 64, {1, 0, 0, 0});
    for (int y = 0; y < 64; ++y) boundary.at(32, y) = {0, 1, 1, 1};
    p = oneDot();
    p.sizeMode = SizeMode::Luminance;
    near(mass(draw(p, {boundary.view()})), 0);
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
    p.onOriginal = true;
    Frame<> blue(64, 64, {0.25f,0,0,0.25f});
    inputs.source = blue.view();
    const auto blended = draw(p,inputs);
    near(blended.alpha(50,32),0.8125);
    near(blended.at(50,32)[1],0.75);
    near(blended.at(50,32)[3],0.0625);
    near(blended.at(32,0)[3],0.25);
    p.mask = Mask::Default;
    p.invertMask = false;
    near(draw(p,inputs).alpha(50,32),0.25+0.75*0.25*0.75);
    p.size=0;
    const auto original=draw(p,inputs);
    for (int y=0;y<blue.h;++y) for (int x=0;x<blue.w;++x)
        CHECK(original.at(x,y)==blue.at(x,y));
    near(draw(p,inputs,8,8,{},62,62).alpha(1,1),.25);
    near(draw(p,inputs,8,8,{},62,62).alpha(2,1),0);

    // No clamping of HDR or negative floating RGB in the source. An empty
    // custom layer still returns the original when the output mode asks for it.
    Frame<> hdr(64,64,{.5f,1.25f,-.25f,0}), result(64,64);
    p.size=48;
    p.shape=Shape::Custom;
    CHECK(render(p,{hdr.view()},result.target())==Status::Ok);
    CHECK(result.at(32,32)==hdr.at(32,32));
    p.shape=Shape::Rectangle;
    p.mask=Mask::None;
    CHECK(render(p,{hdr.view()},result.target())==Status::Ok);
    near(result.alpha(32,32),.75);
    near(result.at(32,32)[1],1.125);
    near(result.at(32,32)[2],-.125);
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

template<class T>
void straightDepth(double unity, T half) {
    const double grey = half / unity;
    const double tolerance = format<T> == Depth::F32 ? 1e-5 : 0.51 / unity;
    Frame<T> input(64, 64, {half, half, half, half});
    Frame<T> out(64, 64);
    auto source = input.view();
    auto target = out.target();
    source.alphaMode = target.alphaMode = AlphaMode::Straight;
    auto check = [&](int x, std::array<double, 4> expected) {
        for (int c = 0; c < 4; ++c)
            near(out.at(x, 32)[c] / unity, expected[c], tolerance);
    };
    auto p = oneDot();
    p.shape = Shape::Rectangle;
    p.centerX = 32.5;
    p.color = {0, 0, 1};
    p.opacity = 0.5;
    p.sizeMode = SizeMode::Luminance;
    // Straight grey 0.5 with alpha 0.5 halves the diameter only once.
    // On the right edge x=44.5 is 12 px from the center. For 8-bit input
    // 128/255 is slightly above 0.5, so include that in the pixel coverage.
    const double edge = 0.5 + p.size * grey / 2 - 12;
    CHECK(render(p, {source}, target) == Status::Ok);
    check(32, {0.5, 0, 0, 1});
    check(44, {0.5 * edge, 0, 0, 1});
    check(48, {0, 0, 0, 0});

    p.onOriginal = true;
    CHECK(render(p, {source}, target) == Status::Ok);
    auto blueOverGrey = [&](int x, double dot) {
        const double a = dot+(1-dot)*grey, c=(1-dot)*grey*grey;
        check(x,{a,c/a,c/a,(c+dot)/a});
    };
    if constexpr (format<T> == Depth::U8) {
        // Straight bytes from AE 23.5's signed 8-bit layer blend.
        CHECK((out.at(32,32)==std::array<T,4>{192,44,44,213}));
        CHECK((out.at(44,32)==std::array<T,4>{163,74,74,182}));
    } else {
        blueOverGrey(32,.5);
        blueOverGrey(44,.5*edge);
    }
    blueOverGrey(48,0);

    // The same map contributes luminance times alpha, about 0.25.
    p.onOriginal = false;
    p.effector.enabled = true;
    p.effector.field = Field::Map;
    p.effector.opacity = 1;
    CHECK(render(p, {source, {}, {}, source}, target) == Status::Ok);
    check(32, {0.5 + grey * grey, 0, 0, 1});
    check(44, {(0.5 + grey * grey) * edge, 0, 0, 1});
}

void straightAlpha() {
    straightDepth<std::uint8_t>(255, 128);
    straightDepth<std::uint16_t>(32768, 16384);
    straightDepth<float>(1, 0.5f);
}

void effectorBypass() {
    auto p = oneDot();
    p.shape = Shape::Star;
    p.color = {0.7f, 0.2f, 0.4f};
    p.size = 15;
    p.spacingX = p.spacingY = 18;
    p.randomX = p.randomAngle = 3;
    p.randomHue = 75;
    p.randomOpacity = 0.4;
    auto& e = p.effector;
    CHECK(!e.enabled && e.diameter == 200 && e.field == Field::Radial);
    CHECK(e.falloff == 1 && e.angle == 0);
    CHECK(!e.size && !e.opacity && !e.rotation && !e.hue && !e.saturation && !e.value);
    auto before = draw(p);
    Frame<> white(64, 64, {1, 1, 1, 1});
    Inputs images{{}, {}, {}, white.view()};
    e.x = e.y = 32;
    e.enabled = true;
    for (auto field : {Field::Map, Field::Radial, Field::RadialMirror,
                       Field::Linear, Field::LinearMirror}) {
        e.field = field;
        CHECK(draw(p, images).pixels == before.pixels);
    }
    e.field = Field::Radial;
    e.size = 2;
    e.opacity = -0.8;
    e.rotation = 120;
    e.hue = 180;
    e.saturation = 1;
    e.value = -0.2;
    CHECK(draw(p, images).pixels != before.pixels);
    e.enabled = false;
    CHECK(draw(p, images).pixels == before.pixels);
    e.enabled = true;
    e.diameter = 0;
    CHECK(draw(p, images).pixels == before.pixels);
    e.diameter = 200;
    e.field = Field::Map;
    CHECK(draw(p).pixels == before.pixels);
}

void effectorFields() {
    auto p = oneDot();
    p.opacity = 0.25;
    auto& e = p.effector;
    e.enabled = true;
    e.diameter = 64;
    e.opacity = 0.5;
    auto weight = [&](double dx, double dy = 0) {
        e.x = p.centerX - dx;
        e.y = p.centerY - dy;
        return (draw(p).alpha(32, 32) - p.opacity) / e.opacity;
    };
    // Smoothstep at 1, 3/4, 1/2, 1/4 and 0 respectively.
    near(weight(0), 1);
    near(weight(8), 0.84375);
    near(weight(0, -16), 0.5);
    near(weight(24), 0.15625);
    near(weight(32), 0);
    e.falloff = 0.5;
    near(weight(16), 1);
    near(weight(24), 0.5);
    e.falloff = 0;
    near(weight(31.99), 1);
    near(weight(32), 0);
    e.falloff = 1;
    e.field = Field::RadialMirror;
    near(weight(0), 0);
    near(weight(8), 0.5);
    near(weight(-16), 1);
    near(weight(0, 24), 0.5);
    near(weight(40), 0);
    e.field = Field::Linear;
    near(weight(-48), 1);
    near(weight(-16, 80), 0.84375);
    near(weight(0), 0.5);
    near(weight(16), 0.15625);
    near(weight(32), 0);
    e.angle = 90;
    near(weight(16), 0.5);
    near(weight(0, -16), 0.84375);
    e.field = Field::LinearMirror;
    near(weight(32), 1);
    near(weight(0, -8), 0.84375);
    near(weight(0, 8), 0.84375);
    near(weight(0, 40), 0);
    // cos(90 degrees) rounding must not turn an exact hard boundary on.
    e.falloff = 0;
    near(weight(-128, 32), 0);
    e.field = Field::Linear;
    near(weight(-128, 32), 0);
}

void effectorMap() {
    auto p = oneDot();
    p.shape = Shape::Custom;
    p.sizeMode = SizeMode::Alpha;
    p.mask = Mask::Layer;
    p.color = {0, 1, 0};
    p.opacity = 0.25;
    auto& e = p.effector;
    e.enabled = true;
    e.field = Field::Map;
    e.opacity = 1;
    e.x = e.y = 10;
    Frame<> source(64, 64, {0.5f, 0, 0, 0});
    Frame<> shape(4, 4, {0.5f, 0.5f, 0, 0});
    Frame<> mask(64, 64, {0.8f, 0, 0, 0});
    Frame<> map(2, 2, {0.5f, 0.5f, 0, 0});
    Inputs inputs{source.view(), shape.view(), mask.view(), map.view(31, 31)};
    // The whole point takes the map value at its center, including samples
    // far beyond the two-pixel map tile. The stamp and mask still multiply it.
    auto out = draw(p, inputs);
    near(out.alpha(32, 32), (0.25 + 0.5 * 0.2126) * 0.5 * 0.8);
    near(out.at(40, 32)[2], out.alpha(32, 32));
    near(out.at(40, 32)[1], 0);
    near(out.alpha(48, 32), 0);
    // Map animation and a change to stamp RGB without changing stamp alpha.
    for (auto& pixel : map.pixels) pixel = {0.5f, 0.5f, 0.5f, 0.5f};
    for (auto& pixel : shape.pixels) pixel = {0.5f, 0, 0, 0.5f};
    auto animated = draw(p, inputs);
    near(animated.alpha(32, 32), 0.75 * 0.5 * 0.8);
    near(animated.at(32, 32)[3], 0);
    e.diameter = 0;
    near(draw(p, inputs).alpha(32, 32), 0.25 * 0.5 * 0.8);

    // An integer-depth map cropped around the downsampled center. The two
    // left and right input columns interpolate at the dot's exact position.
    e.diameter = 64;
    Frame<std::uint8_t> map8(2, 2, {255, 255, 255, 255});
    Frame<std::uint16_t> map16(2, 2, {32768, 32768, 32768, 32768});
    for (int y = 0; y < 2; ++y) {
        map8.at(1, y) = {};
        map16.at(1, y) = {};
    }
    for (auto view : {map8.view(15, 15), map16.view(15, 15)}) {
        inputs.map = view;
        near(draw(p, inputs, 32, 32, {0.5, 0.5}).alpha(16, 16), 0.75 * 0.5 * 0.8);
    }
}

void translatedMap() {
    auto p = oneDot();
    p.size = 10;
    p.opacity = 0;
    auto& e = p.effector;
    e.enabled = true;
    e.field = Field::Map;
    e.opacity = 1;
    e.x = e.y = 32;
    Control c;
    c.layerWidth = c.layerHeight = 64;
    Frame<> tex(4,4,{1,1,1,1});
    Inputs images{{},{},{},tex.view(30,30)};
    near(draw(p, images, 64,64,c).alpha(32,32),1);
    e.x = 34;
    near(draw(p, images, 8,8,c,28,28).alpha(4,4),0.5);
    e.x = 35;
    near(mass(draw(p, images, 64,64,c)),0);
    e.x = e.y = 0; // (0,0) is a real position, not an automatic center sentinel.
    images.map = tex.view(62,62);
    near(draw(p, images, 64,64,c).alpha(32,32),1);
    c.scaleX = c.scaleY = 0.5;
    images.map = tex.view(30,30);
    near(draw(p, images, 32,32,c).alpha(16,16),1);
    near(p.centerX,32);
    near(p.centerY,32);
}

void effectorChannels() {
    auto p = oneDot();
    p.size = 24;
    p.shape = Shape::Star;
    p.opacity = 0.625;
    p.color = {0.5f, 0.25f, 0.25f}; // HSV 0, 0.5, 0.5
    p.angle = -17;
    p.gridAngle = 30;
    // Each full-strength channel should match editing just that one base
    // value. Checking every pixel also catches unintended center shifts.
    auto check = [&](double Effector::*member, double value, Params expected) {
        auto active = p;
        active.effector.enabled = true;
        active.effector.x = active.effector.y = 32;
        active.effector.*member = value;
        auto actual = draw(active);
        auto wanted = draw(expected);
        for (int y = 0; y < actual.h; ++y)
            for (int x = 0; x < actual.w; ++x)
                for (int c = 0; c < 4; ++c)
                    near(actual.at(x, y)[c], wanted.at(x, y)[c]);
    };
    auto ref = p;
    ref.size = 36;
    check(&Effector::size, 0.5, ref);
    ref.size = 0;
    check(&Effector::size, -1.5, ref);
    ref = p;
    ref.opacity = 1;
    check(&Effector::opacity, 0.8, ref);
    ref.opacity = 0;
    check(&Effector::opacity, -0.9, ref);
    ref = p;
    ref.color = {0.25f, 0.5f, 0.25f};
    check(&Effector::hue, 480, ref);
    ref.color = {0.25f, 0.25f, 0.5f};
    check(&Effector::hue, -120, ref);
    ref.color = {0.5f, 0, 0};
    check(&Effector::saturation, 0.9, ref);
    ref.color = {0.5f, 0.5f, 0.5f};
    check(&Effector::saturation, -0.9, ref);
    ref.color = {1, 0.5f, 0.5f};
    check(&Effector::value, 0.9, ref);
    ref.color = {0, 0, 0};
    check(&Effector::value, -0.9, ref);
    for (auto rotation : {Rotation::Default, Rotation::TowardCenter, Rotation::Fixed}) {
        p.rotation = rotation;
        ref = p;
        ref.angle -= 40;
        check(&Effector::rotation, -40, ref);
    }
    // Raising opacity must work even if the original points were invisible.
    p.opacity = 0;
    ref = p;
    ref.opacity = 0.25;
    check(&Effector::opacity, 0.25, ref);
}

void effectorSampling() {
    auto p = oneDot();
    p.size = 24;
    p.opacity = 0.75;
    auto& e = p.effector;
    e.enabled = true;
    e.x = 16;
    e.y = 32;
    e.diameter = 64;
    e.opacity = -0.5;
    e.size = 2;
    e.hue = 120;
    p.color = {1, 0, 0};
    // 50% weight changes diameter to 48 and red to yellow. A tile that
    // misses the entire original shape must still include the enlarged dot.
    auto full = draw(p);
    near(full.alpha(52, 32), 0.5);
    near(full.at(52, 32)[1], 0.5);
    near(full.at(52, 32)[2], 0.5);
    near(full.at(52, 32)[3], 0);
    auto tile = draw(p, {}, 12, 16, {}, 50, 24);
    for (int y = 0; y < tile.h; ++y)
        for (int x = 0; x < tile.w; ++x)
            CHECK(tile.at(x, y) == full.at(x + 50, y + 24));
    for (int step : {2, 4}) {
        auto preview = draw(p, {}, 64 / step, 64 / step, {1.0/step, 1.0/step});
        near(preview.alpha(48 / step, 32 / step), 0.5);
        near(preview.alpha(60 / step, 32 / step), 0);
    }
    // Sub-step animation must be continuous and revisiting a frame exact.
    e.x += 0.01;
    auto a = draw(p);
    CHECK(a.alpha(32, 32) < full.alpha(32, 32));
    near(a.alpha(32, 32), 0.5 - 0.5 * 1.5 * 0.01 / 32, 1e-6);
    e.x = -55;
    near(draw(p).alpha(32, 32), 0.75);
    e.x = 16;
    CHECK(draw(p).pixels == full.pixels);
    p.mask = Mask::Default;
    Frame<> source(64, 64, {0.5f, 0, 0, 0});
    auto reference = draw(p, {source.view()});
    integerDepth<std::uint8_t>(p, reference, 255);
    integerDepth<std::uint16_t>(p, reference, 32768);

    // At +1000% and full weight the radius becomes 132 layer pixels.
    // Even this distant, nonuniformly scaled ROI must include the center dot.
    p.mask = Mask::None;
    e.x = 32;
    e.size = 10;
    auto edge = draw(p, {}, 16, 8, {0.5, 0.25}, 74, 4);
    near(edge.alpha(2, 4), 0.25);
    near(edge.alpha(14, 4), 0);
}

void concurrentFrames() {
    Frame<> shared(192,128);
    for (int y=0; y<shared.h; ++y)
        for (int x=0; x<shared.w; ++x) {
            float a = (1 + (x+3*y)%17)/18.f;
            shared.at(x,y) = {a,a*.75f,a*.5f,a*.2f};
        }
    const Inputs in{shared.view(),shared.view(),shared.view(),shared.view()};
    auto frame = [&](int n) {
        Params p;
        p.seed = 123+n;
        p.shape = Shape(n%6+1);
        p.spacingX = 9.1;
        p.spacingY = 15.25;
        p.gridAngle = n*11.47;
        p.randomAngle = 92;
        p.randomSize = .44;
        p.mask = Mask::Layer;
        p.sizeMode = SizeMode(n%3+1);
        auto& e = p.effector;
        e.enabled = true;
        e.field = Field(n%5+1);
        e.x = 92+n;
        e.y = 62;
        e.size = 1.42;
        e.hue = 75;
        return draw(p,in,192,128,{1,1,nullptr,nullptr,192,128}).pixels;
    };
    std::vector<decltype(frame(0))> baseline;
    for (int n=0;n<18;++n) baseline.push_back(frame(n));
    std::vector<std::future<void>> workers;
    for (int i=0;i<8;++i)
        workers.push_back(std::async(std::launch::async,[&,i] {
            for (int t=0;t<18;++t) {
                int n=(t*7+i*3)%18;
                CHECK(frame(n)==baseline[n]);
            }
        }));
    for (auto& worker:workers) worker.get();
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
        {"Opaque and translucent periodic byte composites match full raster", periodicOriginal},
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
        {"MFR eight workers, shared inputs and shuffled frames", concurrentFrames},
        {"T12 ARGB 8/16/32 and negative row stride", depths},
        {"T05/T09/T12/T15 straight ARGB, blue edges and white matte", straightAlpha},
        {"T15 effector defaults, bypass and missing map", effectorBypass},
        {"T15 radial and linear fields, mirrors and falloff", effectorFields},
        {"T15/T16 independent map, source, mask and shape", effectorMap},
        {"T18/T19 translated map, cropped input, zero position and preview", translatedMap},
        {"T16 independent size, opacity, rotation and HSV offsets", effectorChannels},
        {"T17 animated field, enlarged ROI, previews and depths", effectorSampling}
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
