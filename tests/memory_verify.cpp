#include "stream_codec.hpp"
#include <cassert>
#include <cstdlib>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <new>
static size_t liveBytes=0,peakBytes=0;
struct alignas(std::max_align_t) Header{size_t n;};
void*operator new(std::size_t n){auto*p=static_cast<Header*>(std::malloc(sizeof(Header)+(n?n:1)));if(!p)throw std::bad_alloc();p->n=n;liveBytes+=n;peakBytes=std::max(peakBytes,liveBytes);return p+1;}
void operator delete(void*p) noexcept{if(p){auto*h=static_cast<Header*>(p)-1;liveBytes-=h->n;std::free(h);}}
void*operator new[](std::size_t n){return ::operator new(n);}
void operator delete[](void*p) noexcept{::operator delete(p);}
void operator delete(void*p,std::size_t) noexcept{::operator delete(p);}
void operator delete[](void*p,std::size_t) noexcept{::operator delete(p);}
int main(){using namespace nx;GameKey key{123,string(32,'A')};StreamInfo i,j;
    FILE*f=tmpfile();assert(f);
    {std::vector<StreamEntry> entries;string d(100,'a'), sub=d+"/"+string(100,'b');entries.push_back({d,true,0});entries.push_back({sub,true,0});for(unsigned n=0;n<4094;n++){char p[16];std::snprintf(p,sizeof p,"file%04u",n);entries.push_back({sub+"/"+string(p)+string(29,'x'),false,0});}
    assert(encodeStream(key,17,entries,[](const StreamEntry&,uint64_t,void*,size_t){return false;},[&](const void*p,size_t n){return fwrite(p,1,n,f)==n;},i));}
    assert(fflush(f)==0);
    auto read=[&](uint64_t off,void*p,size_t n){return !fseeko(f,off,SEEK_SET)&&fread(p,1,n,f)==n;};
    auto base=liveBytes;peakBytes=base;assert(verifyStream(read,i.archive,key,j)&&j.fullDigest==i.fullDigest);
    printf("verify without index: peak extra C++ allocation bytes=%zu\n",peakBytes-base);
    std::vector<ArchivePart> parts;base=liveBytes;peakBytes=base;
    assert(verifyStream(read,i.archive,key,j,&parts)&&parts.size()==4096&&j.fullDigest==i.fullDigest);
    printf("verify with index: peak extra C++ allocation bytes=%zu\n",peakBytes-base);
    fclose(f);
}
