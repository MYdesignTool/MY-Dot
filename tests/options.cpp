// Exercise the actual built AEX's version command without opening a GUI.
#ifndef _WINDOWS
#define _WINDOWS
#endif
#define PF_DEEP_COLOR_AWARE 1
#include "AEConfig.h"
#include "AE_Effect.h"
#include "MyDotVersion.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>

static bool hasProperty(HMODULE module,const char key[5],unsigned expected) {
    const auto resource=FindResourceW(module,MAKEINTRESOURCEW(16000),L"PiPL");
    if (!resource) return false;
    const auto size=SizeofResource(module,resource);
    const auto begin=static_cast<const char*>(LockResource(LoadResource(module,resource)));
    if (!begin || size<20) return false;
    const std::string name=std::string("MIB8")+key;
    const auto it=std::search(begin,begin+size,name.begin(),name.end());
    if (begin+size-it<20) return false;
    unsigned value=0;
    std::memcpy(&value,it+16,sizeof(value));
    return value==expected;
}

int wmain(int argc,wchar_t** argv) {
    if (argc!=2) return 1;
    const auto module=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return 2;
    using Entry=PF_Err (*)(PF_Cmd,PF_InData*,PF_OutData*,PF_ParamDef*[],PF_LayerDef*,void*);
    const auto symbol=GetProcAddress(module,"EffectMain");
    Entry entry=nullptr;
    std::memcpy(&entry,&symbol,sizeof(entry));
    if (!entry || !(MYDOT_FLAGS&PF_OutFlag_I_DO_DIALOG) || (MYDOT_FLAGS&PF_OutFlag_SEND_DO_DIALOG) ||
        !hasProperty(module,"OLGe",MYDOT_FLAGS) || !hasProperty(module,"REVe",MYDOT_VERSION)) return 3;
    const auto expected=std::string(MYDOT_NAME)+" v0.1.0 (dev "+std::to_string(MYDOT_BUILD)+")";
    for (auto cmd : {PF_Cmd_DO_DIALOG,PF_Cmd_ABOUT}) {
        PF_OutData out{};
        if (entry(cmd,nullptr,&out,nullptr,nullptr,nullptr) || expected!=out.return_msg ||
            (out.out_flags&PF_OutFlag_DISPLAY_ERROR_MESSAGE)) return 4;
    }
    FreeLibrary(module);
    std::cout << "PASS PiPL options flag, version, Options and About messages: " << expected << '\n';
    return 0;
}
