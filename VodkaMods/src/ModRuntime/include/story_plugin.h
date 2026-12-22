#pragma once
#include <cstdint>
struct shvi_api;

// Same-process v1 contract. The descriptor is immutable for the module's
// lifetime. Only tick may use script natives or dereference a mission.
namespace story_plugin {
enum class Status : uint32_t {
    Off, Waiting, Armed, Handoff, Driving, PendingOff, Unsupported, Incomplete
};
struct Mission {
    uint32_t program, owner, stage;
    uintptr_t receiver; // borrowed for this callback only
};
struct Descriptor {
    const char *name, *summary, *trigger, *content, *limit;
    Status (__cdecl *tick)(const Mission*,int enabled);
    void (__cdecl *shutdown)();
};
using Open = const Descriptor* (__cdecl*)(const shvi_api*,uint32_t version);
struct Preview {
    char name[96],summary[192],trigger[192],content[192],limit[192];
    Status status;
    int enabled,available;
};
using Read = int (__cdecl*)(unsigned index,Preview*,uint32_t size);
using Set = int (__cdecl*)(unsigned index,int enabled);
}
