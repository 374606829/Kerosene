// Isolated story QA only. A marker requests a real increment to one statistic.
#include <windows.h>
#include <shvi/natives_full.hpp>
#include <filesystem>
#include <fstream>
#include <cstdio>

namespace {
std::filesystem::path marker;
uint64_t nextCheck{};
int previous=-1;
void sample(void*) {
    if(GetTickCount64()<nextCheck) return;
    nextCheck=GetTickCount64()+100;
    const uint32_t id[]{0x9752184e,0x4a7f0e41,0x5b5eeffe};
    int value{};
    namespace n=shvi::nativedb::all;
    if(!n::STAT_ID_GET_INT(reinterpret_cast<uintptr_t>(id),reinterpret_cast<uintptr_t>(&value))) return;
    if(value!=previous) {
        std::ofstream(marker.string()+".log",std::ios::app)<<"observed "<<value<<'\n';
        previous=value;
    }
    std::ifstream input(marker);
    std::string operation;
    if(!std::getline(input,operation)) return;
    input.close();
    std::error_code error;
    if(!std::filesystem::remove(marker,error)) return;
    if(operation=="add") {
        shvi::nativedb::STATS::_STAT_ID_INCREMENT_INT(reinterpret_cast<uintptr_t>(id),1);
        std::ofstream(marker.string()+".log",std::ios::app)<<"requested add 1 at "<<value<<'\n';
        return;
    }
    const auto accepted=n::STAT_ID_SET_INT(reinterpret_cast<uintptr_t>(id),value+1);
    std::ofstream(marker.string()+".log",std::ios::app)<<"requested "<<value+1<<" accepted "<<accepted<<'\n';
}
}
extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    wchar_t file[32768]{};
    const auto count=GetEnvironmentVariableW(L"TRAINER_QA_KILL_MARKER",file,32768);
    if(!count || count>=32768 || !shvi_api_compatible(api) || !SHVI_API_HAS(api,tick_register)
        || !api->tick_register || !api->game_build || api->game_build()!=1794606036u) return SHVI_E_NOT_READY;
    shvi::api()=api;
    marker=file;
    return api->tick_register(SHVI_THIS_MODULE,&sample,nullptr);
}
