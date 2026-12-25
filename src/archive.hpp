#pragma once
#include "drive.hpp"
#include <sys/stat.h>
#include <cerrno>
namespace nx {
constexpr size_t archiveMax=100*1024;
struct Entry { string path,data; };
using Entries=std::vector<Entry>;
string sha256(const string&); // 32 binary bytes; libnx on Switch, host crypto in tests
inline string pattern(uint64_t seed,size_t n){
    string out;out.reserve(n);
    while(n--){seed=seed*6364136223846793005ULL+1442695040888963407ULL;out+=char(seed>>56);}
    return out;
}
inline Entries sample(uint64_t seed){
    return {{"save/main.bin",pattern(seed,32768)},{"meta/settings.txt","NXCloud phase 7\nseed="+hex64(seed)+"\n"},
            {"slot/chunks/part.bin",pattern(seed^0x123456789abcdef0ULL,28672)},{"slot/empty.dat",""}};
}
inline bool sameEntries(const Entries&a,const Entries&b){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(a[i].path!=b[i].path||a[i].data!=b[i].data)return false;
    return true;
}
inline void putle(string&out,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)out+=char(v>>(8*i));}
inline bool takele(const string&s,size_t&off,unsigned n,uint64_t&v){
    if(n>8||off>s.size()||n>s.size()-off)return false;
    v=0;for(unsigned i=0;i<n;i++)v|=uint64_t((unsigned char)s[off++])<<(8*i);return true;
}
inline string encodeSnapshot(uint64_t seed,const Entries&entries){
    if(!seed||!sameEntries(entries,sample(seed)))return {};
    string out="NXCSNAP1";putle(out,seed,8);putle(out,entries.size(),4);
    for(const auto&e:entries){
        auto h=sha256(e.data);if(h.size()!=32)return {};
        putle(out,e.path.size(),2);putle(out,e.data.size(),4);out+=h;out+=e.path;out+=e.data;
    }
    auto h=sha256(out);if(h.size()!=32||out.size()+h.size()>archiveMax)return {};
    out+=h;return out;
}
inline bool decodeSnapshot(const string&arc,uint64_t&seed,Entries&entries){
    seed=0;entries.clear();
    if(arc.size()<52||arc.size()>archiveMax||arc.compare(0,8,"NXCSNAP1")!=0)return false;
    const size_t end=arc.size()-32;
    if(sha256(arc.substr(0,end))!=arc.substr(end))return false;
    size_t at=8;uint64_t marker=0,count=0;
    if(!takele(arc,at,8,marker)||!marker||!takele(arc,at,4,count)||count!=4)return false;
    auto expected=sample(marker);Entries parsed;
    for(size_t i=0;i<count;i++){
        uint64_t plen=0,len=0;
        if(!takele(arc,at,2,plen)||!takele(arc,at,4,len)||at>end||end-at<32||plen>128||len>archiveMax)return false;
        auto hash=arc.substr(at,32);at+=32;
        if(plen>end-at)return false;
        auto path=arc.substr(at,plen);at+=plen;
        if(path!=expected[i].path||len!=expected[i].data.size()||len>end-at)return false;
        auto data=arc.substr(at,len);at+=len;
        if(sha256(data)!=hash||data!=expected[i].data)return false;
        parsed.push_back({path,std::move(data)});
    }
    if(at!=end)return false;
    seed=marker;entries=std::move(parsed);return true;
}
inline bool ensureDir(const string&path){
    if(mkdir(path.c_str(),0700)==0)return true;
    struct stat st{};return errno==EEXIST&&stat(path.c_str(),&st)==0&&S_ISDIR(st.st_mode);
}
// Only the four fixed synthetic paths are accepted. Never reuse a destination.
inline bool restoreFixture(const string&base,const string&arc,uint64_t attempt,string&out){
    uint64_t seed=0;Entries data;out.clear();
    if(!decodeSnapshot(arc,seed,data)||!ensureDir(base))return false;
    string final=base+"/"+hex64(seed)+"-"+hex64(attempt);
    string temp=final+".partial";struct stat st{};
    if(stat(final.c_str(),&st)==0||errno!=ENOENT||mkdir(temp.c_str(),0700)!=0)return false;
    for(const char*dir:{"save","meta","slot","slot/chunks"})if(mkdir((temp+"/"+dir).c_str(),0700)!=0)return false;
    for(const auto&e:data){
        auto dest=temp+"/"+e.path;
        FILE*f=fopen(dest.c_str(),"wb");if(!f)return false;
        bool ok=fwrite(e.data.data(),1,e.data.size(),f)==e.data.size();
        if(fclose(f)||!ok)return false;
        struct stat sz{};if(stat(dest.c_str(),&sz)||sz.st_size!=static_cast<decltype(sz.st_size)>(e.data.size()))return false;
        f=fopen(dest.c_str(),"rb");if(!f)return false;
        string check(e.data.size(),0);size_t n=fread(check.data(),1,check.size(),f);
        bool readok=!ferror(f)&&fgetc(f)==EOF&&!ferror(f);
        if(fclose(f)||!readok||n!=check.size()||sha256(check)!=sha256(e.data)||check!=e.data)return false;
    }
    if(stat(final.c_str(),&st)==0||errno!=ENOENT||rename(temp.c_str(),final.c_str()))return false;
    out=final;return true;
}
}
