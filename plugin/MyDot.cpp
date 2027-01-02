#ifndef _WINDOWS
#define _WINDOWS
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define PF_DEEP_COLOR_AWARE 1
#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectSuites.h"
#include "AE_GeneralPlug.h"
#include "AE_Macros.h"
#include "Param_Utils.h"
#include <Windows.h>
#ifdef MYDOT_QA
#include "RenderTrace.h"
#endif

#include "MyDotVersion.h"
#include "OverlayUI.h"
#include "mydot/render.h"
#include "AE_EffectGPUSuites.h"
#include "gpu/Device.h"
#include "SourceCache.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
using namespace mydot;

static_assert(MYDOT_VERSION == PF_VERSION(0, 1, 0, PF_Stage_DEVELOP, MYDOT_BUILD));
static_assert(MYDOT_FLAGS == (PF_OutFlag_CUSTOM_UI | PF_OutFlag_I_DO_DIALOG |
                             PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_SEND_UPDATE_PARAMS_UI |
                             PF_OutFlag_USE_OUTPUT_EXTENT));
static_assert(MYDOT_FLAGS2 == (PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE |
                              PF_OutFlag2_SUPPORTS_GPU_RENDER_F32 |
                              PF_OutFlag2_SUPPORTS_THREADED_RENDERING |
                              PF_OutFlag2_PARAM_GROUP_START_COLLAPSED_FLAG));
static_assert(sizeof(PF_Pixel) == 4 && sizeof(PF_Pixel16) == 8 && sizeof(PF_PixelFloat) == 16);

// AE array positions. Persistent disk IDs below are independent of position.
enum Index {
    Input, S01, S02, S03, S04, S05, S07, S08, S09,
    G02, G03, G04, G06, H01, H02, M01, M02, M04, B01,
    RandomGroup, R03, R04, R06, R07, R08, R09, R10, R11, R12, RandomEnd,
    EffectorGroup, E01, E02, E03, E04, E05, E06, E07, E09, E11, E12, E13, E14, E15, EffectorEnd,
    Count
};

void check(PF_Err err) {
    if (err) throw err;
}

template<class T>
class Suite {
    SPBasicSuite* basic_;
    const char* name_;
    int version_;
    const void* suite_ = nullptr;
public:
    Suite(PF_InData* in, const char* name, int version)
        : basic_(in->pica_basicP), name_(name), version_(version) {
        if (basic_->AcquireSuite(name, version, &suite_) || !suite_)
            throw PF_Err(PF_Err_INVALID_CALLBACK);
    }
    Suite(const Suite&) = delete;
    Suite& operator=(const Suite&) = delete;
    ~Suite() { basic_->ReleaseSuite(name_, version_); }
    const T* operator->() const { return static_cast<const T*>(suite_); }
};

// Legacy Windows AE controls expect native multibyte text. Avoid lossy
// substitution on Windows installations without a Chinese-capable code page.
struct Label {
    char value[128]{};
    Label(const wchar_t* zh, const char* en) {
        const UINT cp = GetOEMCP();
        if ((cp != 936 && cp != CP_UTF8) ||
            !WideCharToMultiByte(cp, 0, zh, -1, value, sizeof(value), nullptr, nullptr)) {
            strcpy_s(value, en);
        }
    }
    operator const char*() const { return value; }
};

PF_Err setupParams(PF_InData* in_data, PF_OutData* out) {
    static const Label shapes(L"圆形|矩形|圆角矩形|十字|星星|自定义形状",
                              "Circle|Rectangle|Rounded Rectangle|Cross|Star|Custom Shape");
    static const Label rotations(L"默认|指向中心|固定角度", "Default|Toward Center|Fixed Angle");
    static const Label modes(L"固定大小|源图亮度|源图 Alpha", "Fixed|Source Luminance|Source Alpha");
    static const Label masks(L"默认|无|图层", "Default|None|Layer");
    static const Label fields(L"使用自定义贴图|径向|径向镜面|线性|线性镜面",
                              "Custom Map|Radial|Radial Mirror|Linear|Linear Mirror");
    constexpr auto watch = PF_ParamFlag_SUPERVISE;
    constexpr auto collapsed = PF_ParamFlag_START_COLLAPSED;
    constexpr auto percent = PF_ValueDisplayFlag_PERCENT;
    constexpr auto fine = PF_Precision_HUNDREDTHS;
    PF_ParamDef def{};

    PF_ADD_POPUPX(Label(L"形状", "Shape"), 6, 1, shapes, watch, 101);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"圆角半径", "Roundness"), 0, 100, 0, 100, 25, fine, percent, 0, 102);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    PF_ADD_LAYER(Label(L"自定义形状图层", "Custom Shape Layer"), PF_LayerDefault_NONE, 103);
    def = {};
    PF_ADD_COLOR(Label(L"颜色", "Color"), 255, 255, 255, 104);
    PF_ADD_FLOAT_SLIDERX(Label(L"大小", "Size"), 0, 30000, 0, 200, 10, fine, 0, 0, 105);
    def = {};
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"旋转", "Rotation"), 0, 107);
    PF_ADD_POPUPX(Label(L"旋转类型", "Rotation Type"), 3, 1, rotations, 0, 108);
    PF_ADD_FLOAT_SLIDERX(Label(L"不透明度", "Opacity"), 0, 100, 0, 100, 100, fine, percent, 0, 109);
    PF_ADD_FLOAT_SLIDERX(Label(L"距离 X", "Distance X"), 0.1f, 30000, 0.1f, 200, 20, fine, 0, 0, 202);
    PF_ADD_FLOAT_SLIDERX(Label(L"距离 Y", "Distance Y"), 0.1f, 30000, 0.1f, 200, 20, fine, 0, 0, 203);
    def = {};
    PF_ADD_POINT(Label(L"中心位置", "Center"), 50, 50, FALSE, 204);
    def = {};
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"全局旋转", "Global Rotation"), 0, 206);
    PF_ADD_POPUPX(Label(L"点大小模式", "Dot Size Mode"), 3, 1, modes, watch, 301);
    PF_ADD_CHECKBOXX(Label(L"反转采样", "Invert Sampling"), FALSE, 0, 302);
    PF_ADD_POPUPX(Label(L"遮罩", "Mask"), 3, 1, masks, watch, 401);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    // AE supplies the native source selector (M03) as part of this layer control.
    PF_ADD_LAYER(Label(L"遮罩图层", "Mask Layer"), PF_LayerDefault_NONE, 402);
    PF_ADD_CHECKBOXX(Label(L"反转遮罩", "Invert Mask"), FALSE, 0, 404);
    static const Label backgrounds(L"在透明上|在原图层上", "On Transparent|On Original Layer");
    PF_ADD_POPUPX(Label(L"背景", "Background"), 2, 1, backgrounds, 0, 601);

    PF_ADD_TOPICX(Label(L"随机化", "Randomization"), collapsed, 500);
    def = {};
    PF_ADD_SLIDER(Label(L"随机种子", "Random Seed"), -1000000, 1000000, 0, 1000, 0, 503);
    PF_ADD_FLOAT_SLIDERX(Label(L"大小", "Size"), 0, 100, 0, 100, 0, fine, percent, 0, 504);
    PF_ADD_FLOAT_SLIDERX(Label(L"旋转", "Rotation"), 0, 3600, 0, 180, 0, fine, 0, collapsed, 506);
    PF_ADD_FLOAT_SLIDERX(Label(L"不透明度", "Opacity"), 0, 100, 0, 100, 0, fine, percent, 0, 507);
    PF_ADD_FLOAT_SLIDERX(Label(L"距离 X", "Distance X"), 0, 30000, 0, 100, 0, fine, 0, 0, 508);
    PF_ADD_FLOAT_SLIDERX(Label(L"距离 Y", "Distance Y"), 0, 30000, 0, 100, 0, fine, 0, 0, 509);
    def = {};
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"H 色相", "H Hue"), 0, 510);
    PF_ADD_FLOAT_SLIDERX(Label(L"S 饱和度", "S Saturation"), 0, 100, 0, 100, 0, fine, percent, 0, 511);
    PF_ADD_FLOAT_SLIDERX(Label(L"V 明度", "V Value"), 0, 100, 0, 100, 0, fine, percent, 0, 512);
    def = {};
    PF_END_TOPIC(599);

    PF_ADD_TOPICX(Label(L"效果器", "Effector"), collapsed, 700);
    PF_ADD_CHECKBOXX(Label(L"启用效果器", "Enable Effector"), FALSE, watch, 701);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    PF_ADD_POINT(Label(L"位置", "Position"), 50, 50, FALSE, 702);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"大小 (作用直径)", "Field Diameter"), 0, 60000, 0, 2000, 200, fine, 0, 0, 703);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"角度", "Field Angle"), 0, 704);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"衰减", "Falloff"), 0, 100, 0, 100, 100, fine, percent, 0, 705);
    def = {};
    def.flags = watch;
    def.ui_flags = PF_PUI_DISABLED;
    PF_ADD_POPUP(Label(L"效果贴图", "Effector Map"), 5, 2, fields, 706);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    // E08 is the layer's native source selector, independent of M02 and S03.
    PF_ADD_LAYER(Label(L"自定义贴图", "Custom Map"), PF_LayerDefault_NONE, 707);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"网点大小", "Dot Size"), -100, 1000, -100, 100, 0, fine, percent, 0, 709);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"不透明度", "Opacity"), -100, 100, -100, 100, 0, fine, percent, 0, 711);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"旋转", "Rotation"), 0, 712);
    def = {};
    def.ui_flags = PF_PUI_DISABLED;
    def.flags = collapsed;
    PF_ADD_ANGLE(Label(L"H 色相", "H Hue"), 0, 713);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"S 饱和度", "S Saturation"), -100, 100, -100, 100, 0, fine, percent, 0, 714);
    PF_ADD_FLOAT_SLIDERX_DISABLED(Label(L"V 明度", "V Value"), -100, 100, -100, 100, 0, fine, percent, 0, 715);
    def = {};
    PF_END_TOPIC(799);
    out->num_params = Count;
    return mydot::registerOverlay(in_data);
}

void setupGlobal(PF_InData* in_data, PF_OutData* out) {
    out->my_version = MYDOT_VERSION;
    out->out_flags = MYDOT_FLAGS;
    out->out_flags2 = MYDOT_FLAGS2;

    // Only the UI needs the AEGP registration ID. No render data is shared.
    Suite<AEGP_UtilitySuite6> utility(in_data, kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6);
    AEGP_PluginID id{};
    check(utility->AEGP_RegisterWithAEGP(nullptr, MYDOT_NAME, &id));
    auto handle = PF_NEW_HANDLE(sizeof(id));
    if (!handle) throw PF_Err(PF_Err_OUT_OF_MEMORY);
    auto* data = static_cast<AEGP_PluginID*>(PF_LOCK_HANDLE(handle));
    if (!data) {
        PF_DISPOSE_HANDLE(handle);
        throw PF_Err(PF_Err_OUT_OF_MEMORY);
    }
    *data = id;
    PF_UNLOCK_HANDLE(handle);
    out->global_data = handle;
    SourceCache::configure(in_data,true);
}

void updateUI(PF_InData* in_data, PF_ParamDef* params[]) {
#ifdef MYDOT_QA
    long angles = 0, closed = 0;
    for (auto i : {S07,G06,R10,E04,E12,E13}) {
        if (params[i]->param_type == PF_Param_ANGLE) ++angles;
        if (params[i]->flags & PF_ParamFlag_COLLAPSE_TWIRLY) ++closed;
    }
    qa::record("controls",angles,closed,params[R06]->param_type==PF_Param_FLOAT_SLIDER,
               (params[R06]->flags & PF_ParamFlag_COLLAPSE_TWIRLY)!=0,0,0);
#endif
    Suite<PF_ParamUtilsSuite3> ui(in_data, kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3);
    const auto enable = [&](Index index, bool active) {
        PF_ParamDef copy = *params[index];
        if (active) copy.ui_flags &= ~PF_PUI_DISABLED;
        else copy.ui_flags |= PF_PUI_DISABLED;
        if (copy.ui_flags != params[index]->ui_flags)
            check(ui->PF_UpdateParamUI(in_data->effect_ref, index, &copy));
    };
    const bool rounded = params[S01]->u.pd.value == int(Shape::Rounded);
    const bool custom = params[S01]->u.pd.value == int(Shape::Custom);
    enable(S02, rounded);
    enable(S03, custom);
    enable(H02, params[H01]->u.pd.value != int(SizeMode::Fixed));
    enable(M02, params[M01]->u.pd.value == int(Mask::Layer));
    enable(M04, params[M01]->u.pd.value != int(Mask::None));
    const bool enabled = params[E01]->u.bd.value != 0;
    const auto field = Field(params[E06]->u.pd.value);
    for (Index i : {E03, E06, E09, E11, E12, E13, E14, E15}) enable(i, enabled);
    enable(E02, enabled);
    enable(E05, enabled && field != Field::Map);
    enable(E04, enabled && (field == Field::Linear || field == Field::LinearMirror));
    enable(E07, enabled && field == Field::Map);

    // PF_UpdateParamUI cannot change visibility in AE. Change only the two
    // affected stream flags, without adding entries to the user's undo stack.
    if (!in_data->global_data) return;
    auto* data = static_cast<AEGP_PluginID*>(PF_LOCK_HANDLE(in_data->global_data));
    if (!data) throw PF_Err(PF_Err_OUT_OF_MEMORY);
    const auto id = *data;
    PF_UNLOCK_HANDLE(in_data->global_data);
    Suite<AEGP_PFInterfaceSuite1> pf(in_data, kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1);
    Suite<AEGP_EffectSuite4> effects(in_data, kAEGPEffectSuite, kAEGPEffectSuiteVersion4);
    Suite<AEGP_StreamSuite6> streams(in_data, kAEGPStreamSuite, kAEGPStreamSuiteVersion6);
    Suite<AEGP_DynamicStreamSuite4> dynamic(in_data, kAEGPDynamicStreamSuite, kAEGPDynamicStreamSuiteVersion4);
    AEGP_EffectRefH effect = nullptr;
    check(pf->AEGP_GetNewEffectForEffect(id, in_data->effect_ref, &effect));
    const auto hide = [&](Index index, bool hidden) {
        AEGP_StreamRefH stream = nullptr;
        A_Err err = streams->AEGP_GetNewEffectStreamByIndex(id, effect, index, &stream);
        if (!err) {
            AEGP_DynStreamFlags flags{};
            err = dynamic->AEGP_GetDynamicStreamFlags(stream, &flags);
            if (!err && bool(flags & AEGP_DynStreamFlag_HIDDEN) != hidden)
                err = dynamic->AEGP_SetDynamicStreamFlag(stream, AEGP_DynStreamFlag_HIDDEN, FALSE, hidden);
            streams->AEGP_DisposeStream(stream);
        }
        return err;
    };
    auto err = hide(S02, !rounded);
    if (!err) err = hide(S03, !custom);
    effects->AEGP_DisposeEffect(effect);
    check(err);
}

// The old render selector supplies the scalar controls. SmartFX has to
// check out each one, and layer controls always need their own checkout.
class Value {
    PF_InData* in_;
    PF_ParamDef local_{};
public:
    const PF_ParamDef* def;
    Value(PF_InData* in, PF_ParamDef** supplied, Index index)
        : in_(in), def(supplied ? supplied[index] : &local_) {
        if (!supplied)
            check(PF_CHECKOUT_PARAM(in, index, in->current_time, in->time_step, in->time_scale, &local_));
    }
    ~Value() { if (def == &local_) PF_CHECKIN_PARAM(in_, &local_); }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
};

double scale(PF_RationalScale s) {
    return s.num > 0 && s.den ? double(s.num) / s.den : 1.0;
}

Params readParams(PF_InData* in, PF_ParamDef** supplied) {
    Suite<PF_ColorParamSuite1> colors(in, kPFColorParamSuite, kPFColorParamSuiteVersion1);
    Suite<PF_AngleParamSuite1> angles(in, kPFAngleParamSuite, kPFAngleParamSuiteVersion1);
    Suite<PF_PointParamSuite1> points(in, kPFPointParamSuite, kPFPointParamSuiteVersion1);
    auto get = [&](Index i) { return Value(in, supplied, i); };
    auto slider = [&](Index i) { return get(i).def->u.fs_d.value; };
    auto menu = [&](Index i) { return get(i).def->u.pd.value; };
    auto on = [&](Index i) { return get(i).def->u.bd.value != 0; };
    auto point = [&](Index i, double& x, double& y) {
        A_FloatPoint v{};
        check(points->PF_GetFloatingPointValueFromPointDef(in->effect_ref, get(i).def, &v));
        // AE already adjusts point controls for the preview resolution.
        // The renderer takes all distances in full-resolution pixels.
        x = v.x / scale(in->downsample_x);
        y = v.y / scale(in->downsample_y);
    };
    auto angle = [&](Index i) {
        A_FpLong value{};
        check(angles->PF_GetFloatingPointValueFromAngleDef(in->effect_ref, get(i).def, &value));
        return value;
    };
    auto color = [&](Index i) {
        PF_PixelFloat c{};
        check(colors->PF_GetFloatingPointColorFromColorDef(in->effect_ref, get(i).def, &c));
        return Color{c.red, c.green, c.blue};
    };
    Params p;
    p.shape = Shape(menu(S01));
    p.roundness = slider(S02) / 100;
    p.color = color(S04);
    p.size = slider(S05);
    p.angle = angle(S07);
    p.rotation = Rotation(menu(S08));
    p.opacity = slider(S09) / 100;
    // AE stores the lower bound as float even for a double-valued slider.
    // Restore exactly 0.1 at that bound, without snapping animated values.
    auto pitch = [&](Index i) {
        const double value = slider(i);
        return value == double(0.1f) ? 0.1 : value;
    };
    p.spacingX = pitch(G02);
    p.spacingY = pitch(G03);
    point(G04, p.centerX, p.centerY);
    p.gridAngle = angle(G06);
    p.sizeMode = SizeMode(menu(H01));
    p.invertSample = on(H02);
    p.mask = Mask(menu(M01));
    p.invertMask = on(M04);
    p.seed = get(R03).def->u.sd.value;
    p.randomSize = slider(R04) / 100;
    p.randomAngle = slider(R06);
    p.randomOpacity = slider(R07) / 100;
    p.randomX = slider(R08);
    p.randomY = slider(R09);
    p.randomHue = angle(R10);
    p.randomSat = slider(R11) / 100;
    p.randomValue = slider(R12) / 100;
    p.onOriginal = menu(B01) == 2;
    auto& e = p.effector;
    e.enabled = on(E01);
    if (e.enabled) {
        point(E02, e.x, e.y);
        e.diameter = slider(E03);
        e.angle = angle(E04);
        e.falloff = slider(E05) / 100;
        e.field = Field(menu(E06));
        e.size = slider(E09) / 100;
        e.opacity = slider(E11) / 100;
        e.rotation = angle(E12);
        e.hue = angle(E13);
        e.saturation = slider(E14) / 100;
        e.value = slider(E15) / 100;
    }
    return p;
}

bool empty(PF_LRect r) { return r.left >= r.right || r.top >= r.bottom; }

PF_LRect intersect(PF_LRect a, PF_LRect b) {
    PF_LRect r{std::max(a.left,b.left), std::max(a.top,b.top),
               std::min(a.right,b.right), std::min(a.bottom,b.bottom)};
    return empty(r) ? PF_LRect{} : r;
}

// SmartFX owns a snapshot per request. All render paths only read that
// snapshot and have private scratch memory. No writable sequence_data.
struct Frame {
    Params params;
    bool source = false;
    bool byteComposite = false;
    bool cacheInput = false;
    AEGP_GUID sourceKey{};
    bool custom = false;
    bool mask = false;
    bool selectedMask = false;
    bool map = false;
    gpu::Work work{};
};

bool needsMap(const Params& p) {
    return p.effector.active() && p.effector.field == Field::Map;
}

// Size and influence both sample at the displaced dot center. A dot can
// reach into this tile from outside it, especially at +1000% size. Expand
// for the longest possible half-diagonal, antialiasing and bilinear taps.
PF_LRect centerSamples(const Params& p, PF_LRect tile, double sx, double sy) {
    const double gain = p.effector.active() ? 1 + std::max(0., p.effector.size) : 1;
    const double side = p.size * (1 + std::abs(p.randomSize)) * gain;
    if (!std::isfinite(side)) throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
    const double reach = std::clamp(side, 0., 660000.) * std::sqrt(0.5) + 1.5 / std::min(sx, sy);
    const auto dx = A_long(std::ceil(reach * sx)) + 1;
    const auto dy = A_long(std::ceil(reach * sy)) + 1;
    return {tile.left - dx, tile.top - dy, tile.right + dx, tile.bottom + dy};
}

void preRender(PF_InData* in, PF_PreRenderExtra* extra) {
    const auto request = extra->input->output_request;
    auto* out = extra->output;
    const double sx = scale(in->downsample_x);
    const double sy = scale(in->downsample_y);
    // A transparent input can still produce dots.
    // Content bounds must not depend on either the input alpha or the ROI.
    const PF_LRect bounds{0, 0, A_long(std::ceil(in->width * sx)), A_long(std::ceil(in->height * sy))};
    const auto tile = intersect(request.rect, bounds);
    out->max_result_rect = bounds;
    out->result_rect = tile;
    if (empty(tile)) return;

    bool opaqueInput = false, animatedInput = false;
    auto frame = std::make_unique<Frame>();
    frame->params = readParams(in, nullptr);
    auto& p = frame->params;
    auto checkout = [&](Index layer, A_long id, PF_LRect r, PF_ChannelMask channels) {
        PF_RenderRequest req = request;
        req.rect = r;
        req.channel_mask = channels;
        PF_CheckoutResult result{};
        check(extra->cb->checkout_layer(in->effect_ref, layer, id, &req,
              in->current_time, in->time_step, in->time_scale, &result));
        return result;
    };
    const bool halftone = p.sizeMode != SizeMode::Fixed;
    const auto centers = halftone || needsMap(p) ? centerSamples(p, tile, sx, sy) : tile;
    if (halftone || p.mask == Mask::Default || p.onOriginal) {
        const auto region = halftone ? intersect(centers, bounds) : tile;
        const auto channels = p.onOriginal || p.sizeMode == SizeMode::Luminance ? PF_ChannelMask_ARGB : PF_ChannelMask_ALPHA;
        const auto input = checkout(Input, Input, region, channels);
        frame->source = !empty(input.result_rect);
        // Skip a large transfer of known opaque alpha. Keep normal input
        // checkout on smaller jobs: AE 23.5 can serialize GPU callbacks when
        // a frame has no input pixels to acquire. GPU worlds use 16 bytes/px.
        constexpr long long transferThreshold = 64LL * 1024 * 1024;
        const auto& r = input.result_rect;
        const auto tileBytes = 16LL * (tile.right-tile.left) * (tile.bottom-tile.top);
        const bool covered = r.left<=tile.left && r.top<=tile.top &&
                             r.right>=tile.right && r.bottom>=tile.bottom;
        opaqueInput = input.solid && covered;
        const bool largeOpaque = tileBytes>=transferThreshold && opaqueInput;
        if (largeOpaque && p.mask==Mask::Default && !p.invertMask) {
            p.mask = Mask::None;
            frame->source = halftone || p.onOriginal;
        }
        // For regular 8-bit stacks, direct byte composition avoids
        // two full-frame host / floating-point GPU conversions. All other
        // stacks, including custom stamps and random grids, retain CUDA.
        frame->byteComposite = tileBytes>=transferThreshold && covered &&
                               extra->input->bitdepth==8 && periodicOriginal8(p,sx,sy);
#ifdef MYDOT_QA
        char profile[2]{};
        if (GetEnvironmentVariableA("MYDOT_PROFILE_GPU",profile,2)==1 && profile[0]=='1')
            frame->byteComposite=false; // explicitly requested CUDA-only diagnostic
        if (in->width>=3840)
            qa::record("source",in->current_time,in->time_scale,input.result_rect.right-input.result_rect.left,
                       input.result_rect.bottom-input.result_rect.top,input.solid,frame->source);
#endif
        if (frame->byteComposite && !opaqueInput)
            frame->cacheInput=SourceCache::makeKey(in,*extra->input,frame->sourceKey,animatedInput);
    }
    if (needsMap(p)) {
        const auto full = checkout(E07, Count + 1, {}, PF_ChannelMask_ARGB).max_result_rect;
        // Shift the checkout back into the map's space, rounding outwards so
        // subpixel animation never drops a bilinear tap at a tile boundary.
        const double dx = p.effector.mapOffsetX(in->width) * sx;
        const double dy = p.effector.mapOffsetY(in->height) * sy;
        if (!std::isfinite(dx) || !std::isfinite(dy)) throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
        auto edge = [](double x) { return A_long(std::clamp(x, -1.e9, 1.e9)); };
        const auto region = intersect({edge(std::floor(centers.left - dx)), edge(std::floor(centers.top - dy)),
                                       edge(std::ceil(centers.right - dx)), edge(std::ceil(centers.bottom - dy))}, full);
        if (!empty(region))
            frame->map = !empty(checkout(E07, E07, region, PF_ChannelMask_ARGB).result_rect);
    }
    if (p.shape == Shape::Custom) {
        // Discover the complete image before requesting pixels. The visible
        // alpha bounds of a stamp must never vary with the destination tile.
        const auto full = checkout(S03, Count, {}, PF_ChannelMask_ALPHA).max_result_rect;
        if (!empty(full))
            frame->custom = !empty(checkout(S03, S03, full, PF_ChannelMask_ALPHA).result_rect);
    }
    if (p.mask == Mask::Layer) {
        const auto result = checkout(M02, M02, tile, PF_ChannelMask_ALPHA);
        frame->mask = !empty(result.result_rect);
        frame->selectedMask = frame->mask || (result.ref_width > 0 && result.ref_height > 0);
    }
    out->solid = p.onOriginal && opaqueInput;
#ifdef MYDOT_QA
    // Compare CPU and kernel under the same AE export engine to isolate
    // run-to-run variation when 16/32 bpc is encoded as an 8-bit TIFF.
    char reference[2]{};
    const bool forceCPU = GetEnvironmentVariableA("MYDOT_QA_FORCE_CPU",reference,2)==1 &&
                          reference[0]=='1';
#else
    constexpr bool forceCPU = false;
#endif
    // An animated stack cannot reuse the input. Allow CUDA in that case,
    // retaining the byte compositor if the host chooses software rendering.
    if (!forceCPU && (!frame->byteComposite || animatedInput) &&
        extra->input->what_gpu==PF_GPU_Framework_CUDA && extra->input->gpu_data &&
        gpu::prepare(frame->work,p,sx,sy,in->width,in->height))
        out->flags |= PF_RenderOutputFlag_GPU_RENDER_POSSIBLE;
#ifdef MYDOT_QA
    qa::record("plan",extra->input->what_gpu,extra->input->gpu_data!=nullptr,out->flags,
               extra->input->bitdepth,in->current_time,int(p.shape));
#endif
    out->delete_pre_render_data_func = [](void* data) { delete static_cast<Frame*>(data); };
    out->pre_render_data = frame.release();
}

using Worlds = Suite<PF_WorldSuite2>;

Depth depth(const Worlds& worlds, const PF_EffectWorld* world) {
    PF_PixelFormat format{};
    check(worlds->PF_GetPixelFormat(world, &format));
    switch (format) {
    case PF_PixelFormat_ARGB32:  return Depth::U8;
    case PF_PixelFormat_ARGB64:  return Depth::U16;
    case PF_PixelFormat_ARGB128: return Depth::F32;
    default: throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
    }
}

Image image(const Worlds& worlds, const PF_EffectWorld* world, bool smart) {
    if (!world || !world->data || world->width <= 0 || world->height <= 0) return {};
    return {world->data, int(world->width), int(world->height), world->rowbytes, depth(worlds, world),
            smart ? int(world->origin_x) : 0, smart ? int(world->origin_y) : 0, AlphaMode::Straight};
}

void draw(PF_InData* in, PF_OutData* out, const Worlds& worlds, const Params& params, const Inputs& inputs,
          PF_EffectWorld* dst, bool smart, bool byteComposite=false) {
    if (!dst || !dst->data || dst->width <= 0 || dst->height <= 0) return;
    Output output{dst->data, int(dst->width), int(dst->height), dst->rowbytes, depth(worlds, dst),
                  smart ? int(dst->origin_x) : 0, smart ? int(dst->origin_y) : 0, AlphaMode::Straight};
    if (!smart) {
        const auto roi = intersect(dst->extent_hint, {0, 0, dst->width, dst->height});
        if (empty(roi)) return;
        const int bpp = output.depth == Depth::U8 ? 4 : output.depth == Depth::U16 ? 8 : 16;
        output.data = static_cast<char*>(output.data) + roi.top * output.rowBytes + roi.left * bpp;
        output.width = roi.right - roi.left;
        output.height = roi.bottom - roi.top;
        output.originX = roi.left;
        output.originY = roi.top;
    }
    Control ctl{scale(in->downsample_x), scale(in->downsample_y),
                [](void* ctx) { return PF_ABORT(static_cast<PF_InData*>(ctx)) != PF_Err_NONE; }, in,
                int(in->width), int(in->height), byteComposite};
    if (byteComposite) ctl.parallel=[](void* ctx,int count,Control::Task task,void* data) {
        auto* host=static_cast<PF_InData*>(ctx);
        Suite<PF_Iterate8Suite2> it(host,kPFIterate8Suite,kPFIterate8SuiteVersion2);
        struct Batch { PF_InData* host; Control::Task task; void* data; } batch{host,task,data};
        check(it->iterate_generic(count,&batch,[](void* ptr,A_long thread,A_long index,A_long) -> PF_Err {
            const auto& b=*static_cast<Batch*>(ptr);
            if (!thread && PF_ABORT(b.host)) return PF_Interrupt_CANCEL;
            b.task(b.data,int(index));
            return PF_Err_NONE;
        }));
    };
    switch (render(params, inputs, output, ctl)) {
    case Status::Ok: return;
    case Status::Cancelled: throw PF_Err(PF_Interrupt_CANCEL);
    case Status::LimitExceeded:
        strcpy_s(out->return_msg, Label(L"MY Dot 超出计算上限，请增大间距或减小点大小和随机偏移。",
                                      "MY Dot exceeded its render limit. Increase spacing or reduce dot size and jitter."));
        out->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE;
        throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
    case Status::InvalidInput: throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
    }
}

void smartRender(PF_InData* in, PF_OutData* out, PF_SmartRenderExtra* extra) {
    const auto* frame = static_cast<const Frame*>(extra->input->pre_render_data);
    if (!frame) return; // Empty request.
#ifdef MYDOT_QA
    qa::RenderTrace trace(in,"cpu");
#endif
    Worlds worlds(in, kPFWorldSuite, kPFWorldSuiteVersion2);
    // All checked-out worlds are owned by AE until this selector returns.
    auto pixels = [&](Index index) {
        PF_EffectWorld* world = nullptr;
        check(extra->cb->checkout_layer_pixels(in->effect_ref, index, &world));
        return image(worlds, world, true);
    };
    Inputs inputs;
    SourceCache sourceCache;
    bool fetched=false;
    auto source=[&] { fetched=true; return pixels(Input); };
    if (frame->source)
        inputs.source = frame->cacheInput ? sourceCache.read(in,frame->sourceKey,source) : source();
    if (frame->custom) inputs.custom = pixels(S03);
    if (frame->mask) inputs.mask = pixels(M02);
    if (frame->map) inputs.map = pixels(E07);
#ifdef MYDOT_QA
    trace.stage("inputs");
#endif
    // A selected layer can be completely transparent over the requested
    // tile. A missing layer, in contrast, must bypass the mask.
    constexpr PF_Pixel clear{};
    if (frame->selectedMask && !inputs.mask.data)
        inputs.mask = {&clear, 1, 1, sizeof(clear), Depth::U8};
    PF_EffectWorld* dst = nullptr;
    check(extra->cb->checkout_output(in->effect_ref, &dst));
#ifdef MYDOT_QA
    trace.stage("output");
#endif
    draw(in, out, worlds, frame->params, inputs, dst, true, frame->byteComposite);
#ifdef MYDOT_QA
    trace.stage("draw");
    if (frame->cacheInput) trace.cacheHit=!fetched;
#endif
}

using Devices = Suite<PF_GPUDeviceSuite1>;
void deviceSetup(PF_InData* in, PF_OutData* out, PF_GPUDeviceSetupExtra* extra) {
    extra->output->gpu_data = nullptr;
    out->out_flags2 &= ~PF_OutFlag2_SUPPORTS_GPU_RENDER_F32;
    if (extra->input->what_gpu!=PF_GPU_Framework_CUDA) return;
    Devices devices(in,kPFGPUDeviceSuite,kPFGPUDeviceSuiteVersion1);
    PF_GPUDeviceInfo info{};
    if (devices->GetDeviceInfo(in->effect_ref,extra->input->device_index,&info) ||
        !info.compatibleB || !info.contextPV) return;
#ifdef MYDOT_QA
    LARGE_INTEGER begin{},end{};
    QueryPerformanceCounter(&begin);
#endif
    extra->output->gpu_data = gpu::create(info.contextPV);
#ifdef MYDOT_QA
    QueryPerformanceCounter(&end);
    qa::record("setup",extra->input->what_gpu,extra->output->gpu_data!=nullptr,gpu::usesNativeCode(extra->output->gpu_data),0,begin.QuadPart,end.QuadPart);
#endif
    if (extra->output->gpu_data) out->out_flags2 |= PF_OutFlag2_SUPPORTS_GPU_RENDER_F32;
}

void gpuRender(PF_InData* in, PF_SmartRenderExtra* extra) {
    const auto& request = *extra->input;
    const auto* frame = static_cast<const Frame*>(request.pre_render_data);
    if (!frame) return;
    if (request.what_gpu!=PF_GPU_Framework_CUDA || !request.gpu_data || !frame->work.scaleX)
        throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
#ifdef MYDOT_QA
    qa::RenderTrace trace(in,"cuda");
#endif
    Devices devices(in,kPFGPUDeviceSuite,kPFGPUDeviceSuiteVersion1);
    Worlds worlds(in,kPFWorldSuite,kPFWorldSuiteVersion2);
    PF_GPUDeviceInfo info{};
    check(devices->GetDeviceInfo(in->effect_ref,request.device_index,&info));
    const auto surface = [&](PF_EffectWorld* w) -> gpu::Surface {
        if (!w || w->width<=0 || w->height<=0) return {};
        PF_PixelFormat format{};
        check(worlds->PF_GetPixelFormat(w,&format));
        if (format!=PF_PixelFormat_GPU_BGRA128 || w->rowbytes<16LL*w->width || w->rowbytes%16)
            throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
        void* address = nullptr;
        check(devices->GetGPUWorldData(in->effect_ref,w,&address));
        if (!address) throw PF_Err(PF_Err_BAD_CALLBACK_PARAM);
        return {address,int(w->width),int(w->height),int(w->rowbytes),int(w->origin_x),int(w->origin_y),
                request.bitdepth};
    };
    auto pixels = [&](Index i) {
        PF_EffectWorld* w = nullptr;
        check(extra->cb->checkout_layer_pixels(in->effect_ref,i,&w));
        return surface(w);
    };
    auto job = frame->work;
    job.selectedMask = frame->selectedMask;
    if (frame->source) job.source = pixels(Input);
    if (frame->custom) job.custom = pixels(S03);
    if (frame->mask) job.mask = pixels(M02);
    if (frame->map) job.map = pixels(E07);
#ifdef MYDOT_QA
    trace.stage("inputs");
#endif
    PF_EffectWorld* dst = nullptr;
    check(extra->cb->checkout_output(in->effect_ref,&dst));
    job.dst = surface(dst);
#ifdef MYDOT_QA
    trace.stage("output");
#endif
    if (!job.dst.data) return;
    const auto bytes = gpu::scratchBytes(job.custom);
    const auto cache = gpu::cacheBytes(job);
    const auto aligned = (bytes+15u) & ~std::size_t(15);
    void* memory = nullptr;
    if (cache && !devices->AllocateDeviceMemory(in->effect_ref,request.device_index,
                                                aligned+cache,&memory) && memory) {
        job.cache = static_cast<char*>(memory)+aligned;
    } else if (bytes) {
        memory = nullptr;
        check(devices->AllocateDeviceMemory(in->effect_ref,request.device_index,bytes,&memory));
        if (!memory) throw PF_Err(PF_Err_OUT_OF_MEMORY);
    }
    if (bytes) job.pyramid = static_cast<gpu::Pyramid*>(memory);
#ifdef MYDOT_QA
    trace.stage("scratch");
    char profile[2]{};
    if (in->width>=3840 && GetEnvironmentVariableA("MYDOT_PROFILE_GPU",profile,2)==1 && profile[0]=='1') {
        if (!gpu::waitForInputs(request.gpu_data,info.contextPV,info.command_queuePV)) {
            if (memory) check(devices->FreeDeviceMemory(in->effect_ref,request.device_index,memory));
            throw PF_Err(PF_Err_INTERNAL_STRUCT_DAMAGED);
        }
        trace.stage("pending");
    }
#endif
    auto cancel = [](void* ctx) { return PF_ABORT(static_cast<PF_InData*>(ctx)) != PF_Err_NONE; };
    const auto result = gpu::render(request.gpu_data,info.contextPV,info.command_queuePV,job,cancel,in);
#ifdef MYDOT_QA
    trace.stage("device");
#endif
    if (memory) check(devices->FreeDeviceMemory(in->effect_ref,request.device_index,memory));
#ifdef MYDOT_QA
    trace.stage("release");
#endif
    if (result==gpu::Result::Cancelled) throw PF_Err(PF_Interrupt_CANCEL);
    if (result!=gpu::Result::Ok) throw PF_Err(PF_Err_INTERNAL_STRUCT_DAMAGED);
}

void classicRender(PF_InData* in, PF_OutData* out, PF_ParamDef** values, PF_EffectWorld* dst) {
    Worlds worlds(in, kPFWorldSuite, kPFWorldSuiteVersion2);
    const auto params = readParams(in, values);
    Inputs inputs;
    inputs.source = image(worlds, &values[Input]->u.ld, false);
    std::unique_ptr<Value> custom, mask, map;
    if (params.shape == Shape::Custom) {
        custom = std::make_unique<Value>(in, nullptr, S03);
        inputs.custom = image(worlds, &custom->def->u.ld, false);
    }
    if (params.mask == Mask::Layer) {
        mask = std::make_unique<Value>(in, nullptr, M02);
        inputs.mask = image(worlds, &mask->def->u.ld, false);
    }
    if (needsMap(params)) {
        map = std::make_unique<Value>(in, nullptr, E07);
        inputs.map = image(worlds, &map->def->u.ld, false);
    }
    draw(in, out, worlds, params, inputs, dst, false);
}

} // namespace

// Earlier AE 2023 releases use the legacy registration callback. Both
// registration paths and the Windows PiPL describe the same effect.
extern "C" DllExport A_Err PluginDataEntryFunction(PF_PluginDataPtr data, PF_PluginDataCB callback,
                                                   SPBasicSuite*, const char*, const char*) {
    return callback(data, reinterpret_cast<const A_u_char*>(MYDOT_NAME),
                    reinterpret_cast<const A_u_char*>(MYDOT_NAME), reinterpret_cast<const A_u_char*>(MYDOT_CATEGORY),
                    reinterpret_cast<const A_u_char*>("EffectMain"), 'eFKT',
                    MYDOT_SPEC_MAJOR, MYDOT_SPEC_MINOR, AE_RESERVED_INFO);
}

extern "C" DllExport A_Err PluginDataEntryFunction2(PF_PluginDataPtr data, PF_PluginDataCB2 callback,
                                                    SPBasicSuite*, const char*, const char*) {
    return callback(data, reinterpret_cast<const A_u_char*>(MYDOT_NAME),
                    reinterpret_cast<const A_u_char*>(MYDOT_NAME), reinterpret_cast<const A_u_char*>(MYDOT_CATEGORY),
                    reinterpret_cast<const A_u_char*>("EffectMain"), 'eFKT',
                    MYDOT_SPEC_MAJOR, MYDOT_SPEC_MINOR, AE_RESERVED_INFO, reinterpret_cast<const A_u_char*>(""));
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out,
                                        PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    try {
        switch (cmd) {
        case PF_Cmd_ABOUT:
        case PF_Cmd_DO_DIALOG:
            // AE presents return_msg as an informational dialog. No parameter
            // or sequence data changes, and no prompt when adding the effect.
            sprintf_s(out->return_msg, "%s v0.1.0 (dev %d)", MYDOT_NAME, MYDOT_BUILD);
            break;
        case PF_Cmd_GLOBAL_SETUP: setupGlobal(in_data, out); break;
        case PF_Cmd_GLOBAL_SETDOWN:
            SourceCache::configure(in_data,false);
            if (in_data->global_data) PF_DISPOSE_HANDLE(in_data->global_data);
            out->global_data = nullptr;
            break;
        case PF_Cmd_PARAMS_SETUP: return setupParams(in_data, out);
        case PF_Cmd_EVENT:
            return mydot::overlayEvent(in_data, out, params, static_cast<PF_EventExtra*>(extra),
                                        {E01,E02,E03,E04,E05,E06,E07});
        case PF_Cmd_USER_CHANGED_PARAM:
        case PF_Cmd_UPDATE_PARAMS_UI: updateUI(in_data, params); break;
        case PF_Cmd_SMART_PRE_RENDER: preRender(in_data, static_cast<PF_PreRenderExtra*>(extra)); break;
        case PF_Cmd_SMART_RENDER: smartRender(in_data, out, static_cast<PF_SmartRenderExtra*>(extra)); break;
        case PF_Cmd_GPU_DEVICE_SETUP: deviceSetup(in_data,out,static_cast<PF_GPUDeviceSetupExtra*>(extra)); break;
        case PF_Cmd_GPU_DEVICE_SETDOWN:
            gpu::dispose(static_cast<PF_GPUDeviceSetdownExtra*>(extra)->input->gpu_data);
            break;
        case PF_Cmd_SMART_RENDER_GPU: gpuRender(in_data,static_cast<PF_SmartRenderExtra*>(extra)); break;
        case PF_Cmd_RENDER: classicRender(in_data, out, params, output); break;
        default: break;
        }
        return PF_Err_NONE;
    } catch (PF_Err err) {
        return err;
    } catch (const std::bad_alloc&) {
        return PF_Err_OUT_OF_MEMORY;
    } catch (...) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }
}
