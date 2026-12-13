#pragma once
#include "rune_guide.h"
#include "rune_book.h"
#include "collection_view.h"
#include "loot_beams.h"
#include "vr_settings_draw.h"
#include <algorithm>
#include <sstream>
#include <vector>

namespace framevr::runeguide {
// The collection catalog gives the word modifiers only. Each socket also
// contributes its own effect, including repeated copies of the same rune.
inline const char* SocketBonus(int n,const std::string& type) {
    struct Effect {const char* weapon;const char* armor=nullptr;const char* shield=nullptr;};
    static constexpr Effect effects[]={
        {""},
        {"+50 Attack Rating, +1 Light Radius","+15 Defense, +1 Light Radius"},
        {"+75% Damage and +50 Attack Rating vs Undead","15% Slower Stamina Drain","7% Increased Chance of Blocking"},
        {"+2 Mana after each Kill"},
        {"Knockback","+30 Defense vs Missile"},
        {"-25% Target Defense","Regenerate Mana 15%"},
        {"+9 Maximum Damage","15% Damage Taken Goes to Mana"},
        {"+75 Poison Damage over 5 seconds","Poison Resist +30%","Poison Resist +35%"},
        {"Adds 5-30 Fire Damage","Fire Resist +30%","Fire Resist +35%"},
        {"Adds 1-50 Lightning Damage","Lightning Resist +30%","Lightning Resist +35%"},
        {"Adds 3-14 Cold Damage (3 seconds)","Cold Resist +30%","Cold Resist +35%"},
        {"7% Life Stolen per Hit","Attacker Takes Damage of 14"},
        {"+9 Minimum Damage","Damage Reduced by 7"},
        {"20% Increased Attack Speed","20% Faster Hit Recovery","20% Faster Block Rate"},
        {"Hit Causes Monster to Flee 25%","Replenish Life +7"},
        {"Requirements -20%","Requirements -15%"},
        {"+10 Vitality"},{"+10 Energy"},{"+10 Dexterity"},{"+10 Strength"},
        {"75% Extra Gold from Monsters","50% Extra Gold from Monsters"},
        {"+75% Damage and +100 Attack Rating vs Demons","+30% Enhanced Defense"},
        {"25% Chance of Open Wounds","All Resistances +15","All Resistances +22"},
        {"Prevent Monster Heal","Magic Damage Reduced by 7"},
        {"30% Better Chance of Getting Magic Items","25% Better Chance of Getting Magic Items"},
        {"+20% Bonus to Attack Rating","+5% Maximum Poison Resist"},
        {"7% Mana Stolen per Hit","+5% Maximum Fire Resist"},
        {"+50% Enhanced Damage","+5% Maximum Cold Resist"},
        {"20% Deadly Strike","+5% Maximum Lightning Resist"},
        {"Hit Blinds Target","Increase Maximum Mana 5%","+50 Mana"},
        {"20% Chance of Crushing Blow","Damage Reduced by 8%"},
        {"Ignore Target Defense","Increase Maximum Life 5%","+50 Life"},
        {"Freezes Target +3","Cannot Be Frozen"},
        {"Indestructible"}
    };
    const auto& e=effects[n];
    const bool shield=type=="shld"||type=="pala"||type=="grim"||type=="head"||type=="ashd";
    if(shield&&e.shield)return e.shield;
    if((shield||type=="tors"||type=="helm")&&e.armor)return e.armor;
    return e.weapon;
}

inline Book BuildBook(const collection::Library& library) {
    Book book;
    constexpr auto category=collection::Category::Runewords;
    for(uint32_t i=0;i<library.Size(category);++i){
        const auto* e=library.At(category,i);
        if(!e||e->extra.empty())continue;
        Page page{e->name,collection::TypeNames(e->base),collection::RuneNames(e->extra),e->level,{},{},{}};
        std::istringstream mods(e->stats),codes(e->extra);
        std::string line;
        while(std::getline(mods,line,'|')){
            // Older catalogs flatten tri-element damage and round level scaling to zero.
            if((e->name=="Famine"||e->name=="Harmony")&&line.find("Minimum Fire Damage")!=std::string::npos)
                line=std::string("Adds ")+(e->name=="Famine"?"50-200":"55-160")+" each of Fire, Lightning and Cold Damage";
            if(line.find("(0 per Level)")!=std::string::npos){
                if(e->name=="Leaf")line="+2 Defense per character level";
                if(e->name=="Fortitude")line="+1-1.5 Life per character level";
            }
            if(!line.empty())page.stats.push_back(line);
        }
        if(e->name=="Famine"&&e->stats.find("Ethereal")==std::string::npos)page.stats.push_back("Ethereal");
        if(e->name=="Holy Thunder"&&e->stats.find("Maximum Damage")==std::string::npos)page.stats.push_back("+10 to Maximum Damage");
        if(page.stats.empty())page.stats.push_back("Word modifiers unavailable in this catalog");
        while(codes>>line){
            const int n=lootbeams::RuneNumber(collection::Library::CodeOf(line));
            if(n)page.sockets.push_back(n);
            if(n)page.bonuses.push_back(collection::RuneNames(line)+"   /   "+SocketBonus(n,e->type));
        }
        book.push_back(std::move(page));
    }
    std::sort(book.begin(),book.end(),[](const Page& a,const Page& b){
        return a.name==b.name?a.bases<b.bases:a.name<b.name;
    });
    return book;
}

struct Recipe {
    std::string name,order,bases;
    std::string accepted{};
    std::array<int,34> need{};
    std::vector<int> sockets{};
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
            word.sockets.push_back(n);
        }
        if(!valid)continue;
        // Collection splits some words into separate weapon and armor cards.
        auto same=std::find_if(words.begin(),words.end(),[&](const Recipe& r){
            return r.name==word.name&&r.order==word.order;
        });
        if(same==words.end())words.push_back(std::move(word));
        else if(same->bases!=word.bases)same->bases+=" "+word.bases;
    }
    for(auto& word:words){
        word.accepted=word.bases;
        word.bases=collection::TypeNames(word.accepted);
    }
    return words;
}
inline void Order(settings::draw::Painter& p,std::string_view names,const std::vector<int>& sockets,
                  const Snapshot& stock,settings::draw::RectF box){
    using namespace settings::draw;
    auto remaining=stock.counts;
    std::string_view order=names;
    std::array<Span,6> spans{};
    int count=0;
    for(int n:sockets){
        if(count==6)break;
        const auto space=order.find(' ');
        const auto length=space==order.npos?order.size():space+1;
        spans[count++]={order.substr(0,length),!stock.known?Color::Text:
                        remaining[n]-- > 0?Color::Ok:Color::Danger};
        order.remove_prefix(length);
    }
    p.Spans(spans.data(),count,TextStyle::Value,box,Align::Leading,false);
}

inline bool Ready(const Page& word,const Snapshot& stock){
    if(!stock.known||word.sockets.empty())return false;
    auto left=stock.counts;
    for(int n:word.sockets)if(--left[n]<0)return false;
    return true;
}

// The same layout drives laser hit testing and the background painter.
inline void Browse(const Book& book,Browser& state,const Snapshot& stock,
                   settings::draw::Painter* painter=nullptr,float x=-1,float y=-1,bool click=false){
    using namespace settings::draw;
    std::vector<int> rows;
    for(int i=0;i<int(book.size());++i)
        if(!state.only||Ready(book[i],stock))rows.push_back(i);
    const int pages=std::max(1,(int(rows.size())+PerPage-1)/PerPage);
    state.page=std::clamp(state.page,0,pages-1);
    auto selected=std::find(rows.begin(),rows.end(),state.entry);
    if(selected==rows.end())state.entry=-1;
    const int pos=int(selected-rows.begin());
    const bool detail=state.entry>=0;
    if(detail)state.page=pos/PerPage;
    if(!painter)state.hover=0;
    auto button=[&](int id,RectF r,const std::string& label,bool enabled=true){
        if(!painter&&enabled&&x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h)state.hover=id;
        if(painter){
            const bool lit=state.hover==id;
            painter->Fill(r,lit?Color::Gold:Color::StashNiche);
            painter->TextFit(label,TextStyle::Strong,{r.x+8,r.y,r.w-16,r.h},
                !enabled?Color::Quiet:lit?Color::StashNiche:Color::Gold,Align::Center);
        }
        return !painter&&click&&state.hover==id;
    };
    if(painter){
        painter->Fill({0,0,1280,1024},Color::Gold);
        painter->Stone({4,4,1272,1016},Color::StashStone,.28f);
        painter->TextFit(detail?book[state.entry].name:"Runewords",TextStyle::Title,{32,16,545,76},Color::Gold);
        painter->TextFit(!stock.known?"Inventory and stash counts unavailable":
            "Inventory + stash   /   Rune check only   /   Matching base required",
            TextStyle::Value,{32,94,1216,46},stock.known?Color::Text:Color::Warn);
    }
    if(button(1,{1010,18,240,74},detail?"Back to list":"Close")){
        if(detail)state.entry=-1;else state.open=false;
        return;
    }
    if(button(2,{590,18,400,74},"    Craftable only",stock.known||state.only)){
        state.only=!state.only;state.page=0;state.entry=-1;return;
    }
    if(painter){
        painter->Fill({612,36,38,38},Color::Text);
        painter->Fill({616,40,30,30},Color::StashNiche);
        if(state.only)painter->Fill({621,45,20,20},Color::Ok);
    }
    const int current=detail?pos:state.page,total=detail?int(rows.size()):pages;
    const int direction=button(3,{30,924,350,76},"Previous",current>0)?-1:
                        button(4,{900,924,350,76},"Next",current+1<total)?1:0;
    if(direction){
        if(detail){state.entry=rows[pos+direction];state.page=(pos+direction)/PerPage;}
        else state.page+=direction;
        return;
    }
    if(painter)painter->TextFit(std::to_string(current+1)+" / "+std::to_string(total),
        TextStyle::Strong,{390,924,500,76},Color::Text,Align::Center);
    if(detail){
        if(!painter)return;
        const auto& word=book[state.entry];
        painter->TextFit("Level "+std::to_string(word.level)+"   /   "+std::to_string(word.sockets.size())+
            " sockets   /   "+word.bases,TextStyle::Strong,{36,144,1208,50},Color::Gold);
        Order(*painter,word.order,word.sockets,stock,{36,194,1208,52});
        float at=250,step=std::min(48.f,560.f/std::max(1,int(word.stats.size()+word.bonuses.size())));
        auto section=[&](const char* title,const std::vector<std::string>& lines,Color color){
            painter->TextFit(title,TextStyle::Strong,{36,at,1208,48},Color::Gold);
            at+=48;
            for(const auto& line:lines){
                painter->TextFit(line,TextStyle::Value,{46,at,1188,step},color);
                at+=step;
            }
        };
        section("Runeword bonuses",word.stats,Color::Magic);
        section("Additional socket bonuses",word.bonuses,Color::Text);
        return;
    }
    if(rows.empty()&&painter)painter->TextFit(book.empty()?"Runeword catalog unavailable":
        stock.known?"No complete rune sets found":"Waiting for rune counts",
        TextStyle::Label,{32,410,1216,80},Color::Text,Align::Center);
    for(int j=0;j<PerPage&&state.page*PerPage+j<int(rows.size());++j){
        const int i=rows[state.page*PerPage+j];
        const auto& word=book[i];
        const float u=26+(j%2)*620,v=150+(j/2)*110;
        if(button(5+j,{u,v,608,102},"")){state.entry=i;return;}
        if(painter){
            painter->Fill({u+4,v+4,600,94},Color::StashNiche);
            painter->TextFit(word.name,TextStyle::Strong,{u+16,v+4,315,46},Color::Gold);
            painter->TextFit(word.bases,TextStyle::Small,{u+336,v+4,254,46},Color::Quiet,Align::Trailing);
            Order(*painter,word.order,word.sockets,stock,{u+16,v+50,580,46});
        }
    }
}

inline void Paint(settings::draw::Painter& p,const Recipes& words,const Snapshot& stock) {
    using namespace settings::draw;
    struct Row {const Recipe* word;bool ready;};
    std::vector<Row> rows;
    int complete=0;
    for(const auto& word:words) {
        if(stock.sockets){
            if(int(word.sockets.size())!=stock.sockets||
               !collection::RunewordFits(word.accepted,stock.types))continue;
        }else if(!word.need[stock.rune])continue;
        bool ready=stock.known;
        for(int i=1;i<=33;++i)if(stock.counts[i]<word.need[i])ready=false;
        rows.push_back({&word,ready});
        complete+=ready;
    }
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){
        return a.ready!=b.ready?a.ready:a.word->name<b.word->name;
    });
    const auto title=stock.sockets?
        std::to_string(stock.sockets)+" sockets   /   "+collection::TypeNames(stock.types.substr(0,stock.types.find(' '))):
        collection::RuneNames(std::string("r")+(stock.rune<10?"0":"")+std::to_string(stock.rune));
    p.Fill({0,0,1280,1024},Color::Gold);
    p.Stone({4,4,1272,1016},Color::StashStone,.28f);
    p.TextFit(title+"  /  Runewords",TextStyle::Title,{32,16,810,60},Color::Gold);
    const auto total=std::to_string(rows.size());
    p.TextFit(stock.known?std::to_string(complete)+" of "+total+" complete":total+" recipes",
              TextStyle::Strong,{840,16,406,60},Color::Text,Align::Trailing);
    p.TextFit(stock.known?"Inventory + stash   /   Runes in socket order":"Rune counts unavailable",
              TextStyle::Value,{32,77,1210,42},stock.known?Color::Text:Color::Warn);
    p.Line(24,128,1256,128,Color::Gold,2);
    if(rows.empty()) {
        p.TextFit(words.empty()?"Runeword catalog unavailable":stock.sockets?"No runewords fit this base and socket count":"No recipes use this rune",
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
        Order(p,word.order,word.sockets,stock,{x+18,y+top,width-36,top});
    }
    p.Line(24,954,1256,954,Color::Gold,2);
    if(stock.known) {
        p.TextFit("All runes owned",TextStyle::Strong,{32,960,590,54},Color::Ok,Align::Center);
        p.TextFit("Missing runes",TextStyle::Strong,{650,960,590,54},Color::Danger,Align::Center);
    }
}
}
