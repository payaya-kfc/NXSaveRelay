#pragma once
#include <switch.h>
#include <sys/stat.h>
#include <cstdio>
#include "drive.hpp"
namespace nx {
inline bool ultraNotify(const string&message){
    constexpr char dir[]="sdmc:/config/ultrahand/notifications";struct stat st{};
    if(stat(dir,&st)||!S_ISDIR(st.st_mode))return false;
    if(message.empty()||message.size()>200)return false;
    Json j(cJSON_CreateObject(),cJSON_Delete);if(!j)return false;
    cJSON_AddStringToObject(j.get(),"title","NXSaveRelay");cJSON_AddStringToObject(j.get(),"text",message.c_str());cJSON_AddStringToObject(j.get(),"alignment","left");cJSON_AddNumberToObject(j.get(),"duration",4500);cJSON_AddBoolToObject(j.get(),"silent",true);cJSON_AddBoolToObject(j.get(),"live",true);
    char*raw=cJSON_PrintUnformatted(j.get());if(!raw)return false;
    string path=string(dir)+"/NXSaveRelay-"+std::to_string(armGetSystemTick()),tmp=path+".tmp",dest=path+".notify";
    FILE*f=fopen(tmp.c_str(),"wb");bool ok=false;if(f){size_t n=strlen(raw);ok=fwrite(raw,1,n,f)==n&&fflush(f)==0;if(fclose(f))ok=false;}cJSON_free(raw);
    if(!ok||rename(tmp.c_str(),dest.c_str())){remove(tmp.c_str());return false;}return true;
}
}
