// Scarlett 1.0.2.1, gamemodes: factory 29147A, save state serializers
// 030828 / 030890 (Lucia) and 10386C / 1038D4 (Jason).
namespace fitnessRuntime {
namespace native = shvi::nativedb::_UNNAMED;
constexpr auto& gameplayCharacter=hero::characters;
constexpr uint32_t statsOwner[]{0x25350E5C,0xB3634B85};
constexpr uint64_t stateType[]{0xA18D039024CD9591ull,0x212ADFF2C2AE31BEull};
struct Field { unsigned offset; int table; uint32_t qualifier; };
constexpr Field fields[]{{0x1C,1,0xBA36579A},{0x28,0,0x151FA137},{0x10,2,0x9C0E774C},{0x34,3,0xE391E9E5}};

template<class T> bool read(uintptr_t address,T& result){
    return address && ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),&result,sizeof(result),nullptr);
}
bool isType(uintptr_t object,uint64_t expected){
    uintptr_t type{};uint64_t name{};
    return object && read(object,type) && type && read(type+0x10,name) && name==expected;
}
uintptr_t callback(uintptr_t base,uint32_t handle){
    // The event registry allocates its delegate handles in script heap 2.
    if(!(handle&0x80000000u))return 0;
    uintptr_t heap{},table{},slots{},entry{};
    uint32_t capacity{},stride{};
    if(!read(base+0xABC3C20+2*sizeof(uintptr_t),heap)||!heap)return 0;
    table=heap+0x1588+64*(handle&15u);
    const auto index=(handle&0x0ffffff0u)>>4;
    if(!read(table+8,slots)||!slots||!read(table+16,capacity)||!read(table+20,stride)||
       stride!=sizeof(entry)||index>=capacity||!read(slots+index*stride,entry))return 0;
    return entry&0x000000ffffffffffull;
}
uintptr_t receiver(uintptr_t base,uint32_t handle){
    const auto delegate=callback(base,handle);
    uint32_t method{};uintptr_t service{};
    return delegate && read(delegate+24,method) && method==0x1B8019 &&
           read(delegate+40,service) && isType(service,0x0CCF44FFE8C88442ull)?service:0;
}
struct Service {uintptr_t object{};uint32_t owner{};};
bool resolve(uintptr_t (&objects)[2],Service* fitnessService=nullptr){
    const auto base=titleImage.load();
    // Registration native 03C10460 -> 2A1F960. Check both RIP-relative loads
    // before reading the game's current callback table.
    constexpr std::array<uint8_t,14> expected{0x44,0x8b,0x3d,0xd3,0x62,0x1a,0x05,0x4c,0x8b,0x25,0xd4,0x62,0x1a,0x05};
    std::array<uint8_t,expected.size()> instructions{};
    uint32_t groups{};uintptr_t table{};
    if(!base || !read(base+0x2A1FA66,instructions) || instructions!=expected ||
       !read(base+0x7BC5D40,groups) || !groups || groups>4096 ||
       !read(base+0x7BC5D48,table) || !table)return false;
    struct Entry {uint32_t key,owner,begin,end;};
    struct Group {int8_t slots[16];Entry entries[16];};
    static_assert(sizeof(Group)==0x110);
    uintptr_t found[2]{};
    Service binding{};
    for(uint32_t i=0;i<groups;++i){
        Group group{};
        if(!read(table+i*sizeof(Group),group))return false;
        for(unsigned j=0;j<16;++j){
            if(group.slots[j]<0 || !group.entries[j].owner)continue;
            const auto service=receiver(base,group.entries[j].begin);
            uintptr_t saves{},array{},pair[2]{};
            uint32_t length{},stride{};
            if(!service || !read(service+0x38,saves) || !isType(saves,0xDAF9B6FA01FE6446ull) ||
               !read(saves+0x18,array) || !read(array+8,length) || length!=2 ||
               !read(array+0x10,stride) || stride!=sizeof(uintptr_t) || !read(array+0x28,pair) ||
               !isType(pair[0],stateType[1]) || !isType(pair[1],stateType[0]))continue;
            if(found[0] && (found[0]!=pair[1] || found[1]!=pair[0]))return false;
            found[0]=pair[1];found[1]=pair[0];
            binding={service,group.entries[j].owner};
        }
    }
    objects[0]=found[0];objects[1]=found[1];
    if(fitnessService)*fitnessService=binding;
    return found[0]!=0;
}
bool supported(){
    return shvi::native_exists("_0x55413AD8FBD994C2") && shvi::native_exists("_0xEBAF6C9480F85AE3");
}
bool levelExists(unsigned character,const Field& field,int level){
    uint8_t valid{};
    native::_0x55413AD8FBD994C2(gameplayCharacter[character],field.table,level,shvi_p2u(&valid));
    return valid!=0;
}
// 04500D90 resolves a character/preset pair to the same row that Method_24 consumes.
bool presetExists(unsigned character,int preset){
    uint8_t valid{};
    native::_0x27BFC989DE9F7B5B(gameplayCharacter[character],preset,shvi_p2u(&valid));
    return valid!=0;
}
bool refresh(const uintptr_t (&objects)[2]){
    bool readable[2][4]{},ready=false;
    bool physiqueReadable[2]{};
    for(unsigned c=0;c<2;++c){
        auto& body=state.physiques[c];body={};
        physiqueReadable[c]=objects[c] && read(objects[c]+0x0C,body.current);
    }
    for(unsigned c=0;c<2;++c)for(unsigned a=0;a<std::size(fields);++a){
        auto& value=state.fitnessValues[c][a];
        value={};
        readable[c][a]=objects[c] && read(objects[c]+fields[a].offset,value.level);
    }
    for(unsigned c=0;c<2;++c)for(unsigned a=0;a<std::size(fields);++a){
        auto& legacy=state.legacyFitness[c][a];legacy={};
        if(!readable[c][a])continue;
        auto& value=state.fitnessValues[c][a];
        // The native indexes a contiguous array. Its first missing row
        // ends the list for this character and attribute.
        while(value.count<256 && levelExists(c,fields[a],static_cast<int>(value.count)))++value.count;
        if(value.count==256)value.count=0;
        legacy.current=value.level;
        for(unsigned rank=0;rank<value.count && rank<9;++rank)legacy.choices|=1u<<(rank+4);
        ready|=value.count!=0;
    }
    for(auto& body:state.legacyPhysiques)body={};
    if(shvi::native_exists("_0x27BFC989DE9F7B5B")){
        const auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
        const auto list=host?reinterpret_cast<character::ListPhysiques>(GetProcAddress(host,"trainer_list_physiques")):nullptr;
        for(unsigned c=0;c<2;++c){
            auto& legacy=state.legacyPhysiques[c];
            if(!physiqueReadable[c] || !list)continue;
            auto& body=state.physiques[c];
            body.count=list(gameplayCharacter[c],body.choices,fitness::presetCapacity);
            std::sort(body.choices,body.choices+body.count);
            legacy.current=body.current;
            for(unsigned i=0;i<body.count;++i)
                if(body.choices[i]>=0 && body.choices[i]<17)legacy.choices|=1u<<body.choices[i];
            ready|=body.count!=0;
        }
    }
    return ready;
}
struct Shape {int preset,modifier,muscle,weight,reserved[2];};
bool shapeFor(unsigned character,int strength,int weight,Shape& shape){
    uint8_t valid{};
    const auto address=native::_0x2F989D7004B07C3F(gameplayCharacter[character],strength,weight,shvi_p2u(&valid));
    return valid && read(address,shape) && shape.preset>=0 && shvi::native_exists("_0x27BFC989DE9F7B5B") &&
        presetExists(character,shape.preset) &&
        shape.muscle>=0 && shape.muscle<=100 && shape.weight>=0 && shape.weight<=100;
}
bool writeRank(uintptr_t address,int value){
    return WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(address),&value,sizeof(value),nullptr);
}
void clear(){
    for(auto& character:state.fitnessValues)for(auto& attribute:character)attribute={};
    for(auto& body:state.physiques)body={};
    for(auto& character:state.legacyFitness)for(auto& attribute:character)attribute={};
    for(auto& body:state.legacyPhysiques)body={};
}
void command(const Request& request){
    uintptr_t objects[2]{};
    if(!supported() || !resolve(objects)){
        clear();say("原版人物属性服务尚未就绪，请在自由活动时重新读取。");return;
    }
    if(request.action==Action::FitnessRead){
        say(refresh(objects)?"已回读杰森和露西娅的原版属性。":"原版属性表尚未加载。");return;
    }
    const auto character=static_cast<unsigned>(request.key/4);
    const auto attribute=static_cast<unsigned>(request.key%4);
    const auto level=request.value;
    if(request.key>=std::size(gameplayCharacter)*std::size(fields) || level<0 || !levelExists(character,fields[attribute],level)){
        say("游戏属性表没有这个等级。");return;
    }
    if(!resolve(objects)){clear();say("人物属性服务已切换，请重新读取。");return;}
    auto object=objects[character];
    const auto& field=fields[attribute];
    const bool changesShape=attribute==0 || attribute==2;
    Shape shape{};
    uint32_t shapeCharacter{};
    int strength{},weight{};
    if(changesShape){
        if(!shvi::native_exists("_0x2F989D7004B07C3F") || !shvi::native_exists("_0x0CDE8ACB5D22736D") ||
           !shvi::native_exists("_0xC9441974E6FA0BD7") || !read(object+fields[0].offset,strength) ||
           !read(object+fields[2].offset,weight) ||
           !shapeFor(character,attribute==0?level:strength,attribute==2?level:weight,shape)){
            say("原版没有提供对应的力量与体脂组合。");return;
        }
        shapeCharacter=static_cast<uint32_t>(native::_0x0CDE8ACB5D22736D(gameplayCharacter[character]));
        if(!shapeCharacter){say("原版角色体型索引尚未就绪。");return;}
    }
    if(changesShape){
        int currentStrength{},currentWeight{};
        if(!resolve(objects) || !read(objects[character]+fields[0].offset,currentStrength) ||
           !read(objects[character]+fields[2].offset,currentWeight) ||
           currentStrength!=strength || currentWeight!=weight){
            clear();say("原版体型状态已变化，请重新读取。");return;
        }
        object=objects[character];
    }
    // Only overwrite the selected rank and, for physique, its derived preset.
    // Workout history, timers, progress counters and the other character stay intact.
    int before{},oldPreset{};
    if(!read(object+field.offset,before) || (changesShape && !read(object+0x0C,oldPreset))){
        say("无法读取修改前的人物属性。");return;
    }
    if(!writeRank(object+field.offset,level) || (changesShape && !writeRank(object+0x0C,shape.preset))){
        writeRank(object+field.offset,before);
        if(changesShape)writeRank(object+0x0C,oldPreset);
        say("原版属性写入失败，已请求还原。");return;
    }
    int actual{},preset{};
    if(!read(object+field.offset,actual) || actual!=level ||
       (changesShape && (!read(object+0x0C,preset) || preset!=shape.preset))){
        writeRank(object+field.offset,before);
        if(changesShape)writeRank(object+0x0C,oldPreset);
        say("游戏未回读到目标等级，已请求还原。");return;
    }
    native::_0xEBAF6C9480F85AE3(statsOwner[character],field.qualifier,actual);
    if(changesShape){
        native::_0xC9441974E6FA0BD7(shapeCharacter,29,shape.muscle);
        native::_0xC9441974E6FA0BD7(shapeCharacter,14,shape.weight);
    }
    if(resolve(objects))refresh(objects);else clear();
    char message[160];
    snprintf(message,sizeof(message),"%s · %s已回读为原版等级 %d。",fitness::characters[character],fitness::labels[attribute],actual);
    say(message);
}
uintptr_t physiqueController(Service service,unsigned character,uintptr_t saveObject){
    constexpr uint64_t controllerTypes[]{0xB7B283EC17D6708Bull,0x7A68885AE5FD191Aull};
    uintptr_t dictionary{},entries{};
    uint32_t count{},capacity{},stride{};
    if(!service.object || !read(service.object+0x40,dictionary) || !isType(dictionary,0x8A9658A3D92BD98Full) ||
       !read(dictionary+0x10,entries) || !read(dictionary+0x18,count) || count>8 ||
       !read(entries+8,capacity) || count>capacity || !read(entries+0x10,stride) || stride!=24)return 0;
    for(unsigned i=0;i<count;++i){
        const auto entry=entries+0x28+i*stride;
        uintptr_t controller{},stateObject{};
        uint32_t key{};
        if(read(entry+8,key) && key==gameplayCharacter[character] &&
           read(entry+16,controller) && isType(controller,controllerTypes[character]) &&
           read(controller+0x50,stateObject) && stateObject==saveObject)return controller;
    }
    return 0;
}
void applyPhysique(uint64_t now){
    const auto request=*physiqueRequest;
    auto finish=[](const char* message){physiqueRequest.reset();say(message);};
    if(!state.ready || event || visit || now>=request.deadline){
        finish("未取得原版体型服务，请在自由活动时重试。");return;
    }
    if(!preferInstance || !hasOwner || !shvi::native_exists("_0x27BFC989DE9F7B5B")){
        finish("当前故事模块无法调用原版体型流程。");return;
    }
    Service service{};
    uintptr_t objects[2]{};
    if(!resolve(objects,&service))return;
    if(static_cast<uint32_t>(hasOwner())!=service.owner){preferInstance(service.owner);return;}
    if(!presetExists(request.character,request.preset)){
        finish("原版属性表没有为该角色提供此体型。");return;
    }
    // Resolve the live receiver again after the native call, before entering gamemodes.
    const auto owner=service.owner;
    if(!resolve(objects,&service) || service.owner!=owner)return;
    const auto controller=physiqueController(service,request.character,objects[request.character]);
    if(!controller)return;
    constexpr uint32_t setPhysique[]{0x265E1B,0x257BEA};
    const uint64_t args[]{controller,static_cast<uint64_t>(request.preset)};
    if(shvi::script_function_call(director::program,setPhysique[request.character],args,2,nullptr,0)!=SHVI_OK){
        finish("原版体型流程未受理。");return;
    }
    if(!resolve(objects) || !refresh(objects) || state.physiques[request.character].current!=request.preset){
        finish("已调用原版体型流程，尚未回读到目标体型。");return;
    }
    char message[192];
    snprintf(message,sizeof(message),"%s · 游戏已回读所选体型。",fitness::characters[request.character]);
    finish(message);
}
}
