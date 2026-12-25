#pragma once
#include <switch.h>
#include "environment_policy.hpp"
namespace nx {
inline NandMode activeNand=NandMode::Unsupported;
inline bool initializeEnvironment(){
    activeNand=NandMode::Unsupported;
    if(!hosversionAtLeast(23,0,0)||R_FAILED(splInitialize()))return false;
    u64 api=0,type=0;
    auto a=splGetConfig(static_cast<SplConfigItem>(65000),&api);
    auto n=splGetConfig(static_cast<SplConfigItem>(65007),&type);
    splExit();
    activeNand=classifyEnvironment(hosversionGet(),R_SUCCEEDED(a),api,R_SUCCEEDED(n),type);
    return activeNand!=NandMode::Unsupported;
}
inline bool supportedEnvironment(){return activeNand!=NandMode::Unsupported;}
inline const char* stateRoot(){return nandRoot(activeNand);}
}
