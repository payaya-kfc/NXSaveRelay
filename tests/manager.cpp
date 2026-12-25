#include "manager_catalog.hpp"
#include "manager_ui.hpp"
#include "portable_save.hpp"
#include <cassert>
#include <iostream>
namespace nx {
void logstep(const string&){} void progress(const string&){}
string sha256(const string&s){StreamingHash h;return h.update(s.data(),s.size())?h.finish():string();}
static GameKey a{0x0100000000000001ULL,string(32,'A')},b{a.title,string(32,'B')};
static int mode=0;
static string object(const GameKey&key,uint64_t marker,const string&id,const string&date){
return "{\"id\":\""+id+"\",\"parents\":[\"FOLDER\"],\"name\":\""+realName(key,hex64(marker))+"\",\"mimeType\":\""+octet+"\",\"size\":\"1000\",\"createdTime\":\""+date+"\",\"appProperties\":{\"nxcloudDiagnostic\":\"real-save-v2\",\"nxcloudStatus\":\"verified\",\"nxcloudTitle\":\""+hex64(key.title)+"\",\"nxcloudProfile\":\""+key.profile+"\",\"nxcloudMarker\":\""+hex64(marker)+"\"}}";
}
Response transport(const string&m,const string&u,const string&,const string&,const string&tok){
assert(m=="GET"&&tok=="TEST");
if(u.find("layout-v2")!=string::npos)return {200,0,R"({"files":[]})"};
if(u.find("folder-v1")!=string::npos)return {200,0,mode==4?"{\"files\":[]}":R"({"files":[{"id":"FOLDER","name":"NXCloud","mimeType":"application/vnd.google-apps.folder"}]})"};
if(u.find("&pageToken=")==string::npos)return {200,0,"{\"nextPageToken\":\"SECOND\",\"files\":["+object(a,1,"OLD","2026-12-24T10:00:00Z")+"]}"};
if(mode==1)return {429,0,""};
if(mode==2)return {200,0,"{\"nextPageToken\":\"SECOND\",\"files\":[]}"};
if(mode==5)return {200,0,"{\"files\":["+object(a,2,"NEW","2026-12-24T10:00:00.001Z")+"]}"};
if(mode==6)return {200,0,"{\"files\":["+object(a,2,"NEW","2026-12-24T10:00:00.000Z")+"]}"};
if(mode==7)return {200,0,"{\"files\":["+object(a,2,"NEW","invalid")+"]}"};
if(mode==3)return {200,0,"{\"files\":["+object(a,2,"NEW","2026-12-24T10:00:00Z")+"]}"};
return {200,0,"{\"files\":["+object(a,2,"NEW","2026-12-24T11:00:00Z")+","+object(b,3,"OTHER","2026-12-24T12:00:00Z")+"]}"};
}
}
int main(){
using namespace nx;
assert(!actions(SaveState::Unknown).upload&&!actions(SaveState::Unknown).download);
assert(!actions(SaveState::Synced).upload&&!actions(SaveState::Synced).download);
assert(actions(SaveState::LocalOnly).upload&&!actions(SaveState::LocalOnly).download);
assert(!actions(SaveState::CloudOnly).upload&&actions(SaveState::CloudOnly).download);
assert(actions(SaveState::Different).upload&&actions(SaveState::Different).download);
Drive d;d.token="TEST";Slots out;assert(listCatalog(d,out)&&out.size()==2&&out[slotKey(a)].id=="NEW"&&out[slotKey(b)].id=="OTHER");
for(mode=1;mode<=3;mode++)assert(!listCatalog(d,out)&&out.empty());mode=4;assert(listCatalog(d,out)&&out.empty());
mode=5;assert(listCatalog(d,out)&&out.size()==1&&out[slotKey(a)].id=="NEW");
for(mode=6;mode<=7;mode++)assert(!listCatalog(d,out)&&out.empty());
using manager_ui::SaveCommand;using manager_ui::available;
assert(!available(SaveCommand::Upload,SaveState::Synced,true,true,true));
assert(!available(SaveCommand::Download,SaveState::Synced,true,true,true));
assert(available(SaveCommand::Import,SaveState::Synced,true,true,true));
assert(!available(SaveCommand::Upload,SaveState::Different,true,false,true));
assert(!available(SaveCommand::Download,SaveState::Different,true,true,false));
assert(!available(SaveCommand::Import,SaveState::Synced,false,true,true));
assert(available(SaveCommand::Auto,SaveState::Unknown,false,true,false));
assert(!available(SaveCommand::Auto,SaveState::CloudOnly,true,false,true));
manager_ui::LiveUiState idle{"Library loaded.","",false,false,false,-1};
auto next=idle;assert(next==idle);next.toast=true;assert(!(next==idle));
next=idle;next.worker=2;assert(!(next==idle));
next=idle;next.busy="Checking";assert(!(next==idle));
next=idle;next.status="Session expired";assert(!(next==idle));
next=idle;next.linking=true;assert(!(next==idle));
next=idle;next.boot=true;assert(!(next==idle));

GameEntries gameFiles={{"dir","",true},{"dir/save","synthetic user data",false}};
auto raw=encodeGame(a,1,gameFiles);assert(!raw.empty()&&raw.find("synthetic user data")!=string::npos);
auto read=[&](uint64_t i,void*p,size_t n){if(i>raw.size()||n>raw.size()-i)return false;memcpy(p,raw.data()+i,n);return true;};
string dst;auto sink=[&](const void*p,size_t n){dst.append(static_cast<const char*>(p),n);return true;};StreamInfo info;
assert(rebindArchive(read,raw.size(),a,b,9,sink,info));uint64_t marker;GameEntries decoded;
assert(decodeGame(dst,b,marker,decoded)&&marker==9&&decoded[1].data==gameFiles[1].data);
assert(!decodeGame(dst,a,marker,decoded));dst.clear();assert(!rebindArchive(read,raw.size(),b,a,9,sink,info)&&dst.empty());
assert(!rebindArchive(read,raw.size(),a,{2,b.profile},9,sink,info)&&dst.empty());
raw[raw.size()-1]^=1;assert(!rebindArchive(read,raw.size(),a,b,9,sink,info)&&dst.empty());
std::cout<<"PASS normalized fractional timestamps, unified action gating, catalog pagination, separate profiles, incomplete/loop/ambiguous search fails closed, empty folder, synchronized buttons disabled, unencrypted portable rebind, wrong title/source/corrupt rejected\n";
}
