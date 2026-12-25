#include "export_check.hpp"
#include <cassert>
#include <iostream>
namespace nx{void logstep(const string&){} void progress(const string&){} string sha256(const string&s){StreamingHash h;return h.update(s.data(),s.size())?h.finish():string();}}
int main(){using namespace nx;GameKey k{1,string(32,'A')};string a=encodeGame(k,5,{{"save","sample",false}});CloudVersion v{"ID",hex64(5),"2026","real-save-v1",a.size(),hexBytes(sha256(a))};
auto read=[&](uint64_t off,void*p,size_t n){if(off>a.size()||n>a.size()-off)return false;memcpy(p,a.data()+off,n);return true;};
assert(matchesExport(k,v,read,a.size(),v.sha256Checksum));assert(!matchesExport(k,v,read,a.size(),""));assert(!matchesExport(k,v,read,a.size()-1,v.sha256Checksum));assert(!matchesExport({2,k.profile},v,read,a.size(),v.sha256Checksum));a[70]^=1;assert(!matchesExport(k,v,read,a.size(),v.sha256Checksum));
std::cout<<"PASS existing identical archive recognized; wrong key, missing checksum, truncated and corrupted files rejected\n";}
