// Included in safehouses on the SHVI story tick. The same FA79D23F
// (blip_style_safehouse) is used by gamemodes and gamemodes.story000.
namespace map {
constexpr uint32_t style=0xFA79D23F;
int handles[std::size(homes::all)]{};
uint64_t nextCheck{};
unsigned lastCount{};
bool pendingRemoval{};

bool matches(int blip,const Discovery& entry) {
    if(!blip || !n::DOES_BLIP_EXIST(blip))return false;
    const auto at=n::GET_BLIP_COORDS(blip);
    return std::abs(at.x-entry.x)<1.f && std::abs(at.y-entry.y)<1.f;
}
void update(uint64_t now,bool enabled) {
    if(!state.ready || now<nextCheck)return;
    // REMOVE_BLIP reads the current script owner. Never call it on an
    // ownerless tick or from the unload callback.
    if(!hasOwner || !hasOwner()){
        if(preferOwner)preferOwner();
        return;
    }
    nextCheck=now+2500;
    unsigned count{};
    for(size_t i=0;i<std::size(handles);++i){
        const auto& entry=homes::all[i].entrance();
        auto& id=handles[i];
        if(!matches(id,entry))id=0; // stale / recycled handle
        if(enabled && !id){
            id=n::BLIP_ADD_FOR_COORDS(style,{entry.x,entry.y,entry.z,0});
        }else if(!enabled && id){
            int old=id;
            n::REMOVE_BLIP(reinterpret_cast<uint64_t>(&old));
            if(!old || !n::DOES_BLIP_EXIST(id))id=0;
        }
        if(id && n::DOES_BLIP_EXIST(id))++count;
    }
    pendingRemoval=!enabled && count!=0;
    if(count!=lastCount || (enabled && !count && !lastCount)){
        char msg[96];
        snprintf(msg,sizeof(msg),"F5 safehouses: map markers=%u/%zu style=%08X",count,std::size(handles),style);
        shvi::api()->log(msg);
    }
    lastCount=count;
}
void toggle(bool enabled){
    nextCheck=0;
    pendingRemoval=!enabled;
    update(GetTickCount64(),enabled);
}
}
