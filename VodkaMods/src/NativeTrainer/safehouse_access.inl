// Read-only views for a single nearby StoryHub. No grants, writes to story
// tags, mission flags or edits to the game's serialized property collection.
namespace access {
using homes::Home;
struct TagList {uint32_t capacity,count; const uint32_t* keys;};
struct ChapterCondition {uint64_t header[2]; TagList required,any,excluded,extra;};
struct NativeCall {const uint64_t* args; uint64_t* result; uint32_t argc,retc;};
static_assert(offsetof(ChapterCondition,required)==0x10 && sizeof(ChapterCondition)==0x50);
static_assert(offsetof(TagList,count)==4 && offsetof(TagList,keys)==8);

std::atomic<const Home*> current{};
// A story teleport can load its trigger volume before the fade-in.
// Only the exact chapter predicate can see the upcoming destination.
std::atomic<const Home*> streaming{};
std::atomic_uint32_t hubThread{},observedThread{},observedName{};
std::atomic_uint32_t chapterMatches{},tagReads{},ownerReads{};
uintptr_t image{};
// The shared condition interface can also return 2 (no evaluation
// context). Preserve the full return register through this callback.
using ChapterCheck=int(__fastcall*)(const ChapterCondition*,void*);
using OwnerQuery=const TagList*(__fastcall*)(uint32_t);
using PropertyQuery=bool(__fastcall*)(uint32_t,uint8_t);
using NativeHandler=void(__fastcall*)(NativeCall*);
ChapterCheck originalChapter{};
OwnerQuery originalOwners{};
PropertyQuery originalProperty{};
NativeHandler originalTag{},threadId{},threadName{};

// story000 type 25CE42BD. Y Hotel only checks distance. For the Bayside
// predicate compare the exact exclusion set, independent of runtime order.
constexpr uint32_t baysideExcluded[]{0xCC9B51B9,0x47B03A5C,0x63F7F2EB,0x98175B29};
bool chapterPredicate(const Home& house,const ChapterCondition& c) {
    if(&house==&homes::all[3] || c.required.count!=1 || !c.required.keys ||
       *c.required.keys!=house.chapter || c.any.count || c.extra.count)return false;
    if(&house!=&homes::all[2])return !c.excluded.count;
    if(c.excluded.count!=std::size(baysideExcluded) || !c.excluded.keys)return false;
    return std::is_permutation(std::begin(baysideExcluded),std::end(baysideExcluded),c.excluded.keys);
}
int __fastcall checkChapter(const ChapterCondition* c,void* context) {
    const auto* house=current.load();
    if(!house)house=streaming.load();
    if(house && c && chapterPredicate(*house,*c)){
        ++chapterMatches;
        return 1;
    }
    return originalChapter(c,context);
}

// Only the script array reader and the original BB682399 property condition
// receive this immutable view. Other readers, including serialization, pass through.
const TagList* __fastcall owners(uint32_t key) {
    const auto* house=current.load();
    if(house && key==house->property->name){
        const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress())-image;
        static constexpr uint32_t characters[]{0x072B3FF4,0xD058819F};
        static constexpr TagList occupants{2,2,characters};
        if(caller==0x4484C28 || caller==0x2ACE339){++ownerReads;return &occupants;}
    }
    return originalOwners(key);
}

// gamemodes::25A103 normally changes the category-1 bit with 04C17750/B0.
// Intercept its read instead, so a save made while sleeping keeps the real bit.
bool __fastcall propertyAvailable(uint32_t key,uint8_t category) {
    const auto* house=current.load();
    return (category==1 && house && key==house->property->name) || originalProperty(key,category);
}

std::optional<bool> hubTag(const Home& house,uint32_t tag) {
    // flowchapterN and flowchapterNcomplete are separate graph nodes.
    // Only the selected dwelling sees a chapter before its handover.
    constexpr uint32_t completed[]{0xB09393B7,0xB3156907,0xCC9B51B9,0x009DFBED,0xEB86F9E1};
    static_assert(std::size(completed)==std::size(homes::all));
    for(size_t i=0;i<std::size(homes::all);++i){
        if(homes::all[i].chapter==tag)return &homes::all[i]==&house;
        if(completed[i]==tag)return i<size_t(&house-homes::all);
    }
    if(&house==&homes::all[1]){
        // MTL_MONT (0061ED, 0E5C87), MTL_CONT and both BIL_MOTEL routes.
        if(tag==0xFE86C6B5 || tag==0x90E8A8B9 || tag==0x4AB0CC3B)return false;
        if(tag==0xE5ACEE13)return true; // inhabited C246ECC5 furniture
    }
    return std::nullopt;
}
void __fastcall readTag(NativeCall* call) {
    const auto* house=current.load();
    // The VM may reuse an argument cell as the native's result.
    const auto value=house && call && call->argc==1 && call->retc==1 && call->args && call->result ?
        hubTag(*house,uint32_t(call->args[0])) : std::nullopt;
    originalTag(call);
    if(!value || current.load()!=house)return;
    uint64_t active{};
    NativeCall query{nullptr,&active,0,1};
    threadId(&query);
    // Thread ID and script name are separate in this VM. The first tag
    // reads can run before the dispatcher publishes the child instance.
    if(!uint32_t(active))return;
    const auto owner=hubThread.load();
    const auto id=uint32_t(active);
    uint64_t name{};
    if(id!=owner && id!=house->hub->name){
        NativeCall identify{&active,&name,1,1};
        threadName(&identify);
        if(uint32_t(name)!=house->hub->name && uint32_t(name)!=house->hub->entry &&
           (uint32_t(name)!=house->hub->program || (owner && owner!=id)))return;
    }
    if(current.load()!=house)return;
    if(name)observedName.store(uint32_t(name));
    observedThread.store(id);
    *call->result=*value;
    ++tagReads;
}

constexpr std::uint8_t chaptersSig[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28,0x4c,0x8b,0x71,0x18};
constexpr std::uint8_t ownershipSig[]{0x56,0x48,0x83,0xec,0x20,0xe8,0xe6,0x4f,0x31,0x00,0x48,0x85,0xc0,0x74,0x65};
constexpr std::uint8_t propertySig[]{0x48,0x8b,0x05,0x61,0x46,0xec,0x05,0x41,0x89,0xd1,0x41,0x89,0xc8,0x8b,0x08,0x48,0x8b,0x50,0x08,0xe9};
constexpr std::uint8_t readTagSig[]{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x31};
constexpr std::uint8_t getThreadSig[]{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x2b};
constexpr std::uint8_t threadNameSig[]{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x30};
constexpr std::uint8_t readOwnersSig[]{0x89,0xf1,0xe8,0x38,0xe1,0x5c,0xfc,0x48,0x85,0xc0,0x74,0x49,0x8b,0x50,0x04,0x31};
constexpr std::uint8_t checkOwnersSig[]{0x89,0xf1,0x48,0x89,0xc7,0xe8,0x27,0x4a,0xf8,0xfd,0x48,0x85,0xc0,0x74,0x36};
constexpr std::uint8_t ownerThunkSig[]{0xe9,0xcb,0x1f,0x77,0x00};

template<size_t N>
bool matches(uintptr_t base,uintptr_t rva,const uint8_t (&bytes)[N]) {
    uint8_t sample[N]{};
    if(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(base+rva),sample,N,nullptr) &&
       !std::memcmp(bytes,sample,N))return true;
    char line[96];snprintf(line,sizeof(line),"F5 safehouses: incompatible binding at %08llX",rva);
    shvi::api()->log(line);return false;
}
struct Binding {uintptr_t rva;void* detour;void** original;};
Binding bindings[]{
    {0x487BD0,reinterpret_cast<void*>(&checkChapter),reinterpret_cast<void**>(&originalChapter)},
    {0x11C4D30,reinterpret_cast<void*>(&owners),reinterpret_cast<void**>(&originalOwners)},
    {0x4C1F1C0,reinterpret_cast<void*>(&propertyAvailable),reinterpret_cast<void**>(&originalProperty)},
    {0x3CCF7C0,reinterpret_cast<void*>(&readTag),reinterpret_cast<void**>(&originalTag)}
};
void clear() {
    current.store(nullptr);
    hubThread.store(0);
    observedThread=observedName=0;
    chapterMatches=tagReads=ownerReads=0;
}
void disable() {
    streaming=nullptr;
    clear();
    if(image)for(const auto& b:bindings)if(*b.original)MH_DisableHook(reinterpret_cast<void*>(image+b.rva));
}
bool bind(uintptr_t base) {
    if(!base)base=reinterpret_cast<uintptr_t>(GetModuleHandleW(L"game_scarlett_master.exe"));
    if(!base || (image && base!=image))return false;
    if(!image){
        if(!matches(base,0x487BD0,chaptersSig) || !matches(base,0x11C4D30,ownershipSig) ||
           !matches(base,0x4C1F1C0,propertySig) || !matches(base,0x3CCF7C0,readTagSig) ||
           !matches(base,0x4468FF0,getThreadSig) || !matches(base,0x445E410,threadNameSig) ||
           !matches(base,0x4484C21,readOwnersSig) ||
           !matches(base,0x2ACE32F,checkOwnersSig) || !matches(base,0xA52D60,ownerThunkSig))return false;
        const auto init=MH_Initialize();
        if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED)return false;
        HMODULE pinned{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                              reinterpret_cast<LPCWSTR>(&checkChapter),&pinned))return false;
        threadId=reinterpret_cast<NativeHandler>(base+0x4468FF0);
        threadName=reinterpret_cast<NativeHandler>(base+0x445E410);
        image=base;
    }
    for(const auto& b:bindings){
        auto target=reinterpret_cast<void*>(image+b.rva);
        auto result=*b.original ? MH_OK : MH_CreateHook(target,b.detour,b.original);
        if(result==MH_OK)result=MH_EnableHook(target);
        if(result!=MH_OK && result!=MH_ERROR_ENABLED){
            char line[112];snprintf(line,sizeof(line),"F5 safehouses: hook %08llX failed %s",b.rva,MH_StatusToString(result));
            shvi::api()->log(line);disable();return false;
        }
    }
    return true;
}
}
