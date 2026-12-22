#pragma once
#include "event_catalog.h"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace trainer {
struct FeaturedRoute { unsigned event; std::string label; };
struct FeaturedTopic {
    std::string theme,title,description,source;
    std::vector<FeaturedRoute> routes,places;
    size_t openingCount{};
};
struct EventHighlights {
    std::vector<FeaturedTopic> topics;
    std::vector<std::string> themes;
    std::map<std::string,std::pair<std::string,std::string>> sources;
};
inline uint32_t eventNameHash(const std::string& name){
    uint32_t h=0;
    for(unsigned char c:name){if(c>='A' && c<='Z')c+=32;h+=c;h+=h<<10;h^=h>>6;}
    h+=h<<3;h^=h>>11;return h+(h<<15);
}
inline EventHighlights readHighlights(const std::filesystem::path& path){
    EventHighlights result;
    std::ifstream in(path);
    if(!in)return result;
    std::map<uint32_t,std::vector<unsigned>> programs,keys;
    for(unsigned i=0;i<std::size(catalogEvents);++i){
        const auto& d=catalogEvents[i].record;
        if(d.program)programs[d.program].push_back(i);
        keys[d.name].push_back(i);
    }
    std::string line;
    while(std::getline(in,line)){
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(line.empty() || line.front()=='#')continue;
        std::istringstream fields(line);
        FeaturedTopic t;
        if(!std::getline(fields,t.theme,'\t') || !std::getline(fields,t.title,'\t') ||
           !std::getline(fields,t.description,'\t') || !std::getline(fields,t.source,'\t'))continue;
        if(t.theme=="@source"){
            if(t.source.starts_with("https://"))result.sources[t.title]={t.description,t.source};
            continue;
        }
        std::string bindings;
        if(!std::getline(fields,bindings) || (t.source!="-" && !result.sources.contains(t.source)))continue;
        std::istringstream list(bindings);
        std::string token;
        while(std::getline(list,token,'|')){
            if(token.size()<3 || token[1]!=':')continue;
            const auto cut=token.find('=',2);
            const auto name=token.substr(2,cut==std::string::npos?cut:cut-2);
            const auto label=cut==std::string::npos?t.title:token.substr(cut+1);
            const char kind=token.front();
            uint32_t hash=0;
            if(kind=='x'){
                const auto end=name.data()+name.size();
                const auto [ptr,ec]=std::from_chars(name.data(),end,hash,16);
                if(name.size()!=8 || ec!=std::errc{} || ptr!=end)continue;
            }else if(kind=='p' || kind=='k' || kind=='a')hash=eventNameHash(name);
            else continue;
            const auto& index=kind=='p'?programs:keys;
            const auto matches=index.find(hash);
            if(matches==index.end())continue;
            auto& dest=kind=='a'?t.places:t.routes;
            for(unsigned i:matches->second){
                const auto& d=catalogEvents[i].record;
                if(kind=='a' && !(d.x || d.y || d.z))continue;
                if(std::none_of(dest.begin(),dest.end(),[i](const auto& r){return r.event==i;}))dest.push_back({i,label});
            }
            if(kind!='a' && !t.openingCount)t.openingCount=t.routes.size();
        }
        if(std::find(result.themes.begin(),result.themes.end(),t.theme)==result.themes.end())result.themes.push_back(t.theme);
        result.topics.push_back(std::move(t));
    }
    return result;
}
}
