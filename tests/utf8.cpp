#include "utf8.hpp"
#include <cassert>
#include <iostream>
int main(){
 auto width=[](const std::string& text){float sum=0;for(size_t i=0;i<text.size();){auto cp=nxtext::next(text,i);sum+=cp>=0x3000?20.f:10.f;}return sum;};
 const std::string longName="DRAGON QUEST MONSTERS: The Withered World – extra long title";
 auto fitted=nxtext::fitText(longName,120,width);assert(width(fitted)<=120&&fitted.size()>=3&&fitted.substr(fitted.size()-3)=="…");
 const std::string japanese="日本語の長いゲームタイトル";auto jp=nxtext::fitText(japanese,85,width);assert(width(jp)<=85&&jp.size()>=3&&jp.substr(jp.size()-3)=="…");
 assert(nxtext::fitText("ABC",30,width)=="ABC");assert(nxtext::fitText("ABC",5,width).empty());
 std::string valid;for(size_t i=0;i<jp.size();)nxtext::append(valid,nxtext::next(jp,i));assert(valid==jp);

    std::string s=u8"京都ザナドゥ é Việt",a=nxtext::label(s.c_str(),s.size());assert(a==s);
    size_t p=0;assert(nxtext::next(s,p)==0x4eac&&p==3);assert(nxtext::next(s,p)==0x90fd&&p==6);
    auto x=std::string(u8"あい");nxtext::pop(x);assert(x==u8"あ");nxtext::pop(x);assert(x.empty());
    assert(nxtext::label("\xC0\xAF",2)==u8"��");assert(nxtext::label("\xED\xA0\x80",3)==u8"���");
    assert(nxtext::label("a\n",2)=="a ");assert(nxtext::label(s.c_str(),s.size(),2)==u8"京都");
    std::cout<<"PASS Japanese kana/kanji, Vietnamese UTF-8, safe truncation and malformed sequence replacement\n";
}
