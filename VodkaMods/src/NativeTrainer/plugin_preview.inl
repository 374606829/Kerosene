void pluginPreview(){
    using namespace story_plugin;
    title="插件预览";
    auto worldModule=GetModuleHandleW(L"TrainerWorld.asi");
    auto read=worldModule?reinterpret_cast<story_plugin::Read>(GetProcAddress(worldModule,"trainer_preview_plugin_v1")):nullptr;
    auto set=worldModule?reinterpret_cast<story_plugin::Set>(GetProcAddress(worldModule,"trainer_enable_plugin_v1")):nullptr;
    if(!read || !set){add("等待 F5 剧情插件接口就绪");return;}
    for(unsigned index=0;index<64;++index){
        Preview item{};
        if(!read(index,&item,sizeof(item)))break;
        if(!item.available){
            add(item.name,{},"未加载");
            add("请确认独立插件文件是否完整");
            continue;
        }
        add(item.name,[index,set,read]{
            Preview current{};
            if(!read(index,&current,sizeof(current)) || !current.available){status("插件暂不可用。");return;}
            auto rc=set(index,!current.enabled);
            if(rc!=1){status(rc<0?"插件设置写入失败，已保留原状态。":"插件暂不可用。");return;}
            status(current.enabled?"已取消勾选，已接管的剧情保留到退出。":"已勾选，按原版流程进入对应分支即可。");
        },item.enabled?"[✓]":"[ ]");
        add(std::string("简介 · ")+item.summary);
        add(std::string("条件 · ")+item.trigger);
        add(std::string("内容 · ")+item.content);
        add(std::string("范围 · ")+item.limit);
        const char* detail="";
        switch(item.status){
        case Status::Off: detail=item.enabled?"等待脚本启用":"未启用";break;
        case Status::Waiting: detail="已启用，等待对应剧情";break;
        case Status::Armed: detail="原版冲关演出中";break;
        case Status::Handoff: detail="正在交还驾驶控制";break;
        case Status::Driving: detail="已确认驾驶位和镜头";break;
        case Status::PendingOff: detail="本轮已接管，下次关闭";break;
        case Status::Unsupported: detail="脚本不匹配，保留原版";break;
        case Status::Incomplete: detail="未确认交接，请重读检查点";break;
        }
        add(std::string("状态 · ")+detail);
        add("选中插件名按确认键切换，自动保存");
    }
    if(rows.empty())add("暂无可预览的插件");
}
