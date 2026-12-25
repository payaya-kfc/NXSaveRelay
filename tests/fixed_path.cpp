#include "fixed_path.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace nx;static_assert(fixedPathCapacity==769);FixedPath p("/config/run/capture.bin");assert(p.valid&&std::string(p.data())=="/config/run/capture.bin");for(size_t i=23;i<p.bytes.size();i++)assert(p.bytes[i]==0);FixedPath max(std::string(768,'x'));assert(max.valid&&max.bytes[768]==0);FixedPath too(std::string(769,'x'));assert(!too.valid);FixedPath empty("");assert(!empty.valid);FixedPath nul(std::string("x\0y",3));assert(!nul.valid);std::cout<<"PASS 769-byte zero-padded FSP path buffers; length and embedded NUL guards\n";}
