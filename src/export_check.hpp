#pragma once
#include "manager_catalog.hpp"
namespace nx {
template<class Reader>
bool matchesExport(const GameKey&key,const CloudVersion&version,Reader read,uint64_t size,const string&expectedHash){
    StreamInfo info;return size==version.bytes&&hexOnly(expectedHash,64)&&verifyStream(read,size,key,info)&&hex64(info.marker)==version.marker&&info.fullDigest==expectedHash;
}
}
