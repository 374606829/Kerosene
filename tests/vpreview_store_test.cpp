#include "../src/vpreview_store.h"

#include <cstdio>
#include <map>
int main() {
    int failures = 0;
    auto check = [&](const char* name, const std::wstring& actual, const std::wstring& expected) {
        if (actual != expected) {
            std::printf("%s: got \"%ls\", expected \"%ls\"\n", name, actual.c_str(), expected.c_str());
            ++failures;
        }
    };
    // GTA VI 1.0.2.1 as it is on disk: the game's own store and a patch layer in two packs (#308)
    const std::wstring own = L"G:\\Game\\data\\ttdb\\ui\\ttdb_ui.ttpf";
    const std::map<std::wstring, long long> files = {
        {own, 845115648},
        {L"G:\\Game\\pack\\core_restofworld\\data\\ttdb\\ui\\ttdb_ui.ttpf", 4729600},
        {L"G:\\Game\\pack\\core_restofworld001\\data\\ttdb\\ui\\ttdb_ui.ttpf", 38656},
        {L"E:\\Empty\\data\\ttdb\\ui\\ttdb_ui.ttpf", 0},
    };
    auto sizeOf = [&](const std::wstring& p) -> long long {
        const auto it = files.find(p);
        return it == files.end() ? -1 : it->second;
    };
    auto under = [&](const wchar_t* dir) { return vpreview::largestStoreUnder(dir, sizeOf); };

    check("the game's folder", under(L"G:\\Game"), own);
    check("a pack's folder", under(L"G:\\Game\\pack\\core_restofworld"), own);
    check("the other pack's folder", under(L"G:\\Game\\pack\\core_restofworld001"), own);
    check("a folder inside the game's", under(L"G:\\Game\\data\\ttdb\\ui"), own);
    check("a trailing separator and quote", under(L"G:\\Game\\pack\\core_restofworld\\\""), own);
    check("more than 4 folders above", under(L"G:\\Game\\a\\b\\c\\d\\e"), L"");
    check("no store", under(L"C:\\Other\\Folder"), L"");
    check("an empty store is still a store", under(L"E:\\Empty"), L"E:\\Empty\\data\\ttdb\\ui\\ttdb_ui.ttpf");
    check("nothing asked", under(L""), L"");
    return failures ? 1 : 0;
}
