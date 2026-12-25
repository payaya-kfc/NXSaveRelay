#pragma once
#include <sys/stat.h>
#include <cstdio>
#include <cstdint>
#include <string>
namespace nx {
inline bool diagnosticsEnabledAt(const char*flag){
    struct stat st{};return !stat(flag,&st)&&S_ISREG(st.st_mode);
}
inline bool appendDiagnostic(const char*flag,const char*report,uint64_t tick,const std::string&message){
    if(!diagnosticsEnabledAt(flag))return false;
    struct stat st{};if(!stat(report,&st)&&st.st_size>=262144)return false;
    FILE*f=fopen(report,"ab");if(!f)return false;
    const bool wrote=std::fprintf(f,"t=%llu %s\n",static_cast<unsigned long long>(tick),message.c_str())>=0;
    return std::fclose(f)==0&&wrote;
}
}
