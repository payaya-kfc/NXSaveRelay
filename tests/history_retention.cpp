#include "history_retention.hpp"
#include <cassert>
#include <iostream>
namespace nx {
void logstep(const string&){} void progress(const string&){}
static GameKey k{0x010074F013262000ULL,string(32,'A')},other{k.title,string(32,'B')};
static DriveLayout makeLayout(){
 DriveLayout l;l.root="ROOT";assert(l.add({"GAME","ROOT",hex64(k.title),"game",{k.title,""}}));
 for(auto&v:{k,other}){
  string p="P"+v.profile.substr(0,1),h="H"+v.profile.substr(0,1);
  assert(l.add({p,"GAME",v.profile,"profile",v}));assert(l.add({h,p,"History","history",v}));
 }assert(l.validate());return l;
}
static LocatedArchive make(const GameKey&key,int n,bool latest,const string&date=""){
 LocatedArchive a;a.key=key;a.version={key.profile.substr(0,1)+std::to_string(n),hex64(n),date.empty()?"2026-12-"+std::to_string(10+n)+"T10:00:00Z":date,"real-save-v2",1000,string(64,'A')};
 a.parent=(latest?"P":"H")+key.profile.substr(0,1);a.name=latest?"Latest.bin":historyName(a.version);return a;
}
static string object(const LocatedArchive&a,bool trashed,bool owner=true,bool canTrash=true){
 auto&v=a.version;
 return "{\"id\":"+quoted(v.id)+",\"name\":"+quoted(a.name)+",\"mimeType\":"+quoted(octet)+",\"parents\":["+quoted(a.parent)+"],\"size\":"+quoted(std::to_string(v.bytes))+",\"createdTime\":"+quoted(v.created)+",\"sha256Checksum\":"+quoted(v.sha256Checksum)+",\"trashed\":"+(trashed?"true":"false")+",\"ownedByMe\":"+(owner?"true":"false")+",\"capabilities\":{\"canTrash\":"+(canTrash?"true":"false")+"},\"appProperties\":{\"nxcloudDiagnostic\":"+quoted(v.kind)+",\"nxcloudStatus\":\"verified\",\"nxcloudTitle\":"+quoted(hex64(a.key.title))+",\"nxcloudProfile\":"+quoted(a.key.profile)+",\"nxcloudMarker\":"+quoted(v.marker)+"}}";
}
static std::vector<LocatedArchive> rows;
static std::set<string> trashed;
static unsigned writes=0;
static bool changeLatest=false,denyTrash=false,changeVictim=false,failPatch=false,incomplete=false;
static Wire req(const string&m,const string&u,const string&body){
 assert(m=="GET"||m=="PATCH");
 auto start=files.size()+1;auto end=u.find('?',start);assert(end!=string::npos);auto id=u.substr(start,end-start);
 auto i=std::find_if(rows.begin(),rows.end(),[&](auto&a){return a.version.id==id;});assert(i!=rows.end());
 Wire r;r.http=200;auto a=*i;
 if(m=="GET"){assert(body.empty());if(changeLatest&&a.name=="Latest.bin")a.version.sha256Checksum=string(64,'B');
  if(changeVictim&&a.name!="Latest.bin")a.parent="PA";
  r.body=object(a,trashed.count(id),true,!denyTrash);return r;}
 assert(body=="{\"trashed\":true}");assert(a.parent=="HA"&&a.name!="Latest.bin");
 ++writes;if(failPatch){r.http=503;return r;}
 trashed.insert(id);r.body=object(a,true);return r;
}
Response transport(const string&m,const string&u,const string&,const string&,const string&t){
 assert(m=="GET"&&t=="TEST"&&u.find("nxcloudTitle")!=string::npos&&u.find("nxcloudProfile")!=string::npos);
 string s="{\"files\":[";for(auto&a:rows)if(sameKey(a.key,k)&&!trashed.count(a.version.id)){if(s.back()!='[')s+=',';s+=object(a,false);}
 s+="]";if(incomplete)s+=",\"incompleteSearch\":true";return {200,0,s+"}"};
}
}
int main(){using namespace nx;DriveLayout l=makeLayout();Slots current;
 rows={make(k,1,false),make(k,2,false),make(k,3,false),make(k,4,false),make(k,5,false),make(k,6,true),make(other,1,false),make(other,2,true)};
 current.emplace(slotKey(k),rows[5].version);current.emplace(slotKey(other),rows[7].version);
 assert(chronological("2026-12-25T10:00:00.001Z")>chronological("2026-12-25T10:00:00Z"));
 assert(chronological("2026-12-25T10:00:00+07:00").empty());
 std::vector<RetireAction>plan;assert(planHistory(l,current,rows,plan)&&plan.size()==2&&plan[0].old->version.id=="A2"&&plan[1].old->version.id=="A1");
 size_t retired=0;changeLatest=true;assert(!applyHistory(l,current,rows,req,retired)&&retired==0&&writes==0);changeLatest=false;
 denyTrash=true;assert(!applyHistory(l,current,rows,req,retired)&&writes==0);denyTrash=false;
 changeVictim=true;assert(!applyHistory(l,current,rows,req,retired)&&writes==0);changeVictim=false;
 auto bad=rows;bad[0].version.sha256Checksum="";assert(!planHistory(l,current,bad,plan)&&plan.empty());
 bad=rows;bad[0].parent="ROOT";assert(!planHistory(l,current,bad,plan)&&plan.empty());
 bad=rows;bad[0].version.created=bad[1].version.created;assert(!planHistory(l,current,bad,plan)&&plan.empty());
 bad=rows;bad[0].version.created="2026-12-30T10:00:00Z";assert(!planHistory(l,current,bad,plan));
 failPatch=true;assert(!applyHistory(l,current,rows,req,retired)&&retired==0&&trashed.empty());failPatch=false;
 assert(applyHistory(l,current,rows,req,retired)&&retired==2&&trashed==std::set<string>({"A1","A2"}));
 std::vector<LocatedArchive> left;for(auto&a:rows)if(!trashed.count(a.version.id))left.push_back(a);
 assert(planHistory(l,current,left,plan)&&plan.empty());
 unsigned before=writes;assert(applyHistory(l,current,left,req,retired)&&retired==0&&writes==before);
 Drive d;d.token="TEST";std::vector<LocatedArchive> slot;
 assert(listRetentionSlot(d,l,k,slot)&&slot.size()==4);Slots only{{slotKey(k),current[slotKey(k)]}};assert(planHistory(l,only,slot,plan)&&plan.empty());
 incomplete=true;assert(!listRetentionSlot(d,l,k,slot)&&slot.empty());
 std::cout<<"PASS Latest+3 per exact slot; separate profile isolation; timestamp order; malformed/flat/missing checksum fail closed; stale current, moved victim, permission denial block trash; retry-safe no permanent deletes\n";
}
