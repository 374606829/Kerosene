#include "game.h"
#include "../../../character_attributes.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace game {
namespace {
using namespace trainer::character;
constexpr code_signature classifyTemperament{0x51CCC70,{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x48}};
constexpr code_signature sourceTemperament{0x51CCC82,{0x48,0x8B,0x05,0x1F,0xEB,0x77,0x05,0xBE,0x07,0,0,0}};
constexpr uintptr_t temperamentManager=0xA94B7A8;
constexpr code_signature serializeRelationship{0x2852F15,{0x48,0x8B,0x0D,0x8C,0x88,0x0F,0x08,0xC5,0xF8,0x10,0x81,0x7C}};
constexpr code_signature setRelationship{0x2851BD0,{0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xEC,0xD8,0,0,0}};
constexpr code_signature checkRelationshipMax{0x2851F50,{0x48,0x8B,0x05,0x51,0x98,0x0F,0x08,0x48,0x85,0xC0,0x74,0x0B}};
constexpr uint32_t relationshipScore=0x17C;
constexpr code_signature physiqueLookup{0x2B313B0,{0x56,0x57,0x53,0x48,0x8B,0x05,0x1E,0x3C,0x2F,0x07,0x48,0x85}};
constexpr uintptr_t physiqueTables=0x9E24FD8;

bool findTuning(uintptr_t& manager,uintptr_t& tuning) {
    return image_base && read(image_base+temperamentManager,&manager) && manager &&
           read(manager+0x140,&tuning) && tuning;
}

void readRatings(RatingChoices& result,uintptr_t tuning) {
    if(!signature_matches(classifyTemperament) || !signature_matches(sourceTemperament))return;
    static uintptr_t previousTuning{};
    static RatingChoices previous{};
    constexpr uint32_t all=(1u<<std::size(ratings))-1;
    if(tuning==previousTuning && previous.available==all){result=previous;return;}
    const auto classify=title_function<int(__fastcall*)(float)>(classifyTemperament.rva);
    // Sample the stock crime-score domain without writing either protagonist.
    // Each choice uses the middle of the interval reported by the engine.
    std::array<float,std::size(ratings)> lower{}, upper{};
    for(int unit=-400;unit<=0;++unit){
        const auto score=unit/4.f;
        const auto level=classify(score);
        for(size_t i=0;i<std::size(ratings);++i){
            if(ratings[i].level!=level)continue;
            if(!(result.available&(1u<<i)))lower[i]=score;
            upper[i]=score;
            result.available|=1u<<i;
        }
    }
    for(size_t i=0;i<std::size(ratings);++i){
        // A label with an explicit override and no base rank is independent
        // of the score used by the ordinary rating classifier.
        if(!ratings[i].level && ratings[i].condition)result.available|=1u<<i;
        else result.scores[i]=(lower[i]+upper[i])*0.5f;
    }
    previousTuning=tuning;
    previous=result;
}

bool readRelationship(uintptr_t manager,Relationship& state) {
    if(!signature_matches(serializeRelationship) || !signature_matches(setRelationship) ||
       !signature_matches(checkRelationshipMax))return false;
    uint8_t disabled{},locked{};
    // The stock setter clamps at min(script cap, 100). Read that ceiling
    // from the verified stock block so the UI follows its actual domain.
    constexpr uintptr_t clampInstruction=0x2851C12;
    uint8_t opcode{};
    if(!read(image_base+clampInstruction,&opcode) || opcode!=0xBF ||
       !read(image_base+clampInstruction+1,&state.ceiling) || state.ceiling<=0 || state.ceiling>10000 ||
       !read(manager+relationshipScore,&state.score) || !read(manager+0x188,&state.maximum) ||
       !read(manager+0x18C,&state.minimum) || !read(manager+0x190,&disabled) || !read(manager+0x191,&locked) ||
       disabled>1 || locked>1 ||
       state.score<0 || state.score>state.ceiling || state.minimum<0 || state.minimum>state.ceiling)return false;
    state.maximum=std::min(state.maximum,state.ceiling);
    if(state.maximum<state.minimum)return false;
    state.ready=true;
    state.disabled=disabled!=0;
    state.locked=locked!=0;
    return true;
}

bool replaceRelationshipScore(uintptr_t manager,int oldScore,int newScore) {
    __try {
        auto* address=reinterpret_cast<volatile LONG*>(manager+relationshipScore);
        return InterlockedCompareExchange(address,newScore,oldScore)==oldScore;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}

extern "C" __declspec(dllexport) int __cdecl trainer_read_character_rules(Rules* out) {
    if(!out)return 0;
    *out={};
    uintptr_t manager{},tuning{};
    if(!findTuning(manager,tuning))return 0;
    readRatings(out->profile,tuning);
    readRelationship(manager,out->relationship);
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl trainer_write_relationship_score(int score,int fullRange) {
    uintptr_t manager{},tuning{};
    Relationship before{},after{};
    if(!findTuning(manager,tuning) || !readRelationship(manager,before) || score<0 || score>before.ceiling)return 0;
    if(score==before.score)return 1;
    if(fullRange){
        if(!replaceRelationshipScore(manager,before.score,score))return 0;
    }else{
        if(before.locked || before.disabled || score<before.minimum || score>before.maximum)return 0;
        title_function<void(__fastcall*)(int,uint32_t)>(setRelationship.rva)(score,0);
    }
    uintptr_t current{};
    return read(image_base+temperamentManager,&current) && current==manager &&
           readRelationship(manager,after) && after.score==score;
}

extern "C" __declspec(dllexport) unsigned __cdecl trainer_list_physiques(uint32_t character,int* out,unsigned capacity) {
    if(!out || !capacity || !image_base || !signature_matches(physiqueLookup))return 0;
    uintptr_t tables{},groups{};
    uint32_t count{};
    if(!read(image_base+physiqueTables,&tables) || !tables || !read(tables+0x28,&count) ||
       !count || count>4096 || !read(tables+0x30,&groups) || !groups)return 0;
    for(uint32_t i=0;i<count;++i){
        const auto group=groups+0x710*i;
        std::array<uint8_t,16> control{};
        if(!read(group,&control))return 0;
        for(unsigned j=0;j<control.size();++j){
            if(control[j]&0x80)continue;
            const auto row=group+0x10+j*0x70;
            uint32_t name{},num{};
            uintptr_t entries{};
            if(!read(row,&name) || name!=character)continue;
            if(!read(row+0x4C,&num) || !num || num>capacity || !read(row+0x50,&entries) || !entries)return 0;
            for(uint32_t k=0;k<num;++k){
                if(!read(entries+0x18*k,&out[k]))return 0;
            }
            return num;
        }
    }
    return 0;
}
}
