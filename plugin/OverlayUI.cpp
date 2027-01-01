#ifndef _WINDOWS
#define _WINDOWS
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define PF_DEEP_COLOR_AWARE 1
#include "AEConfig.h"
#include "entry.h"
#include "OverlayUI.h"
#include "AE_EffectCB.h"
#include "AE_EffectSuites.h"
#include "AE_GeneralPlug.h"
#include "adobesdk/DrawbotSuite.h"
#include "mydot/overlay.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
#ifdef MYDOT_PANEL_PROBE
#include <cstdio>
#include <cstdlib>
#endif

namespace mydot {
namespace {
using overlay::Point;
using overlay::Handle;
using overlay::Guide;

template<class T> class UISuite {
    SPBasicSuite* sp;
    const char* name;
    int version;
    const void* ptr = nullptr;
public:
    UISuite(PF_InData* in, const char* key, int v) : sp(in->pica_basicP), name(key), version(v) {
        if (sp->AcquireSuite(key, v, &ptr) || !ptr) throw PF_Err(PF_Err_INVALID_CALLBACK);
    }
    UISuite(const UISuite&) = delete;
    UISuite& operator=(const UISuite&) = delete;
    ~UISuite() { sp->ReleaseSuite(name, version); }
    const T* operator->() const { return static_cast<const T*>(ptr); }
};

constexpr double one = 65536.0;
bool fixed(double x, PF_Fixed& result) {
    double v = std::round(x * one);
    if (!std::isfinite(v) || v < std::numeric_limits<PF_Fixed>::min() ||
        v > std::numeric_limits<PF_Fixed>::max()) return false;
    result = static_cast<PF_Fixed>(v);
    return true;
}

// Layer coordinates are full-resolution pixels. AE's frame coordinates already
// include the viewer pan, zoom and pixel aspect correction.
struct Panel {
    PF_InData* in;
    PF_EventExtra* event;
    bool comp;
    bool invertible() const {
        const auto& cb = event->cbs;
        if (!cb.source_to_frame || !cb.frame_to_source) return false;
        if (!comp) return true;
        if (!cb.layer_to_comp || !cb.comp_to_layer) return false;
        if (!cb.get_comp2layer_xform) return true;
        A_long exists = 0;
        PF_FloatMatrix matrix{};
        return !cb.get_comp2layer_xform(cb.refcon, event->contextH, in->current_time,
                                          in->time_scale, &exists, &matrix) && exists;
    }
    static bool convert(void* ctx, Point from, Point& to, bool inverse) {
        auto& p = *static_cast<Panel*>(ctx);
        PF_FixedPoint pt{};
        if (!fixed(from.x, pt.x) || !fixed(from.y, pt.y)) return false;
        auto& cb = p.event->cbs;
        auto h = p.event->contextH;
        if (inverse && cb.frame_to_source(cb.refcon, h, &pt)) return false;
        if (p.comp) {
            auto transform = inverse ? cb.comp_to_layer : cb.layer_to_comp;
            if (transform(cb.refcon, h, p.in->current_time, p.in->time_scale, &pt)) return false;
        }
        if (!inverse && cb.source_to_frame(cb.refcon, h, &pt)) return false;
        to = {pt.x/one, pt.y/one};
        return true;
    }
    overlay::View view() {
        return {this, [](void* c, Point p, Point& q) { return convert(c,p,q,false); },
                      [](void* c, Point p, Point& q) { return convert(c,p,q,true); }};
    }
};

// PF_Cmd_EVENT does not supply layer pixels. Ask only for E07 metadata in
// DRAW, never check out an image or force a render while hit testing.
overlay::Rect mapRect(PF_InData* in_data, PF_ParamIndex index, const Effector& e) {
    if (!in_data->global_data || !(e.diameter > 0)) return {};
    auto* data = static_cast<AEGP_PluginID*>(PF_LOCK_HANDLE(in_data->global_data));
    if (!data) return {};
    const auto id = *data;
    PF_UNLOCK_HANDLE(in_data->global_data);

    UISuite<AEGP_PFInterfaceSuite1> pf(in_data,kAEGPPFInterfaceSuite,kAEGPPFInterfaceSuiteVersion1);
    UISuite<AEGP_EffectSuite4> effects(in_data,kAEGPEffectSuite,kAEGPEffectSuiteVersion4);
    UISuite<AEGP_StreamSuite6> streams(in_data,kAEGPStreamSuite,kAEGPStreamSuiteVersion6);
    UISuite<AEGP_LayerSuite9> layers(in_data,kAEGPLayerSuite,kAEGPLayerSuiteVersion9);
    UISuite<AEGP_ItemSuite9> items(in_data,kAEGPItemSuite,kAEGPItemSuiteVersion9);

    AEGP_EffectRefH effect = nullptr;
    AEGP_StreamRefH stream = nullptr;
    AEGP_StreamValue2 value{};
    const A_Time now{in_data->current_time, in_data->time_scale};
    if (pf->AEGP_GetNewEffectForEffect(id, in_data->effect_ref, &effect)) return {};
    AEGP_LayerIDVal source = AEGP_LayerIDVal_NONE;
    if (!streams->AEGP_GetNewEffectStreamByIndex(id, effect, index, &stream)) {
        if (!streams->AEGP_GetNewStreamValue(id, stream, AEGP_LTimeMode_LayerTime, &now, FALSE, &value)) {
            source = value.val.layer_id;
            streams->AEGP_DisposeStreamValue(&value);
        }
        streams->AEGP_DisposeStream(stream);
    }
    effects->AEGP_DisposeEffect(effect);
    if (source == AEGP_LayerIDVal_NONE) return {};

    AEGP_LayerH owner = nullptr, map = nullptr;
    AEGP_CompH comp = nullptr;
    AEGP_ItemH item = nullptr;
    A_long w = 0, h = 0;
    if (pf->AEGP_GetEffectLayer(in_data->effect_ref, &owner) || !owner ||
        layers->AEGP_GetLayerParentComp(owner, &comp) || !comp ||
        layers->AEGP_GetLayerFromLayerID(comp, source, &map) || !map) return {};
    AEGP_ObjectType type{};
    if (layers->AEGP_GetLayerObjectType(map, &type)) return {};
    if (type == AEGP_ObjectType_VECTOR || type == AEGP_ObjectType_TEXT) {
        UISuite<AEGP_CompSuite11> comps(in_data,kAEGPCompSuite,kAEGPCompSuiteVersion11);
        if (comps->AEGP_GetItemFromComp(comp,&item)) return {};
    } else if (type != AEGP_ObjectType_AV || layers->AEGP_GetLayerSourceItem(map,&item)) return {};
    if (!item || items->AEGP_GetItemDimensions(item,&w,&h) || w <= 0 || h <= 0) return {};
    const double left = e.mapOffsetX(in_data->width), top = e.mapOffsetY(in_data->height);
    return {left,top,left+w,top+h};
}

constexpr DRAWBOT_ColorRGBA cyan{48/255.f,218/255.f,1,1}, gold{1,210/255.f,67/255.f,1},
                            orange{1,119/255.f,66/255.f,1}, ink{0.025f,0.055f,0.10f,0.92f};

template<class Ref> struct Object {
    const DRAWBOT_SupplierSuite1* api;
    Ref ref = nullptr;
    ~Object() { if (ref) api->ReleaseObject(reinterpret_cast<DRAWBOT_ObjectRef>(ref)); }
};

void ensure(SPErr err) { if (err) throw PF_Err(PF_Err_INVALID_CALLBACK); }

// Guides are drawn in two passes so they remain visible on white, black and
// checkerboard areas. Knob sizes stay in panel pixels at any layer scale.
bool draw(PF_InData* in, PF_ContextH context, const overlay::Geometry& g) {
    if (g.knobs.empty() && g.lines.empty()) return false;
    UISuite<PF_EffectCustomUISuite2> ui(in,kPFEffectCustomUISuite,kPFEffectCustomUISuiteVersion2);
    UISuite<DRAWBOT_DrawbotSuite1> drawing(in,kDRAWBOT_DrawSuite,kDRAWBOT_DrawSuite_Version1);
    UISuite<DRAWBOT_SupplierSuite1> supply(in,kDRAWBOT_SupplierSuite,kDRAWBOT_SupplierSuite_Version1);
    UISuite<DRAWBOT_SurfaceSuite2> surface(in,kDRAWBOT_SurfaceSuite,kDRAWBOT_SurfaceSuite_Version2);
    UISuite<DRAWBOT_PathSuite1> path(in,kDRAWBOT_PathSuite,kDRAWBOT_PathSuite_Version1);
    DRAWBOT_DrawRef ref = nullptr;
    DRAWBOT_SupplierRef supplier = nullptr;
    DRAWBOT_SurfaceRef canvas = nullptr;
    if (ui->PF_GetDrawingReference(context, &ref) || !ref ||
        drawing->GetSupplier(ref, &supplier) || !supplier ||
        drawing->GetSurface(ref, &canvas) || !canvas) return false;

    const auto* api = supply.operator->();
    Object<DRAWBOT_PenRef> outline{api};
    ensure(supply->NewPen(supplier,&ink,3.5f,&outline.ref));
    for (const auto& line : g.lines) {
        if (line.points.size() < 2) continue;
        Object<DRAWBOT_PathRef> shape{api};
        Object<DRAWBOT_PenRef> pen{api};
        const auto& color = line.kind == Guide::Range ? cyan :
                            line.kind == Guide::Direction ? orange : gold;
        ensure(supply->NewPen(supplier,&color,1.5f,&pen.ref));
        ensure(supply->NewPath(supplier,&shape.ref));
        bool first = true;
        for (auto pt : line.points) {
            auto command = first ? path->MoveTo : path->LineTo;
            ensure(command(shape.ref, float(pt.x), float(pt.y)));
            first = false;
        }
        ensure(surface->StrokePath(canvas,outline.ref,shape.ref));
        ensure(surface->StrokePath(canvas,pen.ref,shape.ref));
    }
    for (const auto& knob : g.knobs) {
        const float x = float(knob.point.x), y = float(knob.point.y);
        Object<DRAWBOT_PathRef> shape{api};
        Object<DRAWBOT_BrushRef> fill{api};
        const auto& color = knob.kind == Handle::Center ? gold : knob.kind == Handle::Angle ? orange : cyan;
        ensure(supply->NewBrush(supplier,&color,&fill.ref));
        ensure(supply->NewPath(supplier,&shape.ref));
        if (knob.kind == Handle::Center) {
            const DRAWBOT_PointF32 center{x,y};
            ensure(path->AddArc(shape.ref,&center,5,0,360));
        } else if (knob.kind == Handle::Angle) {
            ensure(path->MoveTo(shape.ref,x,y-6));
            ensure(path->LineTo(shape.ref,x+6,y));
            ensure(path->LineTo(shape.ref,x,y+6));
            ensure(path->LineTo(shape.ref,x-6,y));
            ensure(path->LineTo(shape.ref,x,y-6));
        } else {
            const DRAWBOT_RectF32 square{x-4,y-4,8,8};
            ensure(path->AddRect(shape.ref,&square));
        }
        ensure(surface->StrokePath(canvas,outline.ref,shape.ref));
        ensure(surface->FillPath(canvas,fill.ref,shape.ref,kDRAWBOT_FillType_Default));
    }
    return true;
}

bool writeValue(PF_ParamDef* params[], const OverlayIndices& ix, Handle handle,
                const Effector& e) {
    PF_ParamDef* target;
    if (handle == Handle::Center) {
        target = params[ix.position];
        auto& point = target->u.td;
        PF_Fixed x{}, y{};
        if (!fixed(e.x,x) || !fixed(e.y,y) ||
            (point.x_value == x && point.y_value == y)) return false;
        point.x_value = x;
        point.y_value = y;
    } else if (handle == Handle::Angle) {
        target = params[ix.angle];
        PF_Fixed angle{};
        if (!fixed(e.angle,angle) || target->u.ad.value == angle) return false;
        target->u.ad.value = angle;
    } else if (handle == Handle::Positive || handle == Handle::Negative) {
        target = params[ix.diameter];
        auto& slider = target->u.fs_d;
        double value = std::clamp(e.diameter, double(slider.valid_min), double(slider.valid_max));
        if (!std::isfinite(value) || slider.value == value) return false;
        slider.value = value;
    } else return false;
    // Native change flags preserve AE's undo, keyframing and cache behavior.
    target->uu.change_flags |= PF_ChangeFlag_CHANGED_VALUE;
    return true;
}

Point mouse(PF_Point p) { return {double(p.h), double(p.v)}; }

#ifdef MYDOT_PANEL_PROBE
#include "PanelProbe.inl"
#endif

} // namespace

PF_Err registerOverlay(PF_InData* in) {
    PF_CustomUIInfo info{};
    info.events = PF_CustomEFlag_COMP | PF_CustomEFlag_LAYER;
    return in->inter.register_ui(in->effect_ref, &info);
}

PF_Err overlayEvent(PF_InData* in, PF_OutData* out, PF_ParamDef* params[],
                    PF_EventExtra* event, const OverlayIndices& ix) {
    if (!event || !event->contextH || !*event->contextH || !params) return PF_Err_NONE;
    const auto type = event->e_type;
    if (type != PF_Event_DRAW && type != PF_Event_DO_CLICK && type != PF_Event_DRAG &&
        type != PF_Event_ADJUST_CURSOR) return PF_Err_NONE;
    const auto window = (*event->contextH)->w_type;
    if (window != PF_Window_COMP && window != PF_Window_LAYER) return PF_Err_NONE;

    auto& click = event->u.do_click;
    const bool dragging = type == PF_Event_DRAG || (type == PF_Event_DO_CLICK && click.send_drag);
    if (!params[ix.enabled]->u.bd.value || (!dragging && (event->evt_in_flags & PF_EI_DONT_DRAW))) {
#ifdef MYDOT_PANEL_PROBE
        if (type == PF_Event_DRAW && !params[ix.enabled]->u.bd.value)
            probePanel(window == PF_Window_COMP, {}, {}, {}, false);
#endif
        if (dragging) click.send_drag = FALSE;
        return PF_Err_NONE;
    }
    Panel panel{in,event,window == PF_Window_COMP};
    if (!panel.invertible()) return PF_Err_NONE;
    const auto view = panel.view();
    // PF_Cmd_EVENT supplies full-resolution point values even at half/quarter
    // preview resolution. Only the render checkout needs downsample correction.
    const auto& pos = params[ix.position]->u.td;
    Effector e;
    e.enabled = true;
    e.x = pos.x_value / one;
    e.y = pos.y_value / one;
    e.diameter = params[ix.diameter]->u.fs_d.value;
    e.angle = params[ix.angle]->u.ad.value / one;
    e.falloff = params[ix.falloff]->u.fs_d.value / 100;
    e.field = Field(params[ix.mode]->u.pd.value);

    // No allocated drag state: AE owns these four slots for the life of the gesture.
    overlay::Drag state{};
    static_assert(std::is_trivially_copyable_v<overlay::Drag> &&
                  sizeof(state) <= sizeof(click.continue_refcon));
    if (dragging) {
        std::memcpy(&state, click.continue_refcon, sizeof(state));
        click.send_drag = FALSE;
        if (state.field != e.field || state.handle == Handle::None) return PF_Err_NONE;
        event->evt_out_flags |= PF_EO_HANDLED_EVENT;
        click.send_drag = !click.last_time;
        if (overlay::drag(state,view,mouse(click.screen_point),e) &&
            writeValue(params,ix,state.handle,e)) {
            event->evt_out_flags |= PF_EO_ALWAYS_UPDATE;
            out->out_flags |= PF_OutFlag_REFRESH_UI;
            UISuite<PFAppSuite6> app(in,kPFAppSuite,kPFAppSuiteVersion6);
            if (!app->PF_InvalidateRect(event->contextH,nullptr)) event->evt_out_flags |= PF_EO_UPDATE_NOW;
        }
        return PF_Err_NONE;
    }

    overlay::Rect map{};
    if (type == PF_Event_DRAW && e.field == Field::Map) map = mapRect(in,ix.map,e);
    const auto g = overlay::build(e,view,in->width,in->height,map);
    if (type == PF_Event_DRAW) {
        if (draw(in,event->contextH,g)) event->evt_out_flags |= PF_EO_HANDLED_EVENT;
#ifdef MYDOT_PANEL_PROBE
        probePanel(panel.comp,view,e,g,(event->evt_out_flags & PF_EO_HANDLED_EVENT) != 0);
#endif
    } else if (type == PF_Event_ADJUST_CURSOR) {
        auto& hover = event->u.adjust_cursor;
        const auto handle = overlay::hit(g,mouse(hover.screen_point));
        if (handle != Handle::None) {
            hover.set_cursor = handle == Handle::Center ? PF_Cursor_DRAG_CENTER :
                               handle == Handle::Angle ? PF_Cursor_CROSS_ROTATE : PF_Cursor_SCALE_DIAG_LR;
            event->evt_out_flags |= PF_EO_HANDLED_EVENT;
        }
    } else if (overlay::begin(e,view,g,mouse(click.screen_point),state)) {
        std::memcpy(click.continue_refcon,&state,sizeof(state));
        click.send_drag = TRUE;
        event->evt_out_flags |= PF_EO_HANDLED_EVENT;
    }
    return PF_Err_NONE;
}

} // namespace mydot
