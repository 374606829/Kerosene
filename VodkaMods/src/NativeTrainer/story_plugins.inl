// Independent binaries live outside both SHVI's auto-load folder and the
// trainer-only staging directory. Only explicit plugin entries are opened.
namespace storyPlugins {
using namespace story_plugin;
namespace fs=std::filesystem;
struct Slot {
    const wchar_t* id;
    const char* label;
    HMODULE module{};
    const Descriptor* plugin{};
    const char* (__cdecl *takeNotice)(){};
    void (__cdecl *draw)(const void*,float,float){};
    fs::path setting;
    std::atomic_bool enabled{};
    std::atomic<Status> current{Status::Off};
    bool running{};
};
Slot slots[]={{L"NoSurrender","决不投降 · 冲出封锁线"}};
std::mutex settingsLock;

fs::path rootFolder() {
    wchar_t path[32768];
    auto len=GetEnvironmentVariableW(L"VODKA_STORY_ROOT",path,std::size(path));
    if(len && len<std::size(path) && fs::path(path).is_absolute()) return path;
    return {};
}
void load(const shvi_api* api) {
    std::lock_guard lock(settingsLock);
    wchar_t selected[2]{};
    const bool local=GetEnvironmentVariableW(L"VODKA_STORY",selected,2)==1;
    if(local && selected[0]!=L'1')return;
    auto root=rootFolder();
    if(root.empty())return;
    for(auto& s:slots) {
        auto dir=root/s.id;
        if(local){
            // Session-only switch. Leave the shared story project untouched.
            s.setting.clear();
            s.enabled.store(true);
        }else{
            s.setting=dir/L"enabled.txt";
            std::ifstream config(s.setting);
            int value=0;
            s.enabled.store(bool(config>>value) && value==1);
        }
        auto file=dir/L"bin"/(std::wstring(s.id)+L".asi");
        s.module=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!s.module){api->log("F5 plugin preview: module unavailable");continue;}
        auto open=reinterpret_cast<Open>(GetProcAddress(s.module,"story_plugin_open"));
        s.plugin=open?open(api,1):nullptr;
        if(!s.plugin || !s.plugin->tick || !s.plugin->shutdown){
            s.plugin=nullptr;
            FreeLibrary(s.module);s.module=nullptr;
            api->log("F5 plugin preview: incompatible interface");
            continue;
        }
        s.takeNotice=reinterpret_cast<decltype(s.takeNotice)>(GetProcAddress(s.module,"story_plugin_take_notice"));
        s.draw=reinterpret_cast<decltype(s.draw)>(GetProcAddress(s.module,"story_plugin_draw"));
        s.current.store(s.enabled?Status::Waiting:Status::Off);
        api->log("NoSurrender: story plugin interface ready");
    }
}
int read(unsigned i,Preview* out,uint32_t size) {
    if(!out || size!=sizeof(Preview) || i>=std::size(slots))return 0;
    std::lock_guard lock(settingsLock);
    auto& s=slots[i];
    auto* p=s.plugin;
    *out={};
    auto copy=[](auto& dst,const char* src){snprintf(dst,sizeof(dst),"%s",src?src:"");};
    copy(out->name,p?p->name:s.label);
    out->enabled=s.enabled.load();
    out->status=s.current.load();
    out->available=p!=nullptr;
    if(p) {
        copy(out->summary,p->summary);copy(out->trigger,p->trigger);
        copy(out->content,p->content);copy(out->limit,p->limit);
    }
    return 1;
}
int set(unsigned i,bool enabled) {
    std::lock_guard lock(settingsLock);
    if(i>=std::size(slots) || !slots[i].plugin) return 0;
    auto& s=slots[i];
    if(s.setting.empty()){
        s.enabled.store(enabled);
        return 1;
    }
    auto tmp=s.setting;
    tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId());
    std::ofstream file(tmp,std::ios::trunc);
    file<<(enabled?"1\n":"0\n");
    file.close();
    if(!file || !MoveFileExW(tmp.c_str(),s.setting.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileW(tmp.c_str());
        return -1;
    }
    s.enabled.store(enabled);
    return 1;
}
void update(uintptr_t receiver){
    auto& a=state.activeMission;
    const Mission current{a.program,a.owner,a.stage,receiver};
    for(auto& s:slots){
        const bool enabled=s.enabled.load();
        if(!s.plugin || (!enabled && !s.running))continue;
        auto result=s.plugin->tick(&current,enabled);
        // Optional v1 extension. All content and timing belong to the plugin.
        if(s.takeNotice)if(auto message=s.takeNotice();message && *message)say(message);
        s.current.store(result);
        s.running=result!=Status::Off;
    }
}
void draw(const void* frame,float left,float top) {
    std::lock_guard lock(settingsLock);
    for(auto& s:slots)if(s.draw && s.current.load()!=Status::Off)s.draw(frame,left,top);
}
void shutdown(){
    std::lock_guard lock(settingsLock);
    for(auto& s:slots){
        if(s.plugin)s.plugin->shutdown();
        s.takeNotice=nullptr;
        s.draw=nullptr;
        if(s.module)FreeLibrary(s.module);
        s.module=nullptr;s.plugin=nullptr;s.running=false;
    }
}
}
