#include "list_navigation.hpp"
#include <cassert>
#include <iostream>
int main(){
 using namespace nxui;
 assert(menuMove(0,0,true)==0&&listStart(0,0)==0);
 assert(menuMove(0,4,true)==1&&menuMove(3,4,true)==3&&menuMove(3,4,false)==2);
 assert(listStart(4,30)==0&&listStart(5,30)==1&&listStart(29,30)==25);
 for(std::size_t count=1;count<300;++count)for(std::size_t selected=0;selected<count;++selected){
  auto start=listStart(selected,count);assert(selected>=start&&selected<start+listCapacity);
  assert(menuMove(selected,count,true)<count&&menuMove(selected,count,false)<count);
 }
 std::cout<<"PASS vertical list bounds, partial viewport, and menu action selection\n";
}
