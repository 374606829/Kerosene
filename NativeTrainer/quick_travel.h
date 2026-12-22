#pragma once
#include "event_highlights.h"
#include "story_phases.h"
#include "trainer_api.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace trainer {
enum class QuickGroup { All, Safehouses, Story, Easter, Landmarks, MainStory, OtherStory, StoryHubs, EasterHighlights, EasterOriginal, Community, Count };
inline constexpr const char* quickGroupTitles[]{
    "搜索全部地点", "安全屋", "特殊剧情地点", "彩蛋位置", "经典场所", "主线任务地点",
    "其他任务与委托", "原版剧情据点", "经典彩蛋地点", "原版彩蛋与谜题", "社区地图地点"
};
struct QuickPlace {
    std::string label, aliases;
    const char* source;
    float x,y,z;
    TravelTarget target;
};
struct MapPlace {
    QuickGroup group;
    const char* caption;
    const char* name;
    const char* key;
    float x,y;
    uint32_t nativeKey;
};
inline constexpr MapPlace quickTravelMap[]{
#include "quick_travel_map.inc"
};

class QuickTravelCatalog {
    std::array<std::vector<QuickPlace>, static_cast<size_t>(QuickGroup::Count)> groups;

    static bool worldPosition(float x,float y,float z) {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
            std::max(std::abs(x),std::abs(y))>10.f && std::abs(x)<16384.f && std::abs(y)<16384.f;
    }
    void add(QuickGroup group, QuickPlace place) {
        if(!worldPosition(place.x,place.y,place.z))return;
        auto& list=groups[static_cast<size_t>(group)];
        for(auto& existing:list){
            if(existing.target!=place.target || std::abs(existing.x-place.x)>2.f ||
               std::abs(existing.y-place.y)>2.f || std::abs(existing.z-place.z)>1.f)continue;
            existing.aliases+=" "+place.label+" "+place.aliases;
            return;
        }
        list.push_back(std::move(place));
    }
    void addNative(QuickGroup group, const CatalogEvent& event, std::string label, std::string aliases={}) {
        const auto& d=event.record;
        const auto target=d.shapePosition || d.z==0.f?TravelTarget::MapGround:TravelTarget::StoryPosition;
        char id[10];std::snprintf(id,sizeof(id),"%08X",d.name);
        add(group,{std::move(label),std::string(d.label)+" "+event.familyName+" "+id+" "+aliases,
            d.shapePosition?"原版区域 · 地表":target==TravelTarget::MapGround?"原版坐标 · 地表":"原版坐标",
            d.x,d.y,d.z,target});
    }
    bool addNamed(QuickGroup group, uint32_t key, const char* label, std::string aliases={}) {
        const auto match=std::find_if(std::begin(catalogEvents),std::end(catalogEvents),[key](const auto& event){
            const auto& d=event.record;
            return d.name==key && worldPosition(d.x,d.y,d.z);
        });
        if(match==std::end(catalogEvents))return false;
        addNative(group,*match,label,std::move(aliases));
        return true;
    }

public:
    explicit QuickTravelCatalog(const EventHighlights& highlights) {
        // Keep separate IDs for landmarks sharing the same building or surface.
        groups[static_cast<size_t>(QuickGroup::Community)]={
#include "community_locations.inc"
        };
        // Name existing retail records without duplicating any coordinate literals.
        addNamed(QuickGroup::Landmarks,0x7E930962,"露西娅出狱 · 监狱任务入口");
        addNamed(QuickGroup::Landmarks,0x451DC6FA,"NINE1NINE 夜店");
        addNamed(QuickGroup::Landmarks,0xE5BE14E0,"Stockyard · 第三章劫案集合地");
        addNamed(QuickGroup::Landmarks,0xC9BB6DB9,"罪恶都市国际机场 · VCIA 踩点");
        addNamed(QuickGroup::Landmarks,0xF11B1AAB,"Delights 卡巴莱");
        addNamed(QuickGroup::EasterHighlights,0xC82E476E,"闹鬼公路 · 女鬼遭遇");
        addNamed(QuickGroup::EasterHighlights,0x20C970A3,"沼泽女巫 · 西村初遇");
        addNamed(QuickGroup::EasterHighlights,0xD1D619DD,"凯尔农场 · 谷仓变身");
        for(const auto& point:quickTravelMap){
            auto aliases=std::string(point.name)+" "+point.key;
            if(point.nativeKey && addNamed(point.group,point.nativeKey,point.caption,aliases))continue;
            add(point.group,{point.caption,std::move(aliases),"攻略图钉 · 地表",
                point.x,point.y,0.f,TravelTarget::MapGround});
        }
        for(const auto& event:catalogEvents){
            switch(event.type){
            case 0x303B6E25: addNative(QuickGroup::MainStory,event,event.record.label);break;
            case 0xCBDE051F: case 0x9258E032: case 0x98EB7FE1:
                addNative(QuickGroup::OtherStory,event,event.record.label);break;
            case 0x81B1B9D0: addNative(QuickGroup::StoryHubs,event,event.record.label);break;
            default:
                const std::string_view kind=event.typeName;
                if(kind=="aftermath")addNative(QuickGroup::OtherStory,event,event.record.label);
                else if(kind=="Discoverable" || kind=="puzzle" || kind=="secret")
                    addNative(QuickGroup::EasterOriginal,event,event.record.label);
                break;
            }
        }
        for(const auto& topic:highlights.topics){
            for(const auto* routes:{&topic.routes,&topic.places}){
                for(const auto& route:*routes){
                    const auto& event=catalogEvents[route.event];
                    const auto label=route.label==topic.title?topic.title:topic.title+" · "+route.label;
                    addNative(QuickGroup::EasterHighlights,event,label);
                }
            }
        }
        for(const auto& phase:storyPhases){
            if(!phase.scene || phase.z<=0.f)continue;
            add(QuickGroup::EasterHighlights,{phase.label,"原版章节","原版章节坐标",
                phase.x,phase.y,phase.z,TravelTarget::StoryPosition});
        }
        for(const auto group:{QuickGroup::MainStory,QuickGroup::OtherStory,QuickGroup::StoryHubs,QuickGroup::EasterOriginal}){
            auto& list=groups[static_cast<size_t>(group)];
            std::stable_sort(list.begin(),list.end(),[](const QuickPlace& a,const QuickPlace& b){return a.label<b.label;});
        }
    }

    const std::vector<QuickPlace>& at(QuickGroup group)const {return groups[static_cast<size_t>(group)];}
};
}
