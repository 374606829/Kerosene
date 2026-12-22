// ePedScriptConfigFlags, Scarlett 1794606036, enum at 0x061F04A0.
// Store only flags we have actually changed. A mission may have set the
// same value first, or taken it back before our option was turned off.
namespace pedFlags {
constexpr int disableMelee=25,disableMeleeHitReactions=26,canAttackFriendly=33;
constexpr int disableGrappleByPlayer=131,forceMeleeDamage=145;
constexpr int blockWeaponSwitching=197,allowPlayerLockOnIfFriendly=219;
constexpr int disablePlayerLockon=724,blockWeaponFire=737;
struct Override {
    bool original{},changed{};
    bool set(Ref ped,int index,bool value){
        const bool current=n::GET_PED_CONFIG_FLAG(ped,index);
        if(current==value)return true;
        if(!changed)original=current;
        n::SET_PED_CONFIG_FLAG(ped,index,value);
        const bool applied=n::GET_PED_CONFIG_FLAG(ped,index);
        changed=applied!=original;
        return applied==value;
    }
    void restore(Ref ped,int index){
        if(changed && n::GET_PED_CONFIG_FLAG(ped,index)!=original)
            n::SET_PED_CONFIG_FLAG(ped,index,original);
        changed=false;
    }
};
bool available(){
    return shvi::native_exists("GET_PED_CONFIG_FLAG") && shvi::native_exists("SET_PED_CONFIG_FLAG");
}
}
