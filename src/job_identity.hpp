#pragma once
#include "game_archive.hpp"
namespace nx {
inline bool validSlot(const GameKey&k){return k.title&&hexOnly(k.profile,32);}
inline bool parseSlotFile(const string&name,const string&prefix,const string&suffix,GameKey&out){
    out={};const size_t p=prefix.size();if(name.size()!=p+49+suffix.size()||name.rfind(prefix,0)!=0||name[p+16]!='-'||name.substr(p+49)!=suffix)return false;
    auto t=name.substr(p,16);if(!hexOnly(t,16))return false;
    out={strtoull(t.c_str(),nullptr,16),name.substr(p+17,32)};return validSlot(out);
}
inline bool parseJob(const string&name,GameKey&out){return parseSlotFile(name,"job-",".pending",out);}
inline bool parseManual(const string&name,GameKey&out){return parseSlotFile(name,"manual-",".pending",out);}
inline bool parseCheckpoint(const string&name,GameKey&out){return parseSlotFile(name,"upload-",".json",out)||parseSlotFile(name,"upload-",".json.tmp",out)||parseSlotFile(name,"upload-",".session",out)||parseSlotFile(name,"upload-",".session.tmp",out);}
}
