#pragma once
#include "rune_guide.h"
#include "collection_view.h"
#include "loot_beams.h"
#include "vr_settings_draw.h"
#include <algorithm>
#include <sstream>
#include <vector>

namespace framevr::runeguide {
struct Recipe {
    std::string name,order,bases;
    std::array<int,34> need{};
};
using Recipes=std::vector<Recipe>;
inline Recipes Catalog(const collection::Library& library) {
    Recipes words;
    constexpr auto category=collection::Category::Runewords;
    for(uint32_t i=0;i<library.Size(category);++i) {
        const auto* entry=library.At(category,i);
        if(!entry||entry->extra.empty())continue;
        Recipe word{entry->name,collection::RuneNames(entry->extra),entry->base};
        std::istringstream input(entry->extra);
        std::string code;
        bool valid=true;
        while(input>>code) {
            const int n=lootbeams::RuneNumber(collection::Library::CodeOf(code));
            if(!n){valid=false;break;}
            ++word.need[n];
        }
        if(!valid)continue;
        // Collection splits some words into separate weapon and armor cards.
        auto same=std::find_if(words.begin(),words.end(),[&](const Recipe& r){
            return r.name==word.name&&r.order==word.order;
        });
        if(same==words.end())words.push_back(std::move(word));
        else if(same->bases!=word.bases)same->bases+=" "+word.bases;
    }
    for(auto& word:words)word.bases=collection::TypeNames(word.bases);
    return words;
}
inline void Paint(settings::draw::Painter& p,const Recipes& words,const Snapshot& stock) {
    using namespace settings::draw;
    struct Row {const Recipe* word;bool ready;};
    std::vector<Row> rows;
    int complete=0;
    for(const auto& word:words) {
        if(!word.need[stock.rune])continue;
        bool ready=stock.known;
        for(int i=1;i<=33;++i)if(stock.counts[i]<word.need[i])ready=false;
        rows.push_back({&word,ready});
        complete+=ready;
    }
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){
        return a.ready!=b.ready?a.ready:a.word->name<b.word->name;
    });
    const auto rune=collection::RuneNames(std::string("r")+(stock.rune<10?"0":"")+std::to_string(stock.rune));
    p.Fill({0,0,1280,1024},Color::Gold);
    p.Stone({4,4,1272,1016},Color::StashStone,.28f);
    p.TextFit(rune+"  /  Runewords",TextStyle::Title,{32,16,810,60},Color::Gold);
    const auto total=std::to_string(rows.size());
    p.TextFit(stock.known?std::to_string(complete)+" of "+total+" complete":total+" recipes",
              TextStyle::Strong,{840,16,406,60},Color::Text,Align::Trailing);
    p.TextFit(stock.known?"Inventory + stash   /   Runes in socket order":"Rune counts unavailable",
              TextStyle::Value,{32,77,1210,42},stock.known?Color::Text:Color::Warn);
    p.Line(24,128,1256,128,Color::Gold,2);
    if(rows.empty()) {
        p.TextFit(words.empty()?"Runeword catalog unavailable":"No recipes use this rune",
                  TextStyle::Label,{32,160,1216,64},Color::Text);
        return;
    }
    const int columns=rows.size()>12?2:1;
    const int perColumn=(int(rows.size())+columns-1)/columns;
    const float width=1232.f/columns,step=std::min(104.f,800.f/perColumn);
    for(int i=0;i<int(rows.size());++i) {
        const float x=24+(i/perColumn)*width,y=142+(i%perColumn)*step;
        const auto& row=rows[i];
        const auto& word=*row.word;
        const auto color=!stock.known?Color::Text:row.ready?Color::Ok:Color::Danger;
        p.Fill({x+3,y,width-6,step-4},Color::StashNiche,.88f);
        p.Fill({x+3,y,5,step-4},color);
        const float top=(step-4)*.5f;
        p.TextFit(word.name,TextStyle::Strong,{x+18,y,width*.54f,top},color);
        p.TextFit(word.bases,TextStyle::Small,{x+width*.57f,y,width*.40f,top},Color::Quiet,Align::Trailing);
        p.TextFit(word.order,TextStyle::Value,{x+18,y+top,width-36,top},Color::Text);
    }
    p.Line(24,954,1256,954,Color::Gold,2);
    if(stock.known) {
        p.TextFit("All runes owned",TextStyle::Strong,{32,960,590,54},Color::Ok,Align::Center);
        p.TextFit("Missing runes",TextStyle::Strong,{650,960,590,54},Color::Danger,Align::Center);
    }
}
}
