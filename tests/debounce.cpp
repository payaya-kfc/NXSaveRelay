#include "debounce.hpp"
#include <cassert>
#include <iostream>
int main(){nx::SelectionDebounce d;d.select(0);assert(!d.take(999));d.select(999);assert(!d.take(1000));assert(!d.take(1998));auto a=d.take(1999);assert(a&&d.current(a)&&!d.take(3000));d.select(2000);assert(!d.current(a));assert(!d.take(2999));auto b=d.take(3000);assert(b&&b!=a&&d.current(b));d.cancel();assert(!d.current(b)&&!d.take(4000));d.select(5000);d.select(5300);d.select(5900);assert(!d.take(6899)&&d.take(6900));std::cout<<"PASS 1-second debounce, rapid scroll supersedes prior selection, stale completion rejected, cancellation invalidates work\n";}
