#include "AEConfig.h"
#include "MyDotVersion.h"

resource 'PiPL' (16000) {
    {
        Kind { AEEffect },
        Name { MYDOT_NAME },
        Category { MYDOT_CATEGORY },
        CodeWin64X86 { "EffectMain" },
        AE_PiPL_Version { 2, 0 },
        AE_Effect_Spec_Version { MYDOT_SPEC_MAJOR, MYDOT_SPEC_MINOR },
        AE_Effect_Version { MYDOT_VERSION },
        AE_Effect_Info_Flags { 0 },
        AE_Effect_Global_OutFlags { MYDOT_FLAGS },
        AE_Effect_Global_OutFlags_2 { MYDOT_FLAGS2 },
        AE_Effect_Match_Name { MYDOT_NAME },
        AE_Reserved_Info { 8 }
    }
};
