#pragma once
#include "stream_codec.hpp"
namespace nx {
constexpr uint64_t transferChunk=1024*1024, syntheticBytes=16*1024*1024;
struct VirtualArchive{
    string head,tail;uint64_t raw=syntheticBytes,total=0;
    static void patternAt(uint64_t at,void*p,size_t n){auto*b=static_cast<unsigned char*>(p);for(size_t i=0;i<n;i++)b[i]=static_cast<unsigned char>((at+i)*17+((at+i)>>8));}
    bool build(uint64_t marker){head.clear();tail.clear();total=0;GameKey key{1,string(32,'A')};std::vector<StreamEntry>e{{"generated.bin",false,raw}};size_t calls=0;StreamInfo info;
        auto read=[](const StreamEntry&,uint64_t off,void*p,size_t n){patternAt(off,p,n);return true;};
        auto sink=[&](const void*p,size_t n){++calls;if(calls<=2)head.append(static_cast<const char*>(p),n);else if(n==32)tail.assign(static_cast<const char*>(p),n);return true;};
        if(!encodeStream(key,marker,e,read,sink,info)||tail.size()!=32||head.size()+raw+tail.size()!=info.archive)return false;
        total=info.archive;return true;
    }
    bool readAt(uint64_t off,void*p,size_t n)const{if(off>total||n>total-off)return false;auto*d=static_cast<unsigned char*>(p);while(n){size_t k=0;if(off<head.size()){k=std::min<uint64_t>(n,head.size()-off);memcpy(d,head.data()+off,k);}else if(off<head.size()+raw){k=std::min<uint64_t>(n,head.size()+raw-off);patternAt(off-head.size(),d,k);}else{k=std::min<uint64_t>(n,total-off);memcpy(d,tail.data()+off-head.size()-raw,k);}if(!k)return false;d+=k;off+=k;n-=k;}return true;}
};
inline bool safeSession(const string&u){const string p=upload+"?";if(u.rfind(p,0)!=0||u.size()>4096||!printable(u,4096)||u.find('#')!=string::npos)return false;return u.find("upload_id=",p.size())!=string::npos;}
inline bool resumeOffset(const string&range,uint64_t total,uint64_t&offset){offset=0;if(range.empty())return true;const string p="bytes=0-";if(range.rfind(p,0)!=0||range.size()<=p.size())return false;uint64_t v=0;for(char c:range.substr(p.size())){if(c<'0'||c>'9'||v>(UINT64_MAX-unsigned(c-'0'))/10)return false;v=v*10+unsigned(c-'0');}if(v>=total)return false;offset=v+1;return true;}
struct Wire{long http=0;int net=0;string body,location,range;};
// Request callback accepts the unique upload URL, full bounded chunk and precise range.
// No assumption about how many bytes were accepted; query on interruption. No infinite retry.
template<class Source,class Request>
bool sendChunks(const Source&src,const string&session,const string&expectedId,Request request,bool resume=false,bool* expired=nullptr){
    if(expired)*expired=false;
    if(!safeSession(session)||!safeid(expectedId)||!src.total)return false;
    uint64_t off=0;unsigned retries=0,steps=0;bool query=resume;
    while(++steps<512){
        uint64_t sentEnd=off;string data,range;
        if(query)range="bytes */"+std::to_string(src.total);
        else{if(off>=src.total)return false;size_t n=static_cast<size_t>(std::min<uint64_t>(transferChunk,src.total-off));data.resize(n);if(!src.readAt(off,data.data(),n))return false;sentEnd=off+n;range="bytes "+std::to_string(off)+"-"+std::to_string(sentEnd-1)+"/"+std::to_string(src.total);}
        auto r=request(session,data,range);clear(data);
        if(r.net||r.http>=500||r.http==429){if(++retries>3)return false;query=true;continue;}
        if(r.http==200||r.http==201){auto j=parse(r.body);return (query||sentEnd==src.total)&&str(j.get(),"id")==expectedId;}
        if(r.http!=308){if(expired&&(r.http==404||r.http==410))*expired=true;return false;}
        uint64_t next=0;if(!resumeOffset(r.range,src.total,next)||next<off||(!query&&next>sentEnd)||next==src.total)return false;
        if(next==off){if(++retries>3)return false;}else retries=0;
        off=next;query=false;
    }return false;
}
}
