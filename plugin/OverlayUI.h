#pragma once

#include "AE_EffectUI.h"

namespace mydot {

// These are array positions supplied by ParamsSetup, never persistent disk IDs.
// The grid center is intentionally not part of the writable interface.
struct OverlayIndices {
    PF_ParamIndex enabled, position, diameter, angle, falloff, mode, map;
};

PF_Err registerOverlay(PF_InData* in);
PF_Err overlayEvent(PF_InData* in, PF_OutData* out, PF_ParamDef* params[],
                    PF_EventExtra* event, const OverlayIndices& indices);

} // namespace mydot
