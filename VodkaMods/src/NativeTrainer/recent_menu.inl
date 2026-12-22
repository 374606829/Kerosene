// This file is included inside menu.cpp's private namespace. Rebuild current
// rows from trusted menu definitions. Settings never supply a callback, a
// raw game request, an unchecked array index, or an entity reference.
void recentStory(const std::string& id){
    static const auto byGuid=[]{
        std::map<std::string,unsigned> result;
        for(unsigned i=0;i<std::size(catalogEvents);++i)
            result.try_emplace(eventGuid(catalogEvents[i].record),i);
        return result;
    }();
    const auto it=byGuid.find(id.substr(id.find('.')+1));
    if(it==byGuid.end())return;
    const unsigned i=it->second;
    const auto& entry=catalogEvents[i];
    if(id.starts_with("mission.")){
        if(mission::selectable(entry))link(missionTitle(i),Page::MissionEntry,i);
    }else if(id.starts_with("site.")){
        const auto* d=&entry.record;
        if(d->x || d->y || d->z)
            option(id,"前往 "+events().labels[i],[d]{return dispatch({Action::EventSite,0,d->x,d->y,d->z});});
    }else eventLink(i);
}
void recentPlace(const std::string& id){
    static const auto byId=[]{
        std::map<std::string,const QuickPlace*> result;
        for(unsigned i=0;i<static_cast<unsigned>(QuickGroup::Count);++i)
            for(const auto& place:places().at(static_cast<QuickGroup>(i)))
                result.try_emplace(placeId(place),&place);
        return result;
    }();
    if(auto it=byId.find(id);it!=byId.end())placeRow(it->second);
}
void recentAttribute(const std::string& id){
    const auto separator=id.find('.');
    if(separator==std::string::npos)return;
    const auto value=id.substr(separator+1);
    const auto key=parseHex(value);
    if(hex(key)!=value)return;
    constexpr auto characters=std::size(fitness::characters),stats=std::size(fitness::labels);
    if(id.starts_with("fitness.") && key<characters*stats){
        const auto c=key/stats,a=key%stats;
        const auto& stat=world.fitnessValues[c][a];
        add(std::string(fitness::characters[c])+" · "+fitness::labels[a],
            [key]{go(Page::FitnessChoices,key);refreshFitness();},stat.count?fitnessLevel(a,stat.level):"›");
    }else if(id.starts_with("physique.") && key<characters){
        const auto& body=world.physiques[key];
        add(std::string(fitness::characters[key])+" · 体型",
            [key]{go(Page::PhysiqueChoices,key);refreshFitness();},body.count?physiqueName(body.current):"›");
    }else if(id.starts_with("profile.") && key<=characters){
        const std::string who=key==characters?"两位主角":fitness::characters[key];
        attributeLink((who+" · 犯罪档案").c_str(),Page::ProfileChoices,key);
    }else if(id.starts_with("relationship.") && key<2){
        attributeLink(key?"编辑完整分数范围":"编辑关系分数",Page::RelationshipChoices,key);
    }
}
void shortcutRows(const std::vector<std::string>& ids){
    const auto has=[&](std::string_view prefix){
        return std::any_of(ids.begin(),ids.end(),[prefix](const auto& s){return s.starts_with(prefix);});
    };
    // Only build the small option groups present in the history. Navigation
    // and input rows are excluded unless they explicitly expose an editor.
    std::map<std::string,Row> tools;
    const auto collect=[&](Page source,uint64_t key=0){
        buildRows({source,0,key});
        for(auto& row:rows)if(!row.shortcut.empty()){
            auto id=row.shortcut;
            tools.try_emplace(std::move(id),std::move(row));
        }
        rows.clear();
    };
    const auto command=[&](Action a){return has("cmd."+std::to_string(unsigned(a))+".");};
    if(command(Action::Scan)){
        cmd("收录附近 100 米的模型",Action::Scan);
        tools.emplace(rows.back().shortcut,rows.back());
        rows.clear();
    }
    if(has("player.") || command(Action::Heal) || command(Action::Repair))collect(Page::Player);
    if(has("player.hero_switch"))collect(Page::SwitchHero);
    if(has("item.") && !mergedMenu)collect(Page::Guns);
    if(has("travel.") || command(Action::Return))collect(Page::Locations);
    if(command(Action::KillStats) || command(Action::KillClear) || command(Action::KillLock))collect(Page::Reputation);
    if(has("clock.") || command(Action::ClockPause) || command(Action::Weather) ||
       (mergedMenu && has("feature."+hex(unsigned(Feature::PcClock)))))collect(Page::Climate);
    bool groups[static_cast<unsigned>(FeatureGroup::World)+1]{};
    groups[unsigned(FeatureGroup::World)]=has("world.");
    groups[unsigned(FeatureGroup::Climate)]=has("weather.");
    for(const auto& id:ids)if(id.starts_with("feature.")){
        if(const auto* row=findFeature(parseHex(id.substr(8))))groups[unsigned(row->group)]=true;
    }
    for(unsigned i=0;i<std::size(groups);++i)if(groups[i])collect(Page::Features,i);
    for(const auto& id:ids){
        if(const auto it=tools.find(id);it!=tools.end()){
            rows.push_back(std::move(it->second));
        }else if(id.starts_with("0x")){
            const auto key=parseHex(id);
            if(key==viceFavorite || key==ghostFavorite)eventShortcut(int(key));
            else if(auto* m=lookup(key))link(m->label,Page::Model,key);
        }else if(id=="bank.buckme")link("BuckMe 银行",Page::BuckMe);
        else if(id=="mission.branches")link("当前任务分支预选",Page::MissionBranches);
        else if(id=="models.owned")link("本次生成的实体",Page::Owned);
        else if(id=="models.verified")modelFilter();
        else if(id=="eventMode")eventCondition();
        else if(id.starts_with("event.") || id.starts_with("site.") || id.starts_with("mission."))recentStory(id);
        else if(id.starts_with("place."))recentPlace(id);
        else recentAttribute(id);
    }
}
void recentPage(){
    shortcutRows(recent);
    title="最近使用";
    if(rows.empty())add("暂无记录");
}
void toolSearch(){
    const auto term=lower(toolQuery);
    std::vector<Row> results;
    // Rebuild current actions and their live values using the normal factories.
    // Never execute a row or submit a game request while indexing it.
    const auto collect=[&](Page source,unsigned key=0){
        buildRows({source,0,key});
        for(auto& row:rows){
            if(!row.run || !pinnable(row.shortcut))continue;
            if(!term.empty() && lower(row.label+" "+row.shortcut+" "+title).find(term)==std::string::npos)continue;
            results.push_back(std::move(row));
        }
        rows.clear();
    };
    for(unsigned group=0;group<=unsigned(FeatureGroup::World);++group)collect(Page::Features,group);
    collect(Page::Player);
    collect(Page::Locations);
    collect(Page::Climate);
    title="搜索功能 · "+std::to_string(results.size());
    searchRow("输入功能名或分类",toolQuery);
    for(auto& row:results)rows.push_back(std::move(row));
    if(results.empty())add("没有匹配的功能");
}
