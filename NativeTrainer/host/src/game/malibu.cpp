#include "game.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

namespace game {
namespace {
// The game assigns the lever's UI handle when the stock intro animation finishes loading.
struct InteractionCall {
    const uint64_t* args;
    uint64_t* result;
    uint32_t argc, retc;
};
using Handler=void(__fastcall*)(InteractionCall*);
Handler addOption{},onTriggered{},removeOption{};
std::atomic<int> candidate{-1},lever{-1};
HANDLE keys=INVALID_HANDLE_VALUE;
std::string interactKey,focusKey;

// VIctory polls this stream for its local pad. It does not send desktop keyboard input.
std::string padBinding(const std::string& button,const char* fallback) {
    wchar_t path[32768]{},mnk[8]{};
    if(!GetEnvironmentVariableW(L"VICTORY_MNK",mnk,8) || wcscmp(mnk,L"1"))return fallback;
    if(!GetEnvironmentVariableW(L"VICTORY_MNK_BINDINGS",path,32768))return {};
    std::ifstream input{std::filesystem::path(path)};
    std::string line;
    while(std::getline(input,line)){
        auto comment=line.find_first_of("#;");
        if(comment!=std::string::npos)line.resize(comment);
        line.erase(std::remove_if(line.begin(),line.end(),[](unsigned char c){return c==' '||c=='\t'||c=='\r';}),line.end());
        if(line.rfind(button+"=",0)!=0)continue;
        for(size_t at=button.size()+1;at<line.size();){
            auto end=line.find(',',at);auto key=line.substr(at,end-at);
            if(key.size()==1 && ((key[0]>='A'&&key[0]<='Z')||(key[0]>='0'&&key[0]<='9')))return key;
            for(auto known:{"Enter","Tab","Up","Down","Left","Right","Esc","Back"})if(key==known)return key;
            if(end==std::string::npos)break;
            at=end+1;
        }
        break;
    }
    return {};
}
constexpr std::array<uint8_t,12> handlerStart{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0x00,0x48,0x89};
constexpr code_signature add{0x044FBFC0,handlerStart},subscribe{0x04504EA0,handlerStart};
void __fastcall added(InteractionCall* call) {
    bool pull=call && call->argc==2 && call->retc==1 && call->args && call->result &&
            static_cast<uint32_t>(call->args[1])==0x86466347;
    addOption(call);
    if(pull){candidate=static_cast<int>(*call->result);log("Malibu pull option added: %d",candidate.load());}
}
void __fastcall subscribed(InteractionCall* call) {
    bool pull=call && call->argc==2 && call->args && candidate.load()>=0 &&
            static_cast<int>(call->args[0])==candidate.load();
    uint64_t action=pull?call->args[1]:0;
    onTriggered(call);
    if(pull && action){lever=candidate.load();log("Malibu original pull callback registered: %d",lever.load());}
}
void __fastcall removed(InteractionCall* call) {
    if(call && call->argc==1 && call->args && candidate.load()>=0 && static_cast<int>(call->args[0])==candidate.load()){
        candidate=-1;lever=-1;log("Malibu pull option removed");
    }
    removeOption(call);
}
}
void open_malibu_input() {
    wchar_t file[32768]{},tmp[MAX_PATH]{};
    auto len=GetEnvironmentVariableW(L"VICTORY_KEYS_FILE",file,32768);
    if(len>=32768)return;
    const bool own=!len;
    if(own && (!GetTempPathW(MAX_PATH,tmp) || !GetTempFileNameW(tmp,L"VIF",0,file)))return;
    keys=CreateFileW(file,FILE_APPEND_DATA|(own?DELETE:0),FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                     nullptr,OPEN_EXISTING,own?(FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE):FILE_ATTRIBUTE_NORMAL,nullptr);
    if(keys==INVALID_HANDLE_VALUE){if(own)DeleteFileW(file);return;}
    if(own && !SetEnvironmentVariableW(L"VICTORY_KEYS_FILE",file)){CloseHandle(keys);keys=INVALID_HANDLE_VALUE;return;}
    interactKey=padBinding("Y","Y");
    focusKey=padBinding("LT","Z");
    if(focusKey.empty())focusKey="Z"; // VIctory's keyboard stand-in for the pad's left trigger.
}
extern "C" __declspec(dllexport) int __cdecl trainer_press_malibu_lever(int option,int focus) {
    if(option<0 || option!=lever.load() || keys==INVALID_HANDLE_VALUE || interactKey.empty())return 0;
    if(focus && focusKey.empty())return 0;
    const std::string pulse=focus?focusKey+" 3\n":interactKey+" 0.35\n";
    DWORD wrote{};
    return WriteFile(keys,pulse.data(),static_cast<DWORD>(pulse.size()),&wrote,nullptr) && wrote==pulse.size();
}
void bind_malibu() {
    constexpr code_signature remove{0x0450A950,handlerStart};
    if(!signature_matches(add) || !signature_matches(subscribe) || !signature_matches(remove))return;
    if(hook(remove.rva,reinterpret_cast<void*>(&removed),reinterpret_cast<void**>(&removeOption)) &&
       hook(subscribe.rva,reinterpret_cast<void*>(&subscribed),reinterpret_cast<void**>(&onTriggered)) &&
       hook(add.rva,reinterpret_cast<void*>(&added),reinterpret_cast<void**>(&addOption)))
        log("Malibu original pull observer ready");
}
extern "C" __declspec(dllexport) int __cdecl trainer_malibu_pull_option() {return lever.load();}
}
