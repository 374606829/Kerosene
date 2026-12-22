#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

// Acquire the actual workspace runtime for this call. A menu plug-in may also run without it.
class WorkspaceKeys {
    HMODULE module{};
    using Info=int(*)(const char*,int);
    Info info{};
public:
    WorkspaceKeys(){
        if(GetModuleHandleExW(0,L"UfeWorldModel.asi",&module))
            info=reinterpret_cast<Info>(GetProcAddress(module,"mod_key_info"));
    }
    ~WorkspaceKeys(){if(module)FreeLibrary(module);}
    WorkspaceKeys(const WorkspaceKeys&)=delete;
    WorkspaceKeys& operator=(const WorkspaceKeys&)=delete;
    void sample(int (*read)(uint32_t))const{
        if(module)if(auto fn=reinterpret_cast<void(*)(int(*)(uint32_t))>(GetProcAddress(module,"mod_key_update")))fn(read);
    }
    void sdkFocus(bool active)const{
        if(module)if(auto fn=reinterpret_cast<void(*)(int)>(GetProcAddress(module,"mod_sdk_menu_focus")))fn(active);
    }
    int state(const char* name,bool edge=true)const{return info?info(name,edge):-1;}
    template<class F> bool read(const char* name,F fallback,bool edge=true)const{
        int value=state(name,edge);return value>=0?value!=0:bool(fallback());
    }
    std::string label(const char* name,const char* fallback)const{
        char buffer[256]{};
        if(module)if(auto fn=reinterpret_cast<int(*)(const char*,char*,size_t)>(GetProcAddress(module,"mod_key_label")))
            if(fn(name,buffer,sizeof(buffer)))return buffer;
        return fallback;
    }
};
