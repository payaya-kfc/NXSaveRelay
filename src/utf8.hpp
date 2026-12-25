#pragma once
#include <cstdint>
#include <string>
#include <cstddef>
namespace nxtext {
inline uint32_t next(const std::string&s,size_t&pos){
    if(pos>=s.size())return 0;
    unsigned char first=s[pos++];if(first<0x80)return first;
    unsigned n=first>=0xC2&&first<=0xDF?1:first>=0xE0&&first<=0xEF?2:first>=0xF0&&first<=0xF4?3:0;
    if(!n||s.size()-pos<n)return 0xFFFD;
    uint32_t cp=first&((1u<<(6-n))-1);
    for(unsigned i=0;i<n;i++){unsigned char b=s[pos+i];if((b&0xC0)!=0x80)return 0xFFFD;cp=(cp<<6)|(b&63);}
    if((n==1&&cp<0x80)||(n==2&&cp<0x800)||(n==3&&cp<0x10000)||cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF))return 0xFFFD;
    pos+=n;return cp;
}
inline void append(std::string&s,uint32_t cp){
    if(cp<0x80)s+=char(cp);
    else if(cp<0x800){s+=char(0xC0|(cp>>6));s+=char(0x80|(cp&63));}
    else if(cp<0x10000){s+=char(0xE0|(cp>>12));s+=char(0x80|((cp>>6)&63));s+=char(0x80|(cp&63));}
    else{s+=char(0xF0|(cp>>18));s+=char(0x80|((cp>>12)&63));s+=char(0x80|((cp>>6)&63));s+=char(0x80|(cp&63));}
}
inline std::string label(const char*s,size_t n,size_t limit=128){
    size_t len=0;while(len<n&&s[len])++len;std::string input(s,len),out;
    for(size_t i=0,count=0;i<input.size()&&count<limit;++count){auto cp=next(input,i);if(cp<32||cp==127)cp=' ';append(out,cp);}
    return out;
}
inline void pop(std::string&s){if(s.empty())return;size_t i=s.size()-1;while(i&&(static_cast<unsigned char>(s[i])&0xC0)==0x80)--i;s.resize(i);}
// Fit by rendered pixel width, not byte length; never split a UTF-8 codepoint.
template<class Measure>
inline std::string fitText(std::string text,float width,Measure measure){
    if(width<=0)return {};
    if(measure(text)<=width)return text;
    const std::string ellipsis="…";
    if(measure(ellipsis)>width)return {};
    while(!text.empty()&&measure(text+ellipsis)>width)pop(text);
    return text+ellipsis;
}
}
