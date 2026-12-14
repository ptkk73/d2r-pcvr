#include "rune_stock.h"
#include <cassert>
#include <cstdio>

using namespace framevr::runeguide::stock;
namespace {
Stone Tab(int sdk,bool read,int stat){Stone s;s.loose=true;s.advancedTab=true;s.sdkQuantity=sdk;s.unitRead=read;s.quantityStat=stat;return s;}
void OwnersStash() {
    // The owner's shared stash, 2026-12-14: Runes tab Tal 4, Tir emptied (0),
    // every unit's SDK quantity 1; a Mal loose in the personal stash.
    Stone mal;mal.loose=true;mal.sdkQuantity=1;
    const std::vector<Stone> stones{Tab(1,true,4),Tab(1,true,0),mal};
    const bool readable=StacksReadable(stones);
    assert(readable);
    assert(Count(stones[0],readable)==4);   // Tal: the whole stack
    assert(Count(stones[1],readable)==0);   // Tir: an empty slot is not a rune
    assert(Count(stones[2],readable)==1);   // Mal on a grid page
}
void Unreadable() {
    // No unit list, or the stat unused: the SDK's quantity, never zero.
    const std::vector<Stone> none{Tab(1,false,0),Tab(1,true,0)};
    assert(!StacksReadable(none));
    assert(Count(none[0],false)==1&&Count(none[1],false)==1);
    // Once readable, a tab stone whose unit was not found counts nothing
    // rather than guessing one.
    assert(Count(none[0],true)==0);
}
void Socketed() {
    Stone inSocket;inSocket.loose=false;inSocket.sdkQuantity=1;
    assert(Count(inSocket,false)==0&&Count(inSocket,true)==0);
    Stone stack;stack.loose=true;stack.sdkQuantity=3;  // a stackable on a grid page
    assert(Count(stack,true)==3);
}
}
int main() {
    OwnersStash();Unreadable();Socketed();
    std::puts("rune stock tests passed");
    return 0;
}
