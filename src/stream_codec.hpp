#pragma once
#include "game_archive.hpp"
#include <mbedtls/sha256.h>
#include <array>
namespace nx {
// Same byte layout as NXCSAVE1, but validation uses bounded streaming rather than a full archive in RAM.
// Larger archives are NOT yet published to the existing Drive index, since legacy clients cap at 4 MiB.
constexpr uint64_t streamMax=128ULL*1024*1024;
constexpr size_t streamEntriesMax=4096,chunkSize=64*1024;
struct StreamEntry{string path;bool directory;uint64_t size;};
struct ArchivePart{StreamEntry entry; uint64_t dataOffset; string hash;};
struct StreamInfo{uint64_t raw=0,archive=0,marker=0;size_t entries=0;string digest,fullDigest;};
class StreamingHash{
    mbedtls_sha256_context c{};bool ok;
public:
    StreamingHash(){mbedtls_sha256_init(&c);ok=mbedtls_sha256_starts_ret(&c,0)==0;}
    ~StreamingHash(){mbedtls_sha256_free(&c);} StreamingHash(const StreamingHash&)=delete;
    bool update(const void*p,size_t n){return ok=ok&&mbedtls_sha256_update_ret(&c,static_cast<const unsigned char*>(p),n)==0;}
    string finish(){unsigned char out[32]{};return ok&&mbedtls_sha256_finish_ret(&c,out)==0?string(reinterpret_cast<char*>(out),32):string();}
    // NXCSAVE1 ends with SHA256(prefix). Drive's checksum covers prefix AND this 32-byte trailer.
    bool finishArchive(string&tail,string&complete){
        tail.clear();complete.clear();if(!ok)return false;
        mbedtls_sha256_context copied{};mbedtls_sha256_init(&copied);mbedtls_sha256_clone(&copied,&c);
        tail=finish();unsigned char out[32]{};
        bool good=tail.size()==32&&mbedtls_sha256_update_ret(&copied,reinterpret_cast<const unsigned char*>(tail.data()),tail.size())==0&&mbedtls_sha256_finish_ret(&copied,out)==0;
        mbedtls_sha256_free(&copied);if(good)complete=hexBytes(string(reinterpret_cast<char*>(out),32));return good;
    }
};
class ManifestValidation {
    std::set<string> seen,dirs;
    string previous;uint64_t raw=0,total=60+32;size_t count=0;
public:
    bool add(const StreamEntry&e){
        if(count>=streamEntriesMax||!safePath(e.path)||(!previous.empty()&&e.path<=previous)||!seen.insert(lowerPath(e.path)).second||e.size>UINT32_MAX||(e.directory&&e.size))return false;
        auto slash=e.path.find_last_of('/');
        if(slash!=string::npos&&!dirs.count(e.path.substr(0,slash)))return false;
        if(e.directory)dirs.insert(e.path);
        previous=e.path;uint64_t cost=39+e.path.size()+e.size;
        if(cost>streamMax-total)return false;
        total+=cost;raw+=e.size;++count;return true;
    }
    bool finish(StreamInfo&info)const{
        info={};if(!count)return false;
        info.raw=raw;info.archive=total;info.entries=count;return true;
    }
};
inline bool manifest(const std::vector<StreamEntry>&entries,StreamInfo&info){
    info={};if(entries.empty()||entries.size()>streamEntriesMax)return false;
    ManifestValidation v;for(auto&e:entries)if(!v.add(e))return false;return v.finish(info);
}
// read(entry, offset, buffer, n) must return exactly n bytes or false. Sink may be a file or hash-only.
template<class Read,class Sink>
bool encodeStream(const GameKey&key,uint64_t marker,const std::vector<StreamEntry>&entries,Read read,Sink sink,StreamInfo&out){
    out={};StreamInfo info; if(!key.title||!hexOnly(key.profile,32)||!marker||!manifest(entries,info))return false;
    StreamingHash whole;uint64_t emitted=0;auto emit=[&](const void*p,size_t n){if(n>streamMax-emitted||!whole.update(p,n)||!sink(p,n))return false;emitted+=n;return true;};
    string prefix="NXCSAVE1";putle(prefix,key.title,8);prefix+=key.profile;putle(prefix,marker,8);putle(prefix,entries.size(),4);if(!emit(prefix.data(),prefix.size()))return false;
    std::vector<unsigned char> buf(chunkSize);
    for(auto&e:entries){StreamingHash first,second;auto pass=[&](StreamingHash&h,bool output){for(uint64_t off=0;off<e.size;){size_t n=static_cast<size_t>(std::min<uint64_t>(buf.size(),e.size-off));if(!read(e,off,buf.data(),n)||!h.update(buf.data(),n)||(output&&!emit(buf.data(),n)))return false;off+=n;}return true;};
        if(!pass(first,false))return false;
        string h=first.finish();if(h.size()!=32)return false;
        string head;head+=e.directory?char(1):char(0);putle(head,e.path.size(),2);putle(head,e.size,4);head+=h;head+=e.path;
        if(!emit(head.data(),head.size())||!pass(second,true)||second.finish()!=h)return false;
    }
    string tail;if(!whole.finishArchive(tail,info.fullDigest)||emitted+32!=info.archive||!sink(tail.data(),tail.size()))return false;
    info.marker=marker;info.digest=hexBytes(tail);out=info;return true;
}
// Verify incrementally before future publishing or extraction. No file writes are performed.
template<class Reader>
bool verifyStream(Reader read,uint64_t length,const GameKey&key,StreamInfo&out,std::vector<ArchivePart>*index=nullptr,string*contentFingerprint=nullptr){
    if(index){index->clear();}if(contentFingerprint)contentFingerprint->clear();
    out={};if(length<92||length>streamMax||!key.title||!hexOnly(key.profile,32))return false;
    StreamingHash whole;uint64_t at=0;auto pull=[&](void*p,size_t n){if(at>length-32||n>length-32-at||!read(at,p,n)||!whole.update(p,n))return false;at+=n;return true;};
    string prefix(60,0);if(!pull(prefix.data(),prefix.size())||prefix.compare(0,8,"NXCSAVE1"))return false;
    size_t off=8;uint64_t title=0,marker=0,count=0;if(!takele(prefix,off,8,title)||key.title!=title||prefix.substr(off,32)!=key.profile)return false;off+=32;if(!takele(prefix,off,8,marker)||!marker||!takele(prefix,off,4,count)||!count||count>streamEntriesMax)return false;
    ManifestValidation validation;StreamingHash content;std::vector<ArchivePart> parts;if(index)parts.reserve(count);std::vector<unsigned char> buf(chunkSize);
    for(uint64_t i=0;i<count;++i){string h(39,0);if(!pull(h.data(),h.size()))return false;unsigned kind=(unsigned char)h[0];size_t pos=1;uint64_t plen=0,len=0;if(kind>1||!takele(h,pos,2,plen)||!takele(h,pos,4,len)||!plen||plen>240||(kind&&len))return false;
        string path(plen,0);if(!pull(path.data(),path.size())||!safePath(path))return false;
        if(contentFingerprint&&(!content.update(h.data(),h.size())||!content.update(path.data(),path.size())))return false;
        StreamEntry entry{std::move(path),kind==1,len};if(!validation.add(entry))return false;if(index)parts.push_back({std::move(entry),at,h.substr(pos,32)});StreamingHash cert;for(uint64_t left=len;left;){size_t n=static_cast<size_t>(std::min<uint64_t>(left,buf.size()));if(!pull(buf.data(),n)||!cert.update(buf.data(),n))return false;left-=n;}if(cert.finish()!=h.substr(pos,32))return false;
    }
    StreamInfo info;if(at!=length-32||!validation.finish(info)||info.archive!=length)return false;string tail(32,0),expected;if(!read(at,tail.data(),32)||!whole.finishArchive(expected,info.fullDigest)||expected!=tail)return false;
    // The fingerprint covers the exact ordered entry type/path/size/file hash.
    // Only expose it after validating every content byte and the archive trailer.
    if(contentFingerprint){auto value=content.finish();if(value.size()!=32)return false;*contentFingerprint=hexBytes(value);}
    info.marker=marker;info.digest=hexBytes(tail);out=info;if(index)*index=std::move(parts);return true;
}
}
