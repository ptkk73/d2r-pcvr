#pragma once
#include "rune_guide.h"
#include "rune_book.h"
#include "rune_guide_lang.h"
#include "collection_view.h"
#include "loot_beams.h"
#include "rune_guide_paint.h"
#include <algorithm>
#include <sstream>
#include <vector>

namespace framevr::runeguide {
// The collection catalog gives the word modifiers only. Each socket also
// contributes its own effect, including repeated copies of the same rune.
// A runeword's ladder terms as the catalog keeps them ("3-14", "16", then ",no-ladder"
// or ",no-nonladder": runes.txt's own columns) in words; empty when none.
inline std::string LadderText(std::string_view raw) {
    using lang::Tr;
    if(raw.empty())return {};
    const auto comma=raw.find(',');
    const auto seasons=raw.substr(0,comma);
    if(seasons.empty())return raw.find("no-nonladder")!=std::string_view::npos?Tr("Ladder only"):
        raw.find("no-ladder")!=std::string_view::npos?Tr("No longer made on ladder"):"";
    std::string out=Tr(seasons.find('-')==std::string_view::npos?"Ladder season {0}":"Ladder seasons {0}",{std::string(seasons)});
    if(raw.find("no-ladder")!=std::string_view::npos)out+=std::string(", ")+Tr("no longer made on ladder");
    if(raw.find("no-nonladder")!=std::string_view::npos)out+=std::string(", ")+Tr("ladder only");
    return out;
}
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
// The game's own words for that bonus (gems.txt: weaponMod, helmMod for helms and body armor,
// shieldMod), in the game's language; the English above without them.
inline std::string SocketBonusText(int n,const std::string& type) {
    const bool shield=type=="shld"||type=="pala"||type=="grim"||type=="head"||type=="ashd";
    const bool armor=type=="tors"||type=="helm"||type=="pelt"||type=="phlm"||type=="circ";
    const auto text=lang::Bonus(n,shield?'s':armor?'h':'w');
    return text.empty()?SocketBonus(n,type):text;
}

inline Book BuildBook(const collection::Library& library) {
    Book book;
    constexpr auto category=collection::Category::Runewords;
    for(uint32_t i=0;i<library.Size(category);++i){
        const auto* e=library.At(category,i);
        if(!e||e->extra.empty())continue;
        Page page{lang::Word(e->recordId,e->name),lang::Types(e->base),lang::Runes(e->extra),e->level,e->recordId,e->base,{},{},{}};
        page.ladder=LadderText(e->ladder);
        std::istringstream mods(e->stats),codes(e->extra);
        std::string line;
        // The game's own lines in its language (rune_guide_text.tsv) when Setup wrote them; else
        // the catalog's English ones, with the fixes older catalogs need.
        page.stats=lang::Stats(e->recordId);
        const bool localized=!page.stats.empty();
        while(!localized&&std::getline(mods,line,'|')){
            // Older catalogs flatten tri-element damage and round level scaling to zero.
            if((e->name=="Famine"||e->name=="Harmony")&&line.find("Minimum Fire Damage")!=std::string::npos)
                line=std::string("Adds ")+(e->name=="Famine"?"50-200":"55-160")+" each of Fire, Lightning and Cold Damage";
            if(line.find("(0 per Level)")!=std::string::npos){
                if(e->name=="Leaf")line="+2 Defense per character level";
                if(e->name=="Fortitude")line="+1-1.5 Life per character level";
            }
            // The catalog writes an unrolled pair as "Adds 120-120 fire damage" (Faith,
            // Steel, Venom); the game shows one number.
            if(line.rfind("Adds ",0)==0){
                const auto dash=line.find('-',5),end=line.find(' ',5);
                if(dash!=std::string::npos&&end!=std::string::npos&&dash<end&&
                   line.compare(5,dash-5,line,dash+1,end-dash-1)==0)line.erase(dash,end-dash);
            }
            if(!line.empty())page.stats.push_back(line);
        }
        if(!localized){
            if(e->name=="Famine"&&e->stats.find("Ethereal")==std::string::npos)page.stats.push_back("Ethereal");
            if(e->name=="Holy Thunder"&&e->stats.find("Maximum Damage")==std::string::npos)page.stats.push_back("+10 to Maximum Damage");
        }
        if(page.stats.empty())page.stats.push_back(lang::Tr("Word modifiers unavailable in this catalog"));
        while(codes>>line){
            const int n=lootbeams::RuneNumber(collection::Library::CodeOf(line));
            if(n)page.sockets.push_back(n);
            if(n)page.bonuses.push_back(lang::Rune(n)+"   /   "+SocketBonusText(n,e->type));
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
        Recipe word{lang::Word(entry->recordId,entry->name),lang::Runes(entry->extra),entry->base};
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
        word.bases=lang::Types(word.accepted);
    }
    return words;
}
inline int RuneCost(int output){return output>=22?2:3;}
struct CubePlan {
    unsigned mask=0; // socket positions supplied by upgrades
    int made=0;
    std::array<int,6> blockedGem{},blockedRune{};
    std::array<int64_t,6> shortfall{};
    std::array<int64_t,34> runes{};
    std::array<int64_t,35> gems{};
};
// Each output has just one recipe. Work backwards in batches rather than
// expanding a tree of individual transmutations. Reserve owned sockets first.
inline CubePlan Plan(const std::vector<int>& sockets,const Snapshot& stock){
    CubePlan result;
    if(!stock.known||sockets.size()>6)return result;
    auto runes=stock.counts;
    auto gems=stock.gems;
    unsigned missing=0;
    for(size_t i=0;i<sockets.size();++i){
        auto& count=runes[sockets[i]];
        if(count)--count;else missing|=1u<<i;
    }
    // Prefer the lowest missing tier when two targets compete for materials.
    // Failed attempts spend nothing, so later targets can still succeed.
    for(int target=2;missing&&target<=33;++target)for(size_t i=0;i<sockets.size();++i){
        if(!(missing&(1u<<i))||sockets[i]!=target)continue;
        auto left=runes;
        auto stones=gems;
        auto trial=result;
        int64_t needed=1;
        for(int n=target;n>=2&&needed;--n){
            if(n>=11){
                int64_t cost=needed;
                for(int g=n;g>=11&&cost;g-=6){
                    const auto used=std::min<int64_t>(cost,stones[g]);
                    stones[g]-=int(used);
                    cost-=used;
                    if(g>=17)trial.gems[g]+=cost;
                    cost*=3;
                }
                if(cost){
                    // Report the deficit at the requested grade, including
                    // anything that lower-grade gems could have provided.
                    result.blockedGem[i]=n;
                    for(int g=n;g>=11;g-=6)cost=(cost+2)/3;
                    result.shortfall[i]=cost;
                    break;
                }
            }
            trial.runes[n]+=needed;
            needed*=RuneCost(n);
            const auto used=std::min<int64_t>(needed,left[n-1]);
            left[n-1]-=int(used);
            needed-=used;
            if(needed&&std::none_of(left.begin()+1,left.begin()+n-1,[](int count){return count>0;})){
                result.blockedRune[i]=n-1;
                break;
            }
        }
        if(needed){
            if(!result.blockedGem[i])result.shortfall[i]=needed;
            continue;
        }
        trial.mask|=1u<<i;
        ++trial.made;
        result=trial;runes=left;gems=stones;
        missing&=~(1u<<i);
    }
    return result;
}

inline void Order(paint::Painter& p,std::string_view names,const std::vector<int>& sockets,
                  const Snapshot& stock,paint::RectF box){
    using namespace paint;
    (void)names;   // each socket's rune by its own name, which may hold a space in some languages
    const auto plan=Plan(sockets,stock);
    auto remaining=stock.counts;
    std::array<std::string,6> texts{};
    std::array<Span,6> spans{};
    int count=0;
    for(int n:sockets){
        if(count==6)break;
        texts[size_t(count)]=lang::Rune(n)+(count+1<int(sockets.size())?" ":"");
        // The game's own colour words: white what you hold, rune orange what the
        // Cube can make from what you hold, red (an unmet requirement) what is missing.
        const auto color=!stock.known?Color::Quiet:remaining[n]-- > 0?Color::Ok:
                         (plan.mask&(1u<<count))?Color::Changed:Color::Danger;
        spans[size_t(count)]={texts[size_t(count)],color};
        ++count;
    }
    p.Spans(spans.data(),count,TextStyle::Value,box,Align::Leading,false);
}

inline int Missing(const std::vector<int>& sockets,const Snapshot& stock){
    if(!stock.known)return -1;
    auto left=stock.counts;
    int missing=0;
    for(int n:sockets)if(--left[n]<0)++missing;
    return missing;
}
inline paint::Color Status(int missing,bool cube=false){
    using paint::Color;
    return missing<0?Color::Quiet:missing==0?Color::Ok:cube?Color::Changed:Color::Danger;
}
inline std::string RuneLabel(int n){
    return n?lang::Rune(n):lang::Tr("Any rune");
}

inline std::string GemLabel(int index){
    return lang::Gem((index-11)/6,(index-11)%6);
}
struct CubeLine {std::string text;paint::Color color;};
inline std::vector<CubeLine> Instructions(const Page& word,const Snapshot& stock){
    using paint::Color;
    std::vector<CubeLine> lines;
    using lang::Tr;
    if(!stock.known)return {{Tr("Inventory and stash counts unavailable"),Color::Quiet}};
    const auto plan=Plan(word.sockets,stock);
    const auto qty=[](int64_t count,const std::string& name){
        return std::to_string(count)+" x "+name;
    };
    // Aggregate identical recipes. Lower grades and tiers are always made first.
    for(int g=17;g<=33;++g)if(const auto times=plan.gems[g])
        lines.push_back({qty(3*times,GemLabel(g-6))+"  ->  "+qty(times,GemLabel(g)),Color::Magic});
    for(int n=2;n<=33;++n)if(const auto times=plan.runes[n]){
        auto input=qty(times*RuneCost(n),RuneLabel(n-1));
        if(n>=11)input+="  +  "+qty(times,GemLabel(n));
        lines.push_back({input+"  ->  "+qty(times,RuneLabel(n)),Color::Changed});
    }
    auto left=stock.counts;
    for(size_t i=0;i<word.sockets.size();++i){
        const int n=word.sockets[i];
        if(left[n]-- > 0||(plan.mask&(1u<<i)))continue;
        std::string recipe=n==1?std::string(Tr("No lower rune")):qty(RuneCost(n),RuneLabel(n-1));
        if(n>=11)recipe+="  +  "+GemLabel(n);
        lines.push_back({std::string(Tr("Blocked"))+"   /   "+RuneLabel(n)+"   /   "+recipe,Color::Danger});
        if(n>1){
            const auto ingredient=plan.blockedGem[i]?GemLabel(plan.blockedGem[i]):RuneLabel(plan.blockedRune[i]);
            lines.push_back({Tr("Upgrade chain needs {0} more",{qty(plan.shortfall[i],ingredient)}),Color::Quiet});
        }
    }
    if(lines.empty())lines.push_back({Tr("All runes owned. No upgrades needed."),Color::Ok});
    return lines;
}
inline std::string Progress(const Page& word,const Snapshot& stock,int missing){
    using lang::Tr;
    if(missing<0)return Tr("Unknown");
    if(!missing)return Tr("Ready");
    const auto made=Plan(word.sockets,stock).made;
    if(made==missing)return Tr("Cube ready");
    if(made)return Tr("{0} can cube",{std::to_string(made)});
    if(missing<=2){
        // Name what is short, the way a D2 recipe card would: Missing Ber + Jah.
        auto left=stock.counts;
        std::string names;
        for(int n:word.sockets)if(--left[n]<0)names+=(names.empty()?"":" + ")+RuneLabel(n);
        return Tr("Missing {0}",{names});
    }
    return Tr("{0} missing",{std::to_string(missing)});
}
// A catalog line whose value is rolled when the word is made: "+(25-35)%",
// "(-15 to -10)". Fixed lines and "(0 per Level)" never match.
inline bool Varies(std::string_view line){
    for(auto i=line.find('(');i!=line.npos;i=line.find('(',i+1)){
        auto j=i+1;
        if(j<line.size()&&(line[j]=='-'||line[j]=='+'))++j;
        if(j>=line.size()||line[j]<'0'||line[j]>'9')continue;
        const auto k=line.find_first_not_of("0123456789.",j);
        if(k!=line.npos&&(line[k]=='-'||line.substr(k,4)==" to "))return true;
    }
    return false;
}

// The guide's page, as a Horadric tome rather than an app window (owner 2026-12-14:
// "make it feel more diablo like"): the game's warm stone under a cast-bronze frame
// with a red gem in each corner, as the mod's own settings panel and the game's
// panels are dressed. Content keeps 12 px clear of the frame.
inline void Tome(paint::Painter& p){
    using namespace paint;
    p.Fill({0,0,1280,1024},Color::Ink);
    p.Stone({12,12,1256,1000},Color::Stone,.30f);
    p.Outline({1,1,1278,1022},Color::FrameA,2);
    p.Outline({4,4,1272,1016},Color::FrameB,5);
    p.Outline({8.5f,8.5f,1263,1007},Color::FrameC,3);
    p.Outline({11,11,1258,1002},Color::FrameHi,1);
    p.Outline({12.5f,12.5f,1255,999},Color::Ink,1.5f);
    for(float cx:{14.f,1266.f})for(float cy:{14.f,1010.f}){
        p.Fill({cx-12,cy-12,24,24},Color::Bronze);
        p.Outline({cx-12,cy-12,24,24},Color::FrameHi,1.5f);
        p.Fill({cx-6,cy-6,12,12},Color::Crimson1);
        p.Fill({cx-6,cy-6,12,5},Color::GemTop);
    }
}
// A bronze rule across the page, in place of a flat gold line.
inline void Rule(paint::Painter& p,float x0,float x1,float y){
    using namespace paint;
    p.Line(x0,y,x1,y,Color::FrameA,3);
    p.Line(x0,y-1.5f,x1,y-1.5f,Color::FrameHi,1);
}
// The legend under a list, in the same colour words as the runes.
inline void Legend(paint::Painter& p,float y,float h){
    using namespace paint;
    p.TextFit(lang::Tr("Green = held"),TextStyle::Strong,{24,y,410,h},Color::Ok,Align::Center);
    p.TextFit(lang::Tr("Orange = the Cube can make it"),TextStyle::Strong,{434,y,412,h},Color::Changed,Align::Center);
    p.TextFit(lang::Tr("Red = missing"),TextStyle::Strong,{846,y,410,h},Color::Danger,Align::Center);
}

// The same layout drives laser hit testing and the background painter.
inline void Browse(const Book& book,Browser& state,const Snapshot& stock,
                   paint::Painter* painter=nullptr,float x=-1,float y=-1,bool click=false){
    using namespace paint;
    std::vector<int> rows,missing(book.size());
    std::vector<bool> cube(book.size());
    for(int i=0;i<int(book.size());++i){
        const auto& word=book[i];
        if(stock.rune&&std::find(word.sockets.begin(),word.sockets.end(),stock.rune)==word.sockets.end())continue;
        if(!stock.types.empty()){
            const int n=int(word.sockets.size());
            if(!collection::RunewordFits(word.accepted,stock.types))continue;
            if(stock.sockets&&n!=stock.sockets)continue;
            if(stock.quality){
                const auto& caps=stock.limits;
                if(n>(stock.maximum?stock.maximum:std::max({caps[0],caps[2],caps[4]})))continue;
                if(stock.quality!=2&&(stock.maximum?n!=stock.maximum:n!=caps[0]&&n!=caps[2]&&n!=caps[4]))continue;
            }
        }
        if(state.pinned&&!stock.pinned.ids.count(word.id))continue;
        if(state.levelOnly&&word.level>state.level)continue;
        if(state.sockets&&int(word.sockets.size())!=state.sockets)continue;
        if(state.kind&&!collection::RunewordFits(collection::RunewordKinds[state.kind-1].accepts,word.accepted))continue;
        if(state.rune&&std::find(word.sockets.begin(),word.sockets.end(),state.rune)==word.sockets.end())continue;
        missing[i]=Missing(word.sockets,stock);
        if((state.only&&missing[i]!=0)||(state.almost&&missing[i]!=1))continue;
        if(missing[i]>0&&(state.cubeOnly||painter))
            cube[i]=Plan(word.sockets,stock).made==missing[i];
        if(state.cubeOnly&&!cube[i])continue;
        rows.push_back(i);
    }
    // Book order is alphabetical. Preserve it for equal deficits.
    std::stable_sort(rows.begin(),rows.end(),[&](int a,int b){return missing[a]<missing[b];});
    const int pages=std::max(1,(int(rows.size())+PerPage-1)/PerPage);
    state.page=std::clamp(state.page,0,pages-1);
    auto selected=std::find(rows.begin(),rows.end(),state.entry);
    if(selected==rows.end())state.entry=-1;
    const int pos=int(selected-rows.begin());
    const bool detail=state.entry>=0;
    if(detail)state.page=pos/PerPage;
    else state.cubePage=-1;
    if(!painter)state.hover=0;
    using lang::Tr;
    // Controls are the game's chamfered sockets (crimson when chosen, as a picked tab);
    // a runeword card is a recess like a stash cell, its rim lit under the laser.
    auto button=[&](int id,RectF r,const std::string& label,bool enabled=true,bool chosen=false){
        if(!painter&&enabled&&x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h)state.hover=id;
        if(painter){
            ControlState s;
            s.pointed=state.hover==id;s.chosen=chosen;s.disabled=!enabled;
            if(label.empty()){
                painter->Fill(r,s.pointed?Color::Slab:Color::StashNiche,.9f);
                painter->Outline(r,s.pointed?Color::RingHi:Color::Bronze,s.pointed?2.f:1.f);
            }else painter->Socket(r,label,s);
        }
        return !painter&&click&&state.hover==id;
    };
    if(painter){
        Tome(*painter);
        painter->TextFit(detail?book[state.entry].name:state.picker?Tr("Choose a rune"):Tr("Runewords"),
            TextStyle::Title,{32,16,545,76},Color::Gold);
        painter->TextFit(stock.pinned.saveFailed?Tr("Could not save pins"):!stock.known?Tr("Inventory and stash counts unavailable"):
            detail&&state.cubePage>=0?Tr("Use one recipe per transmutation. Quantities below are totals."):
            std::string(Tr("Inventory, Cube and stash"))+"   /   "+Tr("White = held")+"    "+Tr("Orange = the Cube can make it")+
            "    "+Tr("Red = missing"),
            TextStyle::Value,{32,94,1216,46},stock.known&&!stock.pinned.saveFailed?Color::Text:Color::Warn);
    }
    if(button(1,{1010,18,240,74},detail||state.picker?Tr("Back to list"):Tr("Close"))){
        if(state.picker)state.picker=false;
        else if(detail)state.entry=-1;
        else state.open=false;
        return;
    }
    if(state.picker){
        for(int n=0;n<=33;++n){
            if(button(50+n,{30.f+204*(n%6),162.f+122*(n/6),194,108},RuneLabel(n),true,state.rune==n)){
                state.rune=n;state.picker=false;state.page=0;return;
            }
        }
        return;
    }
    if(detail){
        const auto id=book[state.entry].id;
        if(button(2,{590,18,400,74},!stock.pinned.profile?Tr("Waiting for character"):
            stock.pinned.ids.count(id)?Tr("Unpin runeword"):Tr("Pin runeword"),stock.pinned.profile!=0)){
            Toggle(stock.pinned.profile,id);return;
        }
    }else{
        auto check=[&](int id,RectF box,const std::string& label,bool value,bool available=true){
            return button(id,box,label,available||value,value);
        };
        if(button(2,{590,18,400,74},Tr("Reset filters"))){
            const auto level=state.level;state={};state.open=true;state.level=level;return;
        }
        if(check(20,{26,150,300,72},Tr("Craftable"),state.only,stock.known)){
            state.only=!state.only;state.almost=false;state.cubeOnly=false;state.page=0;return;
        }
        if(check(21,{336,150,300,72},Tr("Missing one"),state.almost,stock.known)){
            state.almost=!state.almost;state.only=false;state.page=0;return;
        }
        if(check(22,{646,150,300,72},Tr("Pinned"),state.pinned)){
            state.pinned=!state.pinned;state.page=0;return;
        }
        if(check(23,{956,150,298,72},state.level?Tr("Level <= {0}",{std::to_string(state.level)}):std::string(Tr("My level")),state.levelOnly,state.level>0)){
            state.levelOnly=!state.levelOnly;state.page=0;return;
        }
        if(button(24,{26,232,300,72},Tr(state.kind?collection::RunewordKinds[state.kind-1].name:"All bases"))){
            state.kind=(state.kind+1)%(collection::panel::KindCount+1);state.page=0;return;
        }
        if(button(25,{336,232,300,72},state.sockets?Tr("{0} sockets",{std::to_string(state.sockets)}):std::string(Tr("Any sockets")))){
            state.sockets=state.sockets==6?0:state.sockets?state.sockets+1:2;state.page=0;return;
        }
        if(button(26,{646,232,300,72},RuneLabel(state.rune))){state.picker=true;return;}
        if(check(27,{956,232,298,72},Tr("Cube ready"),state.cubeOnly,stock.known)){
            state.cubeOnly=!state.cubeOnly;state.only=false;state.page=0;return;
        }
    }
    if(detail&&button(28,{400,924,480,76},state.cubePage>=0?Tr("Runeword bonuses"):Tr("Cube plan"))){
        state.cubePage=state.cubePage>=0?-1:0;return;
    }
    if(detail&&state.cubePage>=0){
        const auto& word=book[state.entry];
        const auto lines=Instructions(word,stock);
        constexpr int per=9;
        const int last=(int(lines.size())-1)/per;
        state.cubePage=std::min(state.cubePage,last);
        if(button(3,{30,924,350,76},Tr("Previous steps"),state.cubePage>0)){--state.cubePage;return;}
        if(button(4,{900,924,350,76},Tr("Next steps"),state.cubePage<last)){++state.cubePage;return;}
        if(!painter)return;
        Order(*painter,word.order,word.sockets,stock,{36,148,1208,56});
        painter->TextFit(std::string(Tr("Cube plan"))+"   /   "+Tr("{0} of {1}",{std::to_string(state.cubePage+1),std::to_string(last+1)}),
            TextStyle::Strong,{36,212,700,54},Color::Gold);
        painter->TextFit(Progress(word,stock,missing[state.entry]),TextStyle::Strong,{746,212,498,54},
            Status(missing[state.entry],cube[state.entry]),Align::Trailing);
        for(int j=0;j<per;++j){
            const int i=state.cubePage*per+j;
            if(i>=int(lines.size()))break;
            const float top=280.f+65*j;
            painter->Fill({30,top,1220,60},Color::StashNiche,.9f);
            painter->TextFit(lines[i].text,TextStyle::Value,{50,top,1180,60},lines[i].color);
        }
        painter->TextFit(Tr("Runes already needed for this word are reserved."),TextStyle::Small,
            {32,865,1216,48},Color::Quiet,Align::Center);
        return;
    }
    const int current=detail?pos:state.page,total=detail?int(rows.size()):pages;
    const int direction=button(3,{30,924,350,76},Tr("Previous"),current>0)?-1:
                        button(4,{900,924,350,76},Tr("Next"),current+1<total)?1:0;
    if(direction){
        if(detail){state.entry=rows[pos+direction];state.page=(pos+direction)/PerPage;}
        else state.page+=direction;
        return;
    }
    if(painter&&!detail)painter->TextFit(std::to_string(current+1)+" / "+std::to_string(total)+"   ("+std::to_string(rows.size())+")",
        TextStyle::Strong,{390,924,500,76},Color::Text,Align::Center);
    if(detail){
        if(!painter)return;
        const auto& word=book[state.entry];
        painter->TextFit(Tr("Level {0}",{std::to_string(word.level)})+"   /   "+
            Tr("{0} sockets",{std::to_string(word.sockets.size())})+"   /   "+word.bases+(word.ladder.empty()?"":"   /   "+word.ladder),TextStyle::Strong,{36,144,1208,50},Color::Text);
        Order(*painter,word.order,word.sockets,stock,{36,194,888,52});
        painter->TextFit(Progress(word,stock,missing[state.entry]),TextStyle::Strong,
            {930,194,314,52},Status(missing[state.entry],cube[state.entry]),Align::Trailing);
        float at=250,step=std::min(48.f,560.f/std::max(1,int(word.stats.size()+word.bonuses.size())));
        // As the game's own tooltip: every bonus in magic blue, a rolled one with its
        // range in brackets, as Ctrl shows it; headings between bronze rules.
        auto section=[&](const char* title,const std::vector<std::string>& lines){
            painter->SectionHeading({36,at,1208,48},title);
            at+=48;
            for(const auto& line:lines){
                painter->TextFit(line,TextStyle::Value,{46,at,1188,step},Color::Magic,Align::Center);
                at+=step;
            }
        };
        section(Tr("Runeword bonuses"),word.stats);
        section(Tr("Socketed runes"),word.bonuses);
        return;
    }
    if(rows.empty()&&painter)painter->TextFit(book.empty()?Tr("Runeword catalog unavailable"):
        stock.known?Tr("No matches. Try resetting filters."):Tr("Waiting for rune counts"),
        TextStyle::Label,{32,410,1216,80},Color::Text,Align::Center);
    for(int j=0;j<PerPage&&state.page*PerPage+j<int(rows.size());++j){
        const int i=rows[state.page*PerPage+j];
        const auto& word=book[i];
        const float u=26+(j%2)*620,v=318+(j/2)*120;
        if(button(5+j,{u,v,608,112},"")){state.entry=i;return;}
        if(painter){
            const auto color=Status(missing[i],cube[i]);
            const auto name=(stock.pinned.ids.count(word.id)?"* ":"")+word.name;
            painter->TextFit(name,TextStyle::Strong,{u+16,v+2,375,38},Color::Gold);
            painter->TextFit(Progress(word,stock,missing[i]),
                TextStyle::Small,{u+392,v+2,198,38},color,Align::Trailing);
            painter->TextFit(Tr("Level {0}",{std::to_string(word.level)})+"   /   "+word.bases+
                (word.ladder.empty()?"":"   /   "+word.ladder),TextStyle::Small,{u+16,v+39,574,32},Color::Quiet);
            Order(*painter,word.order,word.sockets,stock,{u+16,v+70,580,38});
        }
    }
}

// A runeword named on a guide page, where the trigger opens its page in the
// browser. Painting and the laser's hit test run the same layout code: with no
// painter it only measures.
struct Link {paint::RectF box;std::string name,accepted;};
struct MaybePaint {
    paint::Painter* p=nullptr;
    using RectF=paint::RectF;using Color=paint::Color;
    using TextStyle=paint::TextStyle;using Align=paint::Align;
    void Fill(RectF r,Color c,float alpha=1.f){if(p)p->Fill(r,c,alpha);}
    void Stone(RectF r,Color c,float texture){if(p)p->Stone(r,c,texture);}
    void TextFit(std::string_view s,TextStyle style,RectF box,Color c,Align align=Align::Leading){if(p)p->TextFit(s,style,box,c,align);}
    void Line(float x0,float y0,float x1,float y1,Color c,float width=1.f){if(p)p->Line(x0,y0,x1,y1,c,width);}
};
// The open guide's own Close, top right of every page: a trigger pull on it puts
// the guide away (owner 2026-12-14: the left stick click that used to do this
// opens the game's Horadric Cube in the inventory as well).
inline constexpr paint::RectF CloseBox{1140,16,112,60};
inline bool OnClose(float x,float y){return x>=CloseBox.x&&x<CloseBox.Right()&&y>=CloseBox.y&&y<CloseBox.Bottom();}
inline void PaintClose(paint::Painter& p){
    using namespace paint;
    p.Fill(CloseBox,Color::Slab,.95f);
    p.Outline(CloseBox,Color::Bronze,1.5f);
    p.TextFit(lang::Tr("Close"),TextStyle::Strong,{CloseBox.x+6,CloseBox.y,CloseBox.w-12,CloseBox.h},Color::Text,Align::Center);
}
inline void PaintPotential(MaybePaint p,const Recipes& words,const Snapshot& stock,std::vector<Link>* links=nullptr){
    using namespace paint;
    using lang::Tr;
    const auto& limits=stock.limits;
    const int maximum=stock.maximum?stock.maximum:std::max({limits[0],limits[2],limits[4]});
    const bool cube=stock.quality==2;
    const auto category=lang::Types(stock.types.substr(0,stock.types.find(' ')));
    const std::string quality=Tr(stock.quality==3?"Superior":cube?"Normal":"Low quality");
    if(p.p)Tome(*p.p);
    p.TextFit(category+"  /  "+Tr("Socket potential"),TextStyle::Title,{32,12,840,58},Color::Gold);
    p.TextFit(quality+(stock.itemLevel?std::string("   /   ")+Tr("ilvl")+" "+std::to_string(stock.itemLevel):""),
              TextStyle::Value,{876,12,stock.interactive?256.f:370.f,58},Color::Text,Align::Trailing);
    if(p.p&&stock.interactive)PaintClose(*p.p);
    const std::string ilvl=Tr("ilvl");
    const auto larzuk=stock.maximum?(maximum==1?std::string(Tr("1 socket")):Tr("{0} sockets",{std::to_string(maximum)})):
        ilvl+" 1-"+std::to_string(limits[1])+" = "+std::to_string(limits[0])+
        "     /     "+std::to_string(limits[1]+1)+"-"+std::to_string(limits[3])+" = "+
        std::to_string(limits[2])+"     /     "+std::to_string(limits[3]+1)+"+ = "+std::to_string(limits[4]);
    p.TextFit(lang::Larzuk(),TextStyle::Strong,{32,76,178,50},Color::Gold);
    p.TextFit(larzuk,TextStyle::Strong,{218,76,1028,50},Color::Text);
    const auto fits=[&](const char* type){return collection::RunewordFits(stock.types,type);};
    // The game's socketing recipes: Tal/Ral + Thul/Amn + a perfect topaz, sapphire, ruby or amethyst.
    const bool tors=fits("tors"),helm=!tors&&fits("helm"),shield=!tors&&!helm&&fits("shld");
    const auto ingredients=lang::Rune(tors||shield?7:8)+" + "+lang::Rune(tors||helm?10:11)+" + "+
                           lang::Gem(4,tors?0:helm?2:shield?3:1);
    p.TextFit(Tr("Cube"),TextStyle::Strong,{32,130,178,48},Color::Gold);
    p.TextFit(cube?ingredients:Tr("Unavailable for this quality. Only {0} can add sockets directly.",{lang::Larzuk()}),
              TextStyle::Value,{218,130,1028,48},cube?Color::Text:Color::Quiet);
    // Rolls above the cap give the cap. A level-dependent drop gets a
    // separate odds column for each distinct possible cap.
    constexpr const char* odds[]={"-","16.7%","33.3%","50%","66.7%","83.3%","100%"};
    int caps[3]{},columns=0;
    for(int cap:{limits[0],limits[2],limits[4]}){
        if(stock.maximum){caps[0]=maximum;columns=1;break;}
        if(cap>0&&(!columns||caps[columns-1]!=cap))caps[columns++]=cap;
    }
    const float left=cube?146.f+columns*118.f:222.f;
    p.TextFit(Tr("Sockets"),TextStyle::Small,{30,190,115,48},Color::Gold);
    if(cube)for(int j=0;j<columns;++j)
        p.TextFit(columns==1?std::string(Tr("Cube")):Tr("Cap {0}",{std::to_string(caps[j])}),TextStyle::Small,
                  {142.f+j*118,190,118,48},Color::Gold,Align::Center);
    p.TextFit(words.empty()?std::string(Tr("Catalog unavailable")):cube?std::string(Tr("Runewords by socket count")):
              Tr("Runewords at {0} outcomes",{lang::Larzuk()}),
              TextStyle::Value,{left+18,190,1220-left,48},Color::Gold);
    struct Match {const Recipe* word;int missing;};
    std::array<std::vector<Match>,7> groups;
    for(const auto& word:words){
        const auto n=word.sockets.size();
        if(n&&n<=size_t(maximum)&&collection::RunewordFits(word.accepted,stock.types))
            groups[n].push_back({&word,Missing(word.sockets,stock)});
    }
    const int across=columns==3&&cube?3:4;
    const float width=(1250-left)/across;
    int lines=0;
    for(int n=1;n<=maximum;++n){
        auto& group=groups[n];
        if(!cube&&std::find(caps,caps+columns,n)==caps+columns)continue;
        std::sort(group.begin(),group.end(),[](const Match& a,const Match& b){
            return a.missing==b.missing?a.word->name<b.word->name:a.missing<b.missing;
        });
        lines+=std::max(1,(int(group.size())+across-1)/across);
    }
    const float step=std::min(86.f,660.f/std::max(1,lines));
    float y=242;
    for(int n=1;n<=maximum;++n){
        if(!cube&&std::find(caps,caps+columns,n)==caps+columns)continue;
        const auto& group=groups[n];
        const float h=step*std::max(1,(int(group.size())+across-1)/across);
        p.Fill({24,y,1232,h},Color::StashNiche,.84f);
        p.TextFit(std::to_string(n),TextStyle::Strong,{30,y,112,h},n==stock.maximum?Color::Gold:Color::Text,Align::Center);
        if(cube)for(int j=0;j<columns;++j){
            const int rolls=n>caps[j]?0:n==caps[j]?7-n:1;
            p.TextFit(odds[rolls],TextStyle::Small,{142.f+j*118,y,118,h},n==caps[j]?Color::Gold:Color::Text,Align::Center);
        }
        if(group.empty())p.TextFit(Tr("No matching runewords"),TextStyle::Small,{left+18,y,700,h},Color::Quiet);
        for(int i=0;i<int(group.size());++i){
            const RectF box{left+10+(i%across)*width,y+(i/across)*step,width-14,step};
            if(links)links->push_back({box,group[i].word->name,group[i].word->accepted});
            p.TextFit(group[i].word->name,TextStyle::Value,box,
                      Status(group[i].missing,group[i].missing>0&&Plan(group[i].word->sockets,stock).made==group[i].missing));
        }
        y+=h+7;
    }
    if(p.p)Rule(*p.p,24,1256,944);
    if(stock.known){if(p.p)Legend(*p.p,954,58);}
    else p.TextFit(Tr("Rune counts unavailable"),TextStyle::Value,{32,954,1216,58},Color::Quiet,Align::Center);
}

inline std::string RollValue(const Roll& r,int value){
    constexpr const char* fractions[]={"",".125",".25",".375",".5",".625",".75",".875"};
    return (r.negative?"-":"")+std::to_string(value/r.scale)+fractions[value%r.scale]+r.suffix;
}
inline void PaintRolls(paint::Painter& p,const Evaluation& result,bool interactive=false){
    using namespace paint;
    using lang::Tr;
    Tome(p);
    p.TextFit(lang::Word(result.record,result.name),TextStyle::Title,{34,20,840,72},Color::Gold);
    p.TextFit(Tr("Runeword rolls"),TextStyle::Strong,{874,20,interactive?256.f:370.f,72},Color::Quiet,Align::Trailing);
    if(interactive)PaintClose(p);
    Rule(p,32,1248,106);
    if(result.rolls.empty()){
        p.TextFit(Tr(result.message),TextStyle::Label,{40,410,1200,100},Color::Text,Align::Center);
        return;
    }
    p.TextFit(Tr("Variable bonus"),TextStyle::Value,{50,116,526,58},Color::Quiet);
    p.TextFit(Tr("Rolled"),TextStyle::Value,{588,116,162,58},Color::Quiet,Align::Center);
    p.TextFit(Tr("Possible range"),TextStyle::Value,{756,116,310,58},Color::Quiet,Align::Center);
    p.TextFit(Tr("Score"),TextStyle::Value,{1072,116,162,58},Color::Quiet,Align::Center);
    const float step=std::min(159.f,728.f/result.rolls.size());
    float y=182;
    for(const auto& r:result.rolls){
        // A larger resistance reduction is a better roll, even though its
        // displayed value is negative. Score the underlying magnitude.
        const float fraction=r.known?float(r.value-r.low)/(r.high-r.low):0.f;
        const bool perfect=r.known&&r.value==r.high;
        const auto color=!r.known?Color::Quiet:perfect?Color::GoldHi:
                         fraction>=.75f?Color::Gold:fraction>=.4f?Color::Text:Color::Danger;
        p.Fill({32,y,1216,step-10},Color::StashNiche,.9f);
        const float h=step-34;
        // The bonus in the game's own words, '#' where the roll goes ("+#% Enhanced Damage").
        p.TextFit(r.code.empty()?r.label:lang::RollLabel(r.code,r.param,r.label),TextStyle::Strong,{54,y,520,h},Color::Magic);
        p.TextFit(r.known?RollValue(r,r.value):std::string(Tr("N/A")),TextStyle::Strong,{588,y,162,h},color,Align::Center);
        p.TextFit(Tr("{0} to {1}",{RollValue(r,r.low),RollValue(r,r.high)}),TextStyle::Value,
                  {756,y,310,h},Color::Quiet,Align::Center);
        p.TextFit(!r.known?std::string("-"):perfect?std::string(Tr("Perfect")):std::to_string(int(fraction*100+.5f))+"%",
                  TextStyle::Strong,{1072,y,162,h},color,Align::Center);
        p.Fill({56,y+h,1168,9},Color::Stone);
        if(r.known)p.Fill({56,y+h,std::max(5.f,1168*fraction),9},color);
        y+=step;
    }
    Rule(p,32,1248,922);
    p.TextFit(std::string(Tr("Score within range"))+"    /    "+Tr("0% minimum")+"    /    "+Tr("100% perfect"),TextStyle::Value,
              {32,934,1216,70},Color::Quiet,Align::Center);
}

// The tag a hovered rune, base or runeword shows before anything opens: a
// small stone plate in the stash's own gold, read at a glance from the item.
inline void PaintHint(paint::Painter& p,const Snapshot& stock){
    using namespace paint;
    using lang::Tr;
    const auto type=lang::Types(stock.types.substr(0,stock.types.find(' ')));
    const std::string name=!stock.evaluation.name.empty()?lang::Word(stock.evaluation.record,stock.evaluation.name):
        stock.rune?RuneLabel(stock.rune):stock.sockets?Tr("{0} sockets",{std::to_string(stock.sockets)}):type;
    const char* what=Tr(!stock.evaluation.name.empty()?"Runeword rolls":stock.rune?"Runewords with this rune":
        stock.quality?"Socket potential":"Runewords for this base");
    Tome(p);
    p.Fill({40,40,1200,944},Color::StashNiche,.55f);
    p.TextRgb(name,TextStyle::Title,170,{60,90,1160,260},Rgb(Color::Gold),Align::Center);
    Rule(p,140,1140,380);
    p.TextRgb(what,TextStyle::Label,96,{60,420,1160,200},Rgb(Color::Text),Align::Center);
    p.TextRgb(Tr(stock.ground?"Pick it up to open the guide":"Pull the trigger here to open"),
              TextStyle::Strong,104,{60,690,1160,220},Rgb(stock.ground?Color::Quiet:Color::Text),Align::Center);
}

inline void PaintList(MaybePaint p,const Recipes& words,const Snapshot& stock,std::vector<Link>* links=nullptr) {
    using namespace paint;
    struct Row {const Recipe* word;int missing;};
    std::vector<Row> rows;
    int complete=0;
    for(const auto& word:words) {
        if(stock.sockets){
            if(int(word.sockets.size())!=stock.sockets||
               !collection::RunewordFits(word.accepted,stock.types))continue;
        }else if(!word.need[stock.rune])continue;
        const int missing=Missing(word.sockets,stock);
        rows.push_back({&word,missing});
        complete+=missing==0;
    }
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){
        return a.missing!=b.missing?a.missing<b.missing:a.word->name<b.word->name;
    });
    using lang::Tr;
    const auto title=stock.sockets?
        Tr("{0} sockets",{std::to_string(stock.sockets)})+"   /   "+lang::Types(stock.types.substr(0,stock.types.find(' '))):
        lang::Rune(stock.rune);
    if(p.p)Tome(*p.p);
    p.TextFit(title+"  /  "+Tr("Runewords"),TextStyle::Title,{32,16,810,60},Color::Gold);
    const auto total=std::to_string(rows.size());
    p.TextFit(stock.known?Tr("{0} of {1} complete",{std::to_string(complete),total}):Tr("{0} recipes",{total}),
              TextStyle::Strong,{840,16,stock.interactive?292.f:406.f,60},Color::Text,Align::Trailing);
    if(p.p&&stock.interactive)PaintClose(*p.p);
    const std::string colours=std::string(Tr("Green = held"))+"    "+Tr("Orange = the Cube can make it")+"    "+Tr("Red = missing");
    p.TextFit(stock.known?std::string(Tr(stock.interactive?"Trigger on a runeword: its bonuses":"Socket order"))+"   /   "+colours:
              std::string(Tr("Rune counts unavailable")),
              TextStyle::Value,{32,77,1210,42},stock.known?Color::Text:Color::Quiet);
    if(p.p)Rule(*p.p,24,1256,128);
    if(rows.empty()) {
        p.TextFit(Tr(words.empty()?"Runeword catalog unavailable":stock.sockets?"No runewords fit this base and socket count":"No recipes use this rune"),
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
        const auto color=Status(row.missing,row.missing>0&&Plan(word.sockets,stock).made==row.missing);
        if(links)links->push_back({{x+3,y,width-6,step-4},word.name,word.accepted});
        p.Fill({x+3,y,width-6,step-4},Color::StashNiche,.88f);
        const float top=(step-4)*.5f;
        // The name in unique gold, as the game writes a runeword's; its state in the colour words.
        p.TextFit(word.name,TextStyle::Strong,{x+18,y,width*.54f,top},row.missing==0?Color::Gold:color);
        p.TextFit(word.bases,TextStyle::Small,{x+width*.57f,y,width*.40f,top},Color::Quiet,Align::Trailing);
        if(p.p)Order(*p.p,word.order,word.sockets,stock,{x+18,y+top,width-36,top});
    }
    if(p.p)Rule(*p.p,24,1256,954);
    if(stock.known&&p.p)Legend(*p.p,960,54);
}
inline void Paint(paint::Painter& p,const Recipes& words,const Snapshot& stock) {
    if(stock.hint){PaintHint(p,stock);return;}
    if(!stock.evaluation.name.empty()){PaintRolls(p,stock.evaluation,stock.interactive);return;}
    if(stock.quality){PaintPotential({&p},words,stock);return;}
    PaintList({&p},words,stock);
}
// The runewords the laser can open on an open guide page, in canvas pixels.
inline std::vector<Link> Links(const Recipes& words,const Snapshot& stock){
    std::vector<Link> links;
    if(stock.hint||!stock.evaluation.name.empty())return links;
    if(stock.quality)PaintPotential({},words,stock,&links);
    else PaintList({},words,stock,&links);
    return links;
}
// The browser's page for a runeword, preferring the card whose bases the item fits.
inline int PageOf(const Book& book,const std::string& name,const std::string& types){
    int any=-1;
    for(int i=0;i<int(book.size());++i){
        if(book[i].name!=name)continue;
        if(types.empty()||collection::RunewordFits(types,book[i].accepted))return i;
        if(any<0)any=i;
    }
    return any;
}
}
