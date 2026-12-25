#pragma once
#include "stream_codec.hpp"
namespace nx {
// The profile fingerprint is metadata, not an encryption key. Validate source using
// its own key, then explicitly re-encode for a selected new destination profile.
template<class Reader,class Sink>
bool rebindArchive(Reader read,uint64_t length,const GameKey&source,const GameKey&destination,uint64_t marker,Sink sink,StreamInfo&out){
    out={};if(source.title!=destination.title||!hexOnly(destination.profile,32)||!marker)return false;
    StreamInfo info;std::vector<ArchivePart>parts;
    if(!verifyStream(read,length,source,info,&parts))return false;
    std::vector<StreamEntry>entries;for(auto&p:parts)entries.push_back(p.entry);
    auto reader=[&](const StreamEntry&e,uint64_t off,void*data,size_t n){
        auto it=std::lower_bound(parts.begin(),parts.end(),e.path,[](const ArchivePart&p,const string&path){return p.entry.path<path;});
        return it!=parts.end()&&it->entry.path==e.path&&off<=it->entry.size&&n<=it->entry.size-off&&read(it->dataOffset+off,data,n);
    };
    return encodeStream(destination,marker,entries,reader,sink,out);
}
}
