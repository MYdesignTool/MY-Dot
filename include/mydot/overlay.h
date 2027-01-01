#pragma once

#include "mydot/render.h"
#include <vector>

namespace mydot::overlay {

struct Point { double x = 0, y = 0; };
struct Rect { double left = 0, top = 0, right = 0, bottom = 0; };

// The host converts full-resolution layer positions to panel pixels and back.
// Conversions can fail, e.g. for a collapsed transform.
struct View {
    void* context;
    bool (*toView)(void*, Point layer, Point& view);
    bool (*toLayer)(void*, Point view, Point& layer);
};

enum class Handle { None, Center, Positive, Negative, Angle };
enum class Guide { Range, Peak, Axis, Direction, Map };
struct Line { Guide kind; std::vector<Point> points; };
struct Knob { Handle kind; Point point; };
struct Geometry {
    std::vector<Line> lines;
    std::vector<Knob> knobs;
};

// For Map, pass the actual sample rectangle in layer coordinates, or {} when
// no source is selected. Geometry and pointer events use panel pixels.
Geometry build(const Effector&, const View&, double layerWidth, double layerHeight, Rect map = {});
Handle hit(const Geometry&, Point mouse);

// Value state only. Fits the four pointer-sized continuation slots on Win64.
struct Drag {
    Handle handle = Handle::None;
    Field field = Field::Radial;
    Point offset{};
    double value = 0;
};
bool begin(const Effector&, const View&, const Geometry&, Point mouse, Drag&);
bool drag(const Drag&, const View&, Point mouse, Effector& current);

} // namespace mydot::overlay
