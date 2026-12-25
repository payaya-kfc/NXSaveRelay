#pragma once
#include <array>
#include <cstring>
#include <string>
namespace nx {
// libnx FSP path IPC descriptors always read FS_MAX_PATH bytes, not strlen(path)+1.
constexpr size_t fixedPathCapacity=0x301;
struct FixedPath {
    std::array<char,fixedPathCapacity> bytes{};bool valid=false;
    explicit FixedPath(const std::string&s){if(!s.empty()&&s.size()<bytes.size()&&s.find('\0')==std::string::npos){std::memcpy(bytes.data(),s.data(),s.size());valid=true;}}
    const char* data()const{return bytes.data();}
};
}
