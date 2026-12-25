#include "resumable.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace nx;VirtualArchive a;assert(a.build(7)&&a.total>syntheticBytes);StreamInfo info;assert(verifyStream([&](uint64_t off,void*p,size_t n){return a.readAt(off,p,n);},a.total,{1,string(32,'A')},info));
 string url=upload+"?uploadType=resumable&upload_id=TEST";assert(safeSession(url)&&!safeSession("https://evil.example/upload/drive/v3/files?upload_id=TEST"));uint64_t next=0;assert(resumeOffset("bytes=0-1048575",a.total,next)&&next==transferChunk);assert(!resumeOffset("bytes=1-3",a.total,next)&&!resumeOffset("bytes=0-18446744073709551616",a.total,next));
 uint64_t accepted=0;unsigned sends=0,queries=0;bool lost=false;auto request=[&](const string&s,const string&data,const string&range){assert(s==url);Wire r;if(range.rfind("bytes */",0)==0){++queries;r.http=308;r.range="bytes=0-"+std::to_string(accepted-1);return r;}
 assert(range=="bytes "+std::to_string(accepted)+"-"+std::to_string(accepted+data.size()-1)+"/"+std::to_string(a.total));string x(data.size(),0);assert(a.readAt(accepted,x.data(),x.size())&&x==data);++sends;accepted+=data.size();
 if(!lost){lost=true;r.net=28;return r;}if(accepted==a.total){r.http=200;r.body=R"({"id":"TESTID"})";}else {r.http=308;r.range="bytes=0-"+std::to_string(accepted-1);}return r;};
 assert(sendChunks(a,url,"TESTID",request)&&queries==1&&accepted==a.total&&sends==17);
 assert(!sendChunks(a,url,"TESTID",[](const string&,const string&,const string&){Wire r;r.http=200;r.body=R"({"id":"TESTID"})";return r;}));
 assert(!sendChunks(a,url,"TESTID",[](const string&,const string&,const string&){Wire r;r.http=308;r.range="bytes=0-999999999";return r;}));
 unsigned attempts=0;assert(!sendChunks(a,url,"TESTID",[&](const string&,const string&,const string&){++attempts;Wire r;r.net=28;return r;})&&attempts==4);
 // Simulate process death after exactly one chunk; the first request after restart must query the accepted range.
 uint64_t saved=transferChunk;bool first=true;unsigned resumedChunks=0;
 assert(sendChunks(a,url,"TESTID",[&](const string&,const string&data,const string&range){Wire r;if(first){first=false;assert(data.empty()&&range=="bytes */"+std::to_string(a.total));r.http=308;r.range="bytes=0-"+std::to_string(saved-1);return r;}assert(range.rfind("bytes "+std::to_string(saved)+"-",0)==0);++resumedChunks;saved+=data.size();r.http=saved==a.total?200:308;if(r.http==200)r.body=R"({"id":"TESTID"})";else r.range="bytes=0-"+std::to_string(saved-1);return r;},true)&&saved==a.total&&resumedChunks==16);
 bool expired=false;assert(!sendChunks(a,url,"TESTID",[](const string&,const string&,const string&){Wire r;r.http=410;return r;},true,&expired)&&expired);
 assert(sendChunks(a,url,"TESTID",[](const string&,const string&data,const string&range){assert(data.empty()&&range.rfind("bytes */",0)==0);Wire r;r.http=200;r.body=R"({"id":"TESTID"})";return r;},true));
 std::cout<<"PASS 16 MiB virtual archive verification, bounded chunks, lost response status-query resume, wrong origin/range/premature success/retry cap, restart range query, completed and expired session\n";}
