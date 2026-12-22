#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <new>

namespace trainer {
// The title reserves 17 bits for a pool index, but a city scene only
// touches a few hundred slots. Publish pages on the script thread, never
// allocate in AI/animation callbacks. Keep pages alive through hook removal.
class RiotSlots {
    static constexpr unsigned mask=0x1FFFF, width=1024;
    using Page=std::array<std::atomic_uint32_t,width>;
    std::array<std::unique_ptr<Page>,(mask+1)/width> owned{};
    std::array<std::atomic<Page*>,(mask+1)/width> pages{};
public:
    uint32_t load(uint32_t id) const {
        const auto index=id&mask;
        const auto* page=pages[index/width].load(std::memory_order_acquire);
        return page?(*page)[index%width].load(std::memory_order_acquire):0;
    }
    void store(uint32_t id,uint32_t value){
        const auto index=id&mask;
        auto& page=owned[index/width];
        if(!page){
            if(!value)return;
            page.reset(new(std::nothrow) Page{});
            if(!page)return;
            pages[index/width].store(page.get(),std::memory_order_release);
        }
        (*page)[index%width].store(value,std::memory_order_release);
    }
    void forget(uint32_t id){
        if(id && load(id)==id)store(id,0);
    }
};
}
