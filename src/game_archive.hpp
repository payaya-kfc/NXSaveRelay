#pragma once
#include "archive.hpp"
#include <set>
namespace nx {
constexpr size_t realMax=4*1024*1024, realEntriesMax=256;
struct GameKey { uint64_t title=0; string profile; }; // 128-bit pseudonymous profile fingerprint
inline bool sameKey(const GameKey&a,const GameKey&b){return a.title==b.title&&a.profile==b.profile;}
struct GameEntry { string path,data; bool directory=false; };
using GameEntries=std::vector<GameEntry>;
inline bool hexOnly(const string&s,size_t n){return s.size()==n&&s.find_first_not_of("0123456789ABCDEF")==string::npos;}
inline string hexBytes(const string&s){
    const char h[]="0123456789ABCDEF";string out;
    for(unsigned char c:s){out+=h[c>>4];out+=h[c&15];}return out;
}
inline string lowerPath(string s){for(auto&c:s)if(c>='A'&&c<='Z')c+=32;return s;}
inline bool safePath(const string&s){
    if(s.empty()||s.size()>240||s.front()=='/'||s.back()=='/')return false;
    size_t pos=0;unsigned depth=0;
    while(pos<s.size()){
        size_t end=s.find('/',pos);if(end==string::npos)end=s.size();
        string part=s.substr(pos,end-pos);if(part.empty()||part.size()>100||part=="."||part==".."||
            part.front()==' '||part.back()==' '||part.back()=='.'||++depth>16)return false;
        for(unsigned char c:part)if(c<0x20||c>0x7e||string("\\:*?<>|\"").find(char(c))!=string::npos)return false;
        auto stem=lowerPath(part.substr(0,part.find('.')));
        if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul"||
           (stem.size()==4&&(stem.rfind("com",0)==0||stem.rfind("lpt",0)==0)&&stem[3]>='1'&&stem[3]<='9'))return false;
        pos=end+1;
    }
    return true;
}
inline bool validGameEntries(const GameEntries&v){
    if(v.empty()||v.size()>realEntriesMax)return false;
    std::set<string> seen,dirs;size_t bytes=0;string previous;
    for(auto&e:v){
        auto fold=lowerPath(e.path);
        if(!safePath(e.path)||(!previous.empty()&&e.path<=previous)||!seen.insert(fold).second||
           (e.directory&&!e.data.empty())||e.data.size()>realMax-bytes)return false;
        auto slash=e.path.find_last_of('/');
        if(slash!=string::npos&&!dirs.count(e.path.substr(0,slash)))return false;
        if(e.directory)dirs.insert(e.path);
        bytes+=e.data.size();previous=e.path;
    }
    return true;
}
inline string encodeGame(const GameKey&key,uint64_t marker,const GameEntries&entries){
    if(!key.title||!hexOnly(key.profile,32)||!marker||!validGameEntries(entries))return {};
    string a="NXCSAVE1";putle(a,key.title,8);a+=key.profile;putle(a,marker,8);putle(a,entries.size(),4);
    for(auto&e:entries){
        auto h=sha256(e.data);if(h.size()!=32)return {};
        a+=e.directory?char(1):char(0);putle(a,e.path.size(),2);putle(a,e.data.size(),4);a+=h;a+=e.path;a+=e.data;
        if(a.size()+32>realMax)return {};
    }
    auto h=sha256(a);if(h.size()!=32)return {};a+=h;return a;
}
inline bool decodeGame(const string&a,const GameKey&key,uint64_t&marker,GameEntries&out){
    marker=0;out.clear();if(a.size()<92||a.size()>realMax||a.compare(0,8,"NXCSAVE1")!=0||!hexOnly(key.profile,32))return false;
    size_t end=a.size()-32,at=8;uint64_t title=0,mark=0,n=0;
    if(sha256(a.substr(0,end))!=a.substr(end)||!takele(a,at,8,title)||title!=key.title||a.substr(at,32)!=key.profile)return false;
    at+=32;if(!takele(a,at,8,mark)||!mark||!takele(a,at,4,n)||!n||n>realEntriesMax)return false;
    GameEntries items;
    for(size_t i=0;i<n;i++){
        if(at>=end)return false;
        unsigned char kind=a[at++];uint64_t plen=0,len=0;
        if(kind>1||!takele(a,at,2,plen)||!takele(a,at,4,len)||at>end||end-at<32||plen>240||len>realMax)return false;
        string h=a.substr(at,32);at+=32;if(plen>end-at)return false;
        string path=a.substr(at,plen);at+=plen;if(len>end-at)return false;
        string data=a.substr(at,len);at+=len;if(sha256(data)!=h)return false;
        items.push_back({path,std::move(data),kind==1});
    }
    if(at!=end||!validGameEntries(items))return false;
    marker=mark;out=std::move(items);return true;
}
inline bool realScratch(const string&base,const GameKey&key,const string&arc,uint64_t attempt,string&dest){
    uint64_t marker=0;GameEntries entries;dest.clear();
    if(!decodeGame(arc,key,marker,entries)||!ensureDir(base))return false;
    string final=base+"/"+hex64(key.title)+"-"+hex64(marker)+"-"+hex64(attempt),temp=final+".partial";
    struct stat st{};
    if(stat(final.c_str(),&st)==0||errno!=ENOENT||mkdir(temp.c_str(),0700)!=0)return false;
    for(auto&e:entries){
        string path=temp+"/"+e.path;
        if(e.directory){if(mkdir(path.c_str(),0700)!=0)return false;continue;}
        FILE*f=fopen(path.c_str(),"wb");if(!f)return false;
        bool ok=fwrite(e.data.data(),1,e.data.size(),f)==e.data.size()&&fflush(f)==0;
        if(fclose(f)||!ok)return false;
        f=fopen(path.c_str(),"rb");if(!f)return false;
        string check(e.data.size(),0);size_t n=fread(check.data(),1,check.size(),f);
        bool readok=!ferror(f)&&fgetc(f)==EOF&&!ferror(f);
        if(fclose(f)||!readok||n!=check.size()||sha256(check)!=sha256(e.data)||check!=e.data)return false;
    }
    if(stat(final.c_str(),&st)==0||errno!=ENOENT||rename(temp.c_str(),final.c_str()))return false;
    dest=final;return true;
}
}
