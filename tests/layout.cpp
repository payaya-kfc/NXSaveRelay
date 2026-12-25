#include "layout_operations.hpp"
#include <cassert>
#include <iostream>
namespace nx {
void logstep(const string&){} void progress(const string&){}
static GameKey k{0x010074F013262000ULL,string(32,'A')},other{k.title,string(32,'B')};
static std::vector<string> folderObjects,archiveObjects;
static int serial=0,writes=0,blockAt=0;static bool corruptResponse=false,duplicateFolder=false;
static string printJson(cJSON*j){char*p=cJSON_PrintUnformatted(j);assert(p);string s=p;cJSON_free(p);return s;}
static string array(const std::vector<string>&v){string s="{\"files\":[";for(auto&e:v){if(s.back()!='[')s+=',';s+=e;}return s+"]}";}
static string archive(const GameKey&key,const string&id,const string&parent,const string&name,uint64_t marker,const string&created){
 return "{\"id\":"+quoted(id)+",\"name\":"+quoted(name)+",\"mimeType\":"+quoted(octet)+",\"parents\":["+quoted(parent)+"],\"size\":\"1000\",\"createdTime\":"+quoted(created)+",\"sha256Checksum\":"+quoted(string(64,'A'))+",\"appProperties\":{\"nxcloudDiagnostic\":\"real-save-v2\",\"nxcloudStatus\":\"verified\",\"nxcloudTitle\":"+quoted(hex64(key.title))+",\"nxcloudProfile\":"+quoted(key.profile)+",\"nxcloudMarker\":"+quoted(hex64(marker))+"}}";
}
Response transport(const string&m,const string&u,const string&,const string&,const string&tok){
 assert(m=="GET"&&tok=="TEST");
 if(u.find("layout-v2")!=string::npos){auto f=folderObjects;if(duplicateFolder&&!f.empty())f.push_back(f.front());return {200,0,array(f)};}
 if(u.find("folder-v1")!=string::npos)return {200,0,R"({"files":[{"id":"ROOT","name":"NXCloud","mimeType":"application/vnd.google-apps.folder"}]})"};
 return {200,0,array(archiveObjects)};
}
Wire mutate(const string&m,const string&u,const string&body){
 Wire r;if(++writes==blockAt){r.http=503;return r;}auto j=parse(body);assert(j);
 if(m=="POST"){
  assert(u==files+"?fields="+escape(folderFields));cJSON_AddStringToObject(j.get(),"id",("F"+std::to_string(++serial)).c_str());
  r.body=printJson(j.get());folderObjects.push_back(r.body);r.http=200;return r;
 }
 assert(m=="PATCH"&&u.rfind(files+"/",0)==0);
 auto at=files.size()+1,end=u.find('?',at);string id=u.substr(at,end-at);
 for(auto&raw:archiveObjects){auto a=parse(raw);if(str(a.get(),"id")!=id)continue;
  auto name=str(j.get(),"name");assert(!name.empty());cJSON_ReplaceItemInObject(a.get(),"name",cJSON_CreateString(name.c_str()));
  auto add=u.find("&addParents=");if(add!=string::npos){add+=12;auto rm=u.find("&removeParents=",add);assert(rm!=string::npos);string parent=u.substr(add,rm-add),old=u.substr(rm+15);assert(parentId(a.get())==old);
    const char*p=parent.c_str();auto parents=cJSON_CreateStringArray(&p,1);cJSON_ReplaceItemInObject(a.get(),"parents",parents);}
  raw=printJson(a.get());r.http=200;r.body=raw;
  if(corruptResponse){auto bad=parse(r.body);cJSON_ReplaceItemInObject(bad.get(),"sha256Checksum",cJSON_CreateString(string(64,'B').c_str()));r.body=printJson(bad.get());}
  return r;
 }
 assert(false);return r;
}
}
int main(){using namespace nx;Drive d;d.token="TEST";
 archiveObjects={archive(k,"OLD","ROOT",realName(k,hex64(1)),1,"2026-12-24T10:00:00Z"),archive(k,"NEW","ROOT",realName(k,hex64(2)),2,"2026-12-25T10:00:00Z"),archive(other,"OTHER","ROOT",realName(other,hex64(3)),3,"2026-12-25T11:00:00Z"),archive(k,"UNRELATED","ELSEWHERE",realName(k,hex64(4)),4,"2026-12-26T10:00:00Z")};
 Slots slots;DriveLayout layout;std::vector<LocatedArchive> all;
 assert(scanCatalog(d,slots,layout,&all)&&all.size()==3&&slots.size()==2&&slots[slotKey(k)].id=="NEW");
 assert(needsOrganization(layout,slots,all));
 size_t changed=0;blockAt=2;assert(!organizeArchives(layout,slots,all,mutate,changed)); // safe partial creation
 assert(scanCatalog(d,slots,layout,&all)&&all.size()==3&&slots[slotKey(k)].id=="NEW");
 blockAt=0;assert(organizeArchives(layout,slots,all,mutate,changed)&&changed==3);
 assert(layout.find(k.title,"","game")->name==hex64(k.title));
 assert(layout.find(k.title,k.profile,"profile")->name==k.profile);
 assert(scanCatalog(d,slots,layout,&all)&&all.size()==3&&slots[slotKey(k)].id=="NEW");
 for(auto&a:all){
  bool latest=slots[slotKey(a.key)].id==a.version.id;
  assert(a.name==(latest?"Latest.bin":historyName(a.version)));
  assert(a.parent==layout.find(a.key.title,a.key.profile,latest?"profile":"history")->id);
 }
 assert(!needsOrganization(layout,slots,all));
 int pre=writes;assert(organizeArchives(layout,slots,all,mutate,changed)&&changed==0&&writes==pre);
 duplicateFolder=true;assert(!scanCatalog(d,slots,layout,&all)&&slots.empty());duplicateFolder=false;
 assert(scanCatalog(d,slots,layout,&all));
 // A first upload in a new profile must start in its own profile folder, never root.
 GameKey fresh{k.title,string(32,'C')};
 string parent=ensureUploadParent(layout,fresh,mutate);
 assert(!parent.empty()&&parent!=layout.root&&layout.find(k.title,fresh.profile,"profile")->id==parent);
 archiveObjects.push_back(archive(fresh,"FRESH",parent,realName(fresh,hex64(5)),5,"2026-12-25T12:00:00Z"));
 assert(scanCatalog(d,slots,layout,&all,&fresh)&&all.size()==1&&all[0].parent==parent);
 assert(needsOrganization(layout,slots,all));
 corruptResponse=true;assert(!organizeArchives(layout,slots,all,mutate,changed));corruptResponse=false;
 assert(scanCatalog(d,slots,layout,&all,&fresh)&&all.size()==1&&slots[slotKey(fresh)].id=="FRESH");
 assert(organizeArchives(layout,slots,all,mutate,changed)&&!needsOrganization(layout,slots,all));
 assert(all[0].name=="Latest.bin"&&all[0].parent==parent);
 assert(scanCatalog(d,slots,layout,&all,&k)&&all.size()==2);
 assert(!needsOrganization(layout,slots,all));
 auto onlyOld=all;onlyOld.erase(std::remove_if(onlyOld.begin(),onlyOld.end(),[&](auto&a){return a.version.id=="NEW";}),onlyOld.end());
 pre=writes;assert(!organizeArchives(layout,slots,onlyOld,mutate,changed)&&pre==writes);
 // Missing checksum blocks all writes before creating folders.
 all.front().version.sha256Checksum="";pre=writes;assert(!organizeArchives(layout,slots,all,mutate,changed)&&writes==pre);
 std::cout<<"PASS mixed flat/nested library, exact Title ID/Profile/Latest.bin, history, idempotent migration, separate profiles, unrelated files excluded, partial move recovery, checksum guard, fresh profile staging and one-way migration\n";
}
