#pragma once
#include <cstdint>
namespace nx {
enum class NandMode { Unsupported, Sys, Emu };
constexpr uint32_t version24(uint32_t major,uint32_t minor,uint32_t micro){
    return (major<<16)|(minor<<8)|micro;
}
// Exosphere API version encodes the Atmosphere release in bits 63..40.
// A successful Exosphere NAND query alone is not a version check.
constexpr NandMode classifyEnvironment(uint32_t hos,bool apiOk,uint64_t api,bool nandOk,uint64_t type){
    if(hos<version24(23,0,0)||!apiOk||!nandOk||(api>>40)<version24(1,12,3))return NandMode::Unsupported;
    return type==0?NandMode::Sys:(type==1||type==2)?NandMode::Emu:NandMode::Unsupported;
}
inline constexpr const char* managerRoot="sdmc:/config/NXCloudManager";
constexpr const char* nandRoot(NandMode mode){
    return mode==NandMode::Sys?"sdmc:/config/NXCloudManager/sysMMC":mode==NandMode::Emu?managerRoot:nullptr;
}
constexpr const char* nandName(NandMode mode){
    return mode==NandMode::Sys?"sysMMC":mode==NandMode::Emu?"emuMMC":"Unsupported";
}
}
