#pragma once
#include "collection_store.h"
#include "collection_tab.h"
#include "../steamvr/collection_view.h"
#include "../steamvr/rune_guide.h"
#include <D2RLPlugin/item.h>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace framevr::runeguide::rolls {
// Only properties with a single rolled magnitude. Elemental damage endpoints,
// proc chance/level and charge count/level are pairs, not random ranges.
struct Property {
    uint32_t stat;
    const char* label;
    const char* suffix="";
};
inline const std::map<std::string,Property>& Properties(){
    static const std::map<std::string,Property> props={
        {"str",{0,"Strength"}},{"enr",{1,"Energy"}},{"dex",{2,"Dexterity"}},
        {"vit",{3,"Vitality"}},{"all-stats",{0,"All attributes"}},{"att",{19,"Attack rating"}},
        {"red-dmg",{34,"Physical damage reduced"}},{"red-mag",{35,"Magic damage reduced"}},
        {"regen",{74,"Replenish life"}},{"mana%",{77,"Maximum mana","%"}},
        {"move2",{96,"Faster run/walk","%"}},{"move3",{96,"Faster run/walk","%"}},
        {"block2",{102,"Faster block rate","%"}},{"block3",{102,"Faster block rate","%"}},
        {"openwounds",{135,"Open wounds","%"}},{"deadly",{141,"Deadly strike","%"}},
        {"hp",{7,"Life"}},{"mana",{9,"Mana"}},{"hp/lvl",{216,"Life per level"}},
        {"ac%",{16,"Enhanced defense","%"}},{"dmg%",{17,"Enhanced damage","%"}},
        {"regen-mana",{27,"Mana regeneration","%"}},{"ac",{31,"Defense"}},
        {"ac-miss",{32,"Defense vs missiles"}},{"red-dmg%",{36,"Physical damage reduction","%"}},
        {"res-all",{39,"All resistances","%"}},{"res-fire",{39,"Fire resistance","%"}},
        {"res-ltng",{41,"Lightning resistance","%"}},{"res-cold",{43,"Cold resistance","%"}},
        {"res-pois",{45,"Poison resistance","%"}},{"lifesteal",{60,"Life stolen per hit","%"}},
        {"manasteal",{62,"Mana stolen per hit","%"}},{"hp%",{76,"Maximum life","%"}},
        {"mag%",{80,"Magic find","%"}},{"heal-kill",{86,"Life after each kill"}},
        {"swing2",{93,"Increased attack speed","%"}},{"swing3",{93,"Increased attack speed","%"}},
        {"oskill",{97,"Skill"}},{"balance3",{99,"Faster hit recovery","%"}},
        {"cast3",{105,"Faster cast rate","%"}},{"dmg",{111,"Damage"}},
        {"att%",{119,"Attack rating bonus","%"}},{"dmg-demon",{121,"Damage to demons","%"}},
        {"dmg-undead",{122,"Damage to undead","%"}},{"allskills",{127,"All skills"}},
        {"crush",{136,"Crushing blow","%"}},{"abs-fire%",{142,"Fire absorb","%"}},
        {"abs-fire",{143,"Fire absorb"}},{"abs-ltng%",{144,"Lightning absorb","%"}},
        {"abs-mag",{147,"Magic absorb"}},{"abs-cold%",{148,"Cold absorb","%"}},
        {"aura",{151,"Aura"}},{"extra-fire",{329,"Fire skill damage","%"}},
        {"extra-ltng",{330,"Lightning skill damage","%"}},{"extra-cold",{331,"Cold skill damage","%"}},
        {"extra-pois",{332,"Poison skill damage","%"}},{"extra-mag",{357,"Magic skill damage","%"}},
        {"pierce-fire",{333,"Enemy fire resistance","%"}},{"pierce-ltng",{334,"Enemy lightning resistance","%"}},
        {"pierce-cold",{335,"Enemy cold resistance","%"}},{"pierce-pois",{336,"Enemy poison resistance","%"}}
    };
    return props;
}
struct Range {Roll roll;uint32_t stat,layer;};
using Table=std::map<std::string,std::vector<Range>>;
inline int Number(const std::string& s){
    int n=0;
    auto parsed=std::from_chars(s.data(),s.data()+s.size(),n);
    return parsed.ec==std::errc{}&&parsed.ptr==s.data()+s.size()?n:-1;
}
inline Table Load(){
    const std::filesystem::path root=collection::ItemTablesPath();
    if(root.empty())return {};
    std::map<std::string,int> skills;
    std::ifstream skillFile(root/L"skills.txt");
    std::string line;
    while(std::getline(skillFile,line)){
        std::istringstream cells(line);
        std::string name,id;
        if(std::getline(cells,name,'\t')&&std::getline(cells,id,'\t'))skills[name]=Number(id);
    }
    std::ifstream file(root/L"runes.txt");
    if(!std::getline(file,line))return {};
    std::map<std::string,size_t> columns;
    std::istringstream header(line);
    std::string field;
    size_t index=0;
    while(std::getline(header,field,'\t'))columns[field]=index++;
    if(!columns.count("T1Max7"))return {};
    Table table;
    uint32_t rowId=0;
    while(std::getline(file,line)){
        if(line.empty()||line=="\r")continue;
        const auto record=rowId++;
        std::vector<std::string> row;
        std::istringstream cells(line);
        while(std::getline(cells,field,'\t'))row.push_back(field);
        auto at=[&](const std::string& key){
            auto it=columns.find(key);
            return it!=columns.end()&&it->second<row.size()?row[it->second]:std::string{};
        };
        if(at("complete")!="1")continue;
        // Hustle has two different rows with identical runes.
        std::string key=std::to_string(record)+"/";
        for(int i=1;i<=6;++i)key+=at("Rune"+std::to_string(i));
        auto& ranges=table[key];
        for(int i=1;i<=7;++i){
            const auto num=std::to_string(i),code=at("T1Code"+num);
            const int lo=Number(at("T1Min"+num)),hi=Number(at("T1Max"+num));
            auto prop=Properties().find(code);
            if(lo<0||hi<=lo||prop==Properties().end())continue;
            const auto& p=prop->second;
            Roll r{p.label,p.suffix,lo,hi};
            r.code=code;r.param=at("T1Param"+num);
            r.scale=code=="hp/lvl"?8:1;
            r.negative=code.starts_with("pierce-");
            uint32_t layer=0;
            if(code=="oskill"||code=="aura"){
                const auto skill=at("T1Param"+num);
                r.label=skill+(code=="aura"?" aura":"");
                auto found=skills.find(skill);
                layer=found==skills.end()?UINT32_MAX:uint32_t(found->second);
            }
            ranges.push_back({r,p.stat,layer});
        }
    }
    return table;
}
inline Evaluation Evaluate(const D2RL::PluginContext* ctx,const D2RL::ItemService* items,const D2RL::Items::ItemInfo& item){
    using namespace D2RL;
    const auto record=collection::RunewordRecordOf(item);
    const auto& library=collection::TabLibrary();
    constexpr auto category=collection::Category::Runewords;
    const auto slot=library.SlotOf(category,record);
    if(slot>=library.Size(category))return {};
    const auto* entry=library.At(category,slot);
    if(!entry)return {};
    Evaluation result{entry->name,{},{}};
    result.record=record;
    static const Table table=Load();
    std::string key=std::to_string(record%1000)+"/";
    for(char c:entry->extra)if(c!=' ')key+=c;
    const auto found=table.find(key);
    if(found==table.end()){result.message="Runeword ranges unavailable";return result;}
    if(found->second.empty()){result.message="Fixed bonuses only. No variable rolls.";return result;}
    Items::ItemDetails details{};details.structSize=Items::ItemDetailsSize;
    std::vector<Items::ItemStatValue> stats;
    if(items&&HasItemServiceField(items,ItemServiceDetailsFieldEnd)&&items->getItemDetails){
        items->getItemDetails(ctx,item.handle,&details,nullptr,0);
        if(details.statCount&&details.statCount<=1024){
            stats.resize(details.statCount);
            if(items->getItemDetails(ctx,item.handle,&details,stats.data(),uint32_t(stats.size()))!=Items::Result::Success)
                stats.clear();
            else if(details.statCount<stats.size())stats.resize(details.statCount);
        }
    }
    for(const auto& range:found->second){
        auto r=range.roll;
        for(const auto& stat:stats){
            if(stat.statId!=range.stat||stat.layer!=range.layer)continue;
            int value=stat.value;
            // Flat life and mana use 8 fractional bits. Per-level life is
            // stored as an eighths coefficient in the runeword property.
            if((range.stat==7||range.stat==9||range.stat==216)&&value>r.high&&value%256==0)value/=256;
            if(value<r.low||value>r.high)continue;
            if(r.known&&r.value!=value){r.known=false;break;}
            r.known=true;r.value=value;
        }
        result.rolls.push_back(std::move(r));
    }
    return result;
}
}
