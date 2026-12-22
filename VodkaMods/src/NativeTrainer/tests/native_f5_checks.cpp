// Real SDK menu + production trainer DLL. F5 must never toggle the secondary SDK panel.
#include "../host/src/host.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
namespace host {
void enter_mod(void*){}
void leave_mod(){}
void log(victory_mod_log_level,const char*){}
}
namespace {
int key;
bool sdkDrawn;
int VICTORY_MOD_CALL pressed(uint32_t k){return key==int(k);}
void VICTORY_MOD_CALL draw(float,float,float,uint32_t,const char* s){
    if(!std::strcmp(s,"SDK-only row"))sdkDrawn=true;
}
void VICTORY_MOD_CALL measure(float,const char*,float* w,float* h){if(w)*w=16;if(h)*h=16;}
void VICTORY_MOD_CALL rect(float,float,float,float,uint32_t){}
bool checkKey(int vk,bool expect){
    key=vk;sdkDrawn=false;
    victory_mod_frame f{sizeof(f),1280,720,.016f,draw,measure,pressed,pressed,rect};
    menu::frame(&f);
    return sdkDrawn==expect && bool(menu::api()->is_open())==expect;
}
}
int main(int argc,char** argv){
    if(argc!=2)return 1;
    menu::set_current(&key,"Test");
    victory_menu_item row{sizeof(row),"SDK-only row"};
    if(!menu::api()->add_item(&row) || !checkKey(VK_F5,false))return 2;
    HMODULE mod=LoadLibraryA(argv[1]);
    if(!mod || !GetProcAddress(mod,"cheat_menu_captures_input") || !GetProcAddress(mod,"victory_mod_query"))return 3;
    if(GetProcAddress(mod,"leonida_menu_read") || GetProcAddress(mod,"leonida_menu_submit"))return 4;
    if(!checkKey(VK_F5,false) || !checkKey(VK_F12,true) || !checkKey(VK_F5,false))return 5;
    FreeLibrary(mod);
    if(!checkKey(VK_F5,false))return 6;
    std::puts("Native only. No secondary F5 handler or external menu takeover.");
}
