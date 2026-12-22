#pragma once
#include <cstddef>
#include <cstdint>

namespace leonida {
enum class Section : uint32_t { Home, Player, VehicleTravel, BuckMe, MissionSelection, Plugins };
enum class Command : uint32_t { Open, Select, Back, Search, Previous, Next, SetAmount };
enum class RowKind : uint32_t { Info, Action, Search, Amount };
enum FrameFlags : unsigned { MenuOpen = 1, LocalPage = 2, CleanMode = 4 };
constexpr unsigned rowsPerPage = 64;
constexpr unsigned textCapacity = 513;

struct Row {
    RowKind kind{};
    char label[224]{};
    char value[textCapacity]{};
};
struct Page {
    uint64_t revision{}, navigation{}, closeRequest{}, noticeRevision{};
    uint32_t count{}, index{}, pages{};
    bool canBack{}, ready{};
    char title[224]{}, notice[224]{};
    Row rows[rowsPerPage]{};
};
struct Input {
    uint64_t revision{};
    Command command{};
    uint32_t item{};
    char text[textCapacity]{};
};
constexpr unsigned abi = 1;
using ReadPage = int (__cdecl*)(unsigned abi, unsigned flags, Page*, std::size_t);
using Submit = int (__cdecl*)(unsigned abi, const Input*, std::size_t);

// Implemented on the Kerosene UI fiber. Game operations stay on the local host.
void addLinks(int home, int player, int travel);
void setBankMenu(int cashMenu);
void tick();
bool back();
}
