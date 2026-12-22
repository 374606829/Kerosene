namespace combat {
// BehaviourFlags in build 1794606036, 062E7D10. The ordinal is not the
// position of a flag in a GTA V list. Several live beyond the first word.
struct Rule { unsigned index;bool value; };
constexpr Rule rules[]{
    {7,true},   // AlwaysFight
    {8,false},  // AlwaysFlee
    {15,false}, // CanBeOverwhelmed
    {16,true},  // CanCharge
    {17,true},  // CanChaseTargetOnFoot
    {23,true},  // CanFightArmedPedsWhenNotArmed
    {36,true},  // DisableAllRandomsFlee
    {43,true},  // DisableFleeFromCombat
    {76,false}, // MaintainMinDistanceToTarget
    {90,false}, // QuitWhenTargetFleesInteractionFight
    {141,true}, // DisableFleeFromMeleeArmedTargetIfNotMeleeArmed
    {161,false} // IntimidatedWhenDisarmed
};
static_assert(std::size(rules)<=32);
struct Behaviour {
    uint32_t changed{};
    bool apply(Ref ped){
        pedData::Flags current{},own{};
        if(!pedData::flags(ped,current))return false;
        const bool hasOwn=changed && pedData::flags(ped,own,true);
        for(unsigned i=0;i<std::size(rules);++i){
            const auto [index,value]=rules[i];
            if(current.get(index)==value || (hasOwn && (changed&(1u<<i)) && own.get(index)==value))continue;
            n::SET_PED_COMBAT_ATTRIBUTES(ped,index,value);
            changed|=1u<<i;
        }
        return true;
    }
    void restore(Ref ped){
        pedData::Flags current{};
        if(!changed || !pedData::flags(ped,current,true))return;
        for(unsigned i=0;i<std::size(rules);++i){
            const auto [index,value]=rules[i];
            if((changed&(1u<<i)) && current.get(index)==value)
                n::SET_PED_COMBAT_ATTRIBUTES(ped,index,!value);
        }
    }
};

// 0E8E47D1::016504 passes a zeroed 68-byte request with two full entity
// references. 037C0750 copies it synchronously. 044E1560 submits task 0x7A
// and returns 1 even if creation failed, so observe the actual target later.
struct MeleeRequest {
    Ref actor,target;
    unsigned char options[0x24]{};
};
static_assert(offsetof(MeleeRequest,target)==0x10 && offsetof(MeleeRequest,options)==0x20);
constexpr uint32_t chase=0x15,melee=0x7A,direct=0x9F;
bool isMelee(uint32_t task){return task==melee || task==direct;}
constexpr int chaseMs=15000;
bool meleeAvailable{},directAvailable{};
void initialize(uintptr_t base){
    constexpr unsigned char call[]{0x48,0x8b,0x08,0xe8,0x27,0x9f,1,0};
    constexpr unsigned char copy[]{0x8b,0x47,0x10,0x89,0x46,0x10,0x8b,0x47,0x14,0x89,0x46,0x14};
    constexpr unsigned char task[]{0x41,0xb8,0x7a,0,0,0};
    meleeAvailable=base && shvi::native_exists("TASK_MELEE") && pedData::targets &&
        relations::matches(base+0x44C7631,call) && relations::matches(base+0x37C07C2,copy) &&
        relations::matches(base+0x44E159E,task);
    constexpr unsigned char directCall[]{0x48,0x8b,0x08,0xe8,0x57,0x7e,1,0};
    constexpr unsigned char directCopy[]{0xe8,0x18,0x0c,0x2e,0xff};
    constexpr unsigned char directTask[]{0x41,0xb8,0x9f,0,0,0};
    directAvailable=meleeAvailable && shvi::native_exists("TASK_PUT_PED_DIRECTLY_INTO_MELEE") &&
        relations::matches(base+0x44C7DF1,directCall) && relations::matches(base+0x44DFC63,directCopy) &&
        relations::matches(base+0x44DFCA6,directTask);
    char line[96];
    snprintf(line,sizeof(line),"F5 riot: nearest, native melee=%d direct=%d",int(meleeAvailable),int(directAvailable));
    shvi::api()->log(line);
}
bool meleeTarget(Ref ped,Ref target){
    // 04BEB080 accepts both the attack (8B) and melee (89) tasks. The
    // general IS_PED_IN_MELEE_COMBAT predicate only looks for 89.
    return pedData::taskReady(ped) && same(n::GET_MELEE_TARGET_FOR_PED(ped),target);
}
bool onFoot(Ref ped){return !n::IS_PED_IN_ANY_VEHICLE(ped,true,true,true);}
bool emptyHanded(Ref ped){
    const auto held=worldDisarm::currentHand(ped,0);
    return held && (held==0x5595784Fu || held==n::_GET_DEFAULT_UNARMED_WEAPON_HASH(ped));
}
void startMelee(Ref ped,Ref target,uint32_t task){
    alignas(16) MeleeRequest request{ped,target};
    if(task==direct){
        // 48391B87::026443 and 044C7DF1 pass the same request pointer.
        // The generated int32 overload would truncate its upper 32 bits.
        shvi::invoke<void>(shvi::sdk::EngineHash("TASK_PUT_PED_DIRECTLY_INTO_MELEE"),shvi_p2u(&request));
    }else n::TASK_MELEE(shvi_p2u(&request));
}
}
