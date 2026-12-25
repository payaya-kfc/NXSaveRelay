#include "stream_codec.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace nx;GameKey key{123,string(32,'A')};
    auto archive=[&](uint64_t marker,const std::string&name,const std::string&data){
        std::string blob;StreamInfo i;assert(encodeStream(key,marker,{{name,false,data.size()}},[&](const StreamEntry&,uint64_t off,void*p,size_t n){memcpy(p,data.data()+off,n);return true;},[&](const void*p,size_t n){blob.append(static_cast<const char*>(p),n);return true;},i));return blob;
    };
    auto verify=[&](const string&blob,string&fingerprint){StreamInfo i;return verifyStream([&](uint64_t off,void*p,size_t n){if(off>blob.size()||n>blob.size()-off)return false;memcpy(p,blob.data()+off,n);return true;},blob.size(),key,i,nullptr,&fingerprint);};
    string a,b,c,d,e;auto first=archive(1,"file","abc");
    assert(verify(first,a)&&verify(archive(2,"file","abc"),b)&&a==b&&hexOnly(a,64));
    assert(verify(archive(3,"file","abd"),c)&&a!=c);
    assert(verify(archive(4,"other","abc"),d)&&a!=d);
    assert(verify(archive(5,"file","abcd"),e)&&a!=e);
    first.back()^=1;assert(!verify(first,a)&&a.empty());
    std::cout<<"PASS verified content fingerprint ignores marker, detects byte/path/size changes, rejects corrupt archive\n";
}
