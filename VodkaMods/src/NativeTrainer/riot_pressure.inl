// Build 1794606036. 051CFAA0 visits a ped's perception list. For each
// accepted new pair it allocates a 28-byte record from the shared pool.
// The recorded crash at 015510D7 had live==capacity==2250, free==1FFFE.
// Limit new pairs at the caller's existing accept/reject decision only.
// No changes to the allocator, live entries, reference counts or frees.
namespace pressure {
using Accept=bool(__fastcall*)(const void*,const void*,const void*,uint32_t*,uint32_t*);
Accept original{};
void* address{};
uintptr_t caller{},poolSlot{};
std::atomic_bool active{},congested{};
std::atomic_uint32_t skipped{};
uint64_t nextSample{};
uint32_t live{},capacity{},peak{};

bool __fastcall accept(const void* list,const void* source,const void* target,uint32_t* side,uint32_t* relation){
    if(active.load(std::memory_order_acquire) && reinterpret_cast<uintptr_t>(_ReturnAddress())==caller &&
       list && source && target){
        const auto a=memberId(source),b=memberId(target);
        if(a && b && a!=b){
            uint32_t count{};
            std::memcpy(&count,static_cast<const unsigned char*>(list)+4,sizeof(count));
            const auto hero=controlledId.load(std::memory_order_relaxed);
            const bool priority=selected(a,b) || a==hero || b==hero;
            if(congested.load(std::memory_order_relaxed) || count>=(priority?5u:2u)){
                skipped.fetch_add(1,std::memory_order_relaxed);
                return false;
            }
        }
    }
    return original(list,source,target,side,relation);
}
bool install(uintptr_t base){
    if(address)return true;
    constexpr unsigned char decision[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x20};
    constexpr unsigned char branch[]{0xe8,0x71,3,0,0,0x84,0xc0,0x0f,0x85,0x6a,1,0,0};
    constexpr unsigned char allocate[]{0xe8,0xcb,0x11,0x38,0xfc,0x48,0x85,0xc0,0x74,0x4e};
    if(!matches(base+0x51D0050,decision) || !matches(base+0x51CFCDA,branch) ||
       !matches(base+0x51CFE90,allocate))return false;
    const auto result=MH_Initialize();
    if(result!=MH_OK && result!=MH_ERROR_ALREADY_INITIALIZED)return false;
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                          reinterpret_cast<LPCWSTR>(&accept),&pinned))return false;
    auto* entry=reinterpret_cast<void*>(base+0x51D0050);
    caller=base+0x51CFCDF;
    if(MH_CreateHook(entry,reinterpret_cast<void*>(&accept),reinterpret_cast<void**>(&original))!=MH_OK)return false;
    if(MH_EnableHook(entry)!=MH_OK){MH_RemoveHook(entry);original=nullptr;return false;}
    address=entry;
    return true;
}
bool sample(uint64_t now){
    if(nextSample && now<nextSample)return true;
    uintptr_t ptr{};
    struct Header {uintptr_t items;uint32_t stride,limit,used,reserved[3],free;};
    static_assert(offsetof(Header,free)==0x20);
    Header h{};
    if(!poolSlot || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(poolSlot),&ptr,sizeof(ptr),nullptr) ||
       !ptr || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(ptr),&h,sizeof(h),nullptr) ||
       !h.items || h.stride!=28 || !h.limit || h.limit>0x1FFFE || h.used>h.limit)return false;
    capacity=h.limit;live=h.used;peak=std::max(peak,live);
    const bool slow=congested.load(std::memory_order_relaxed);
    const bool high=live*100>=capacity*(slow?58u:72u) || h.free==0x1FFFE;
    if(high!=slow){
        congested.store(high,std::memory_order_release);
        char line[112];
        snprintf(line,sizeof(line),"F5 riot pool %s used=%u/%u",high?"pause":"resume",live,capacity);
        shvi::api()->log(line);
    }
    nextSample=now+80;
    return true;
}
bool begin(uintptr_t base,uint64_t now){
    constexpr unsigned char load[]{0x48,0x8b,0x0d,0x1c,0xcf,0xad,8};
    constexpr unsigned char empty[]{0x48,0x8b,0x41,0x20,0x3d,0xfe,0xff,1,0,0x74,0x56};
    if(!base || !matches(base+0x1551065,load) || !matches(base+0x1551076,empty))return false;
    poolSlot=base+0xA02DF88;
    peak=0;nextSample=0;skipped=0;congested=false;
    if(!sample(now) || !install(base))return false;
    active.store(true,std::memory_order_release);
    return true;
}
void report(){
    char line[120];
    snprintf(line,sizeof(line),"F5 riot pool used=%u/%u peak=%u deferred=%u paused=%d",
             live,capacity,peak,skipped.exchange(0),int(congested.load()));
    shvi::api()->log(line);peak=live;
}
void stop(){active.store(false,std::memory_order_release);}
void shutdown(){stop();if(address)MH_DisableHook(address);}
}
