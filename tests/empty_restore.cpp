#include "empty_restore.hpp"
#include <cassert>
#include <map>
#include <iostream>
namespace nx {string sha256(const string&s){StreamingHash h;return h.update(s.data(),s.size())?h.finish():string();}}
struct EmptyMock {
    std::map<std::string,std::string>files;std::set<std::string>dirs;std::string current;int writes=0,commits=0;bool fail=false,space=true;
    bool empty(){return files.empty()&&dirs.empty();}
    bool enoughSpace(uint64_t){return space;}
    bool mkdir(const nx::StreamEntry&e){return dirs.insert(e.path).second;}
    bool begin(const nx::StreamEntry&e){current=e.path;return files.emplace(e.path,std::string(e.size,'\0')).second;}
    bool write(uint64_t off,const void*p,size_t n){++writes;if(fail)return false;memcpy(files.at(current).data()+off,p,n);return true;}
    bool end(){current.clear();return true;}
    bool commit(){++commits;return true;}
    bool match(const std::vector<nx::ArchivePart>&parts){if(parts.size()!=files.size()+dirs.size())return false;for(auto&p:parts){if(p.entry.directory){if(!dirs.count(p.entry.path))return false;}else if(!files.count(p.entry.path)||nx::sha256(files.at(p.entry.path))!=p.hash)return false;}return true;}
};
int main(){using namespace nx;GameKey key{1,string(32,'A')};auto data=encodeGame(key,9,{{"dir","",true},{"dir/file","synthetic payload",false}});assert(!data.empty());
auto read=[&](uint64_t off,void*p,size_t n){if(off>data.size()||n>data.size()-off)return false;memcpy(p,data.data()+off,n);return true;};
EmptyMock ok;assert(restoreEmpty(key,read,data.size(),ok)==StreamRestoreResult::Restored&&ok.commits==1&&ok.files.at("dir/file")=="synthetic payload");
EmptyMock old;old.files["existing"]="unchanged";assert(restoreEmpty(key,read,data.size(),old)==StreamRestoreResult::Rejected&&old.writes==0&&old.commits==0&&old.files.at("existing")=="unchanged");
EmptyMock small;small.space=false;assert(restoreEmpty(key,read,data.size(),small)==StreamRestoreResult::Rejected&&small.empty());
EmptyMock bad;bad.fail=true;assert(restoreEmpty(key,read,data.size(),bad)==StreamRestoreResult::Uncertain&&bad.commits==0);
EmptyMock wrong;assert(restoreEmpty({1,string(32,'B')},read,data.size(),wrong)==StreamRestoreResult::Rejected&&wrong.empty());data.back()^=1;assert(restoreEmpty(key,read,data.size(),wrong)==StreamRestoreResult::Rejected&&wrong.empty());
std::cout<<"PASS empty save create/import, existing save untouched, insufficient capacity and wrong profile/corruption blocked, interrupted write never commits\n";
}
