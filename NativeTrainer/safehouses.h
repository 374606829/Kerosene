#pragma once
#include "event_catalog.h"
#include <span>

namespace trainer::homes {
// story000: a StoryHub contains the activities, a separate RealEstate record
// supplies the entrance, owner predicate and (for the tower) the actual XYZ.
template<uint32_t Site, uint32_t Type>
inline constexpr const Discovery* site = []() constexpr -> const Discovery* {
    for (const auto& row : catalogEvents)
        if (row.record.name == Site && row.type == Type) return &row.record;
    return nullptr;
}();
struct Home {
    const Discovery* hub;
    const Discovery* property;
    uint32_t chapter,door;
    float roomX, roomY, roomZ;
    struct Point {float x,y,z;};
    Point landing;
    // Door-side standing points from the two former-residence controllers.
    // Bayside's outside point is in a corridor on the same interior handle.
    struct Passage { Point outside; uint32_t outerKey,innerKey; };
    constexpr Passage passage() const {
        if(hub->name==0x4D939C16)return {{-5361.5967f,3484.7466f,66.83f},0,0x23337FB1};
        if(hub->name==0x1BCF77B3)return {{-477.38504f,1229.6913f,8.1f},0xEA5C7C26,0x709B882B};
        return {};
    }
    constexpr const Discovery& entrance() const {
        // The tower's hub uses a volume, with no position of its own.
        return (hub->x!=0.f || hub->y!=0.f) ? *hub : *property;
    }
    constexpr Point approach() const {
        // Both of the motel's front-door records put a ground-snapped
        // teleport on the awning. Use the controller's outdoor position.
        if(hub->name==0x4D939C16)return {-5354.833f,3470.9573f,66.74888f};
        // Bayside's StoryHub position is upstairs in the shared corridor.
        // Its real estate address is the street-side streaming point.
        const auto& p=hub->name==0x1BCF77B3 ? *property : entrance();
        return {p.x,p.y,p.z};
    }
    constexpr bool nearby(float x, float y, float z, bool staying) const {
        const float dx=x-property->x, dy=y-property->y, dz=z-property->z;
        const float radius=staying ? 114.f : 80.f;
        return dx*dx+dy*dy < radius*radius && dz > -30.f && z < roomZ+35.f;
    }
    constexpr bool isDestination(float x,float y,float z) const {
        const auto& e=entrance();
        return x==e.x && y==e.y && z==e.z;
    }
    constexpr bool canLaunch(float x,float y,float z) const {
        const float dx=x-property->x, dy=y-property->y, dz=z-property->z;
        const float rx=x-roomX, ry=y-roomY, rz=z-roomZ;
        return dx*dx+dy*dy+dz*dz < 45.f*45.f || rx*rx+ry*ry+rz*rz < 28.f*28.f;
    }
    constexpr bool atEntrance(float x,float y,float z) const {
        const auto& entry=entrance();
        const float dx=x-entry.x,dy=y-entry.y,dz=z-entry.z;
        const float rx=x-roomX,ry=y-roomY,rz=z-roomZ;
        return dx*dx+dy*dy+dz*dz < 18.f*18.f || rx*rx+ry*ry+rz*rz < 24.f*24.f;
    }
};
template<uint32_t Hub, uint32_t Property>
constexpr Home home(uint32_t chapter,uint32_t door,float x,float y,float z,Home::Point landing={}) {
    constexpr auto hub=site<Hub,0x81B1B9D0>, property=site<Property,0x8A6A62BF>;
    static_assert(hub && hub->program==0x074C5C69 && hub->entry && property &&
                  (property->x!=0.f || property->y!=0.f));
    if(!landing.z)landing={x,y,z};
    return {hub,property,chapter,door,x,y,z,landing};
}
// Room positions from storyhubs 02B716, 0060C1, 002E0E, 048894 and 0407DE.
// Each home's controller initializes f_14C with its own entrance door hash.
inline constexpr Home all[]{
    home<0x457990F4,0x4FDF20E8>(0x01612DBB,0xB8A3ED46,-2350.9036f,-5529.143f,6.998418f,
                                {-2350.0222f,-5532.4067f,7.04f}),
    home<0x4D939C16,0x25DAB739>(0x63F7F2EB,0xE8810083,-5366.919f,3481.2153f,66.74344f,
                                {-5365.4634f,3481.8308f,66.83f}),
    home<0x1BCF77B3,0x33D5374F>(0x35C1167E,0x179E0C5A,-470.0542f,1239.7958f,8.121206f,
                                {-473.14813f,1233.9324f,8.1f}),
    home<0x043D579A,0x23901020>(0x47B03A5C,0x4C5A9851,2004.5353f,1595.2241f,25.802958f),
    home<0xDA92912C,0xE8E19F36>(0x98175B29,0x739863F8,-1.173869f,-937.4289f,184.36024f)
};

// levels.rpf / f977e000: each property has its own Occupied variant.
// 982BFAAD selectors reference 0EB48027 property predicates. The motel
// switches to A69DE13A after MTL_CONT and AEF8AB2C after BIL_MOTEL.
inline constexpr uint32_t occupied=0x07ADD992;
struct Layer {
    uint32_t group, intact;
    constexpr bool needsRepair(uint32_t current) const {
        if (current==intact) return false;
        if (group==0xDFE7DAA1) {
            // Original, moving and furnished states already have an intact room.
            return current==0 || current==0xF7316F97 || current==0x9911915A ||
                   current==0xA5F77709 || current==0xBDF7667A;
        }
        if (group==0x8C271FBE && (current==0xFD64F0C5 || current==0xA50B2AAB))
            return false; // Keep a completed green or peach wall.
        if (group==0x20C86D9E) return current==0 || current==0x44E21C90;
        if (group==0x7E4C66DB) return current==0x5736EFFF;
        return true;
    }
};
inline constexpr Layer jason[]{
    {0xB4832A65,occupied},
    {0x09D226CE,0xE453D511}, // exterior, before the 305187F8 transition
    {0xDFE7DAA1,0x99E9F8D0}, // intact layout and prop groups, no linked story action
    {0xD81BAF44,0xB8F96923}, // ceiling damage off
    {0x8C271FBE,0x04E179AB}  // finished wall, no renovation props
};
// lo_int101_mot_1_gfe_bespoke. C246ECC5 returns the pillow and photo
// without enabling the chapter's bag. Leave an occupied room as found.
inline constexpr Layer motel[]{
    {0x1E021056,occupied},
    {0x20C86D9E,0xC246ECC5},
    {0x0834E70B,0x1D632BA1}, // remove blood and bandages
    {0x7E4C66DB,0x44E21C90}  // folded clothes in an otherwise empty wardrobe
};
inline constexpr Layer bayside[]{{0x9E253B82,occupied}};
inline constexpr Layer hotel[]{{0x309B8995,occupied}};
inline constexpr Layer tower[]{{0xB2F8B82B,occupied}};
constexpr std::span<const Layer> layers(const Home& home) {
    if (&home==&all[0]) return jason;
    if (&home==&all[1]) return motel;
    if (&home==&all[2]) return bayside;
    if (&home==&all[3]) return hotel;
    if (&home==&all[4]) return tower;
    return {};
}
static_assert(motel[1].needsRepair(0x44E21C90) && !motel[1].needsRepair(0xC4554E86));
static_assert([]{
    for(const auto& h:all){
        if(!h.door || layers(h).empty() || layers(h).front().intact!=occupied ||
           !h.atEntrance(h.roomX,h.roomY,h.roomZ) || !h.atEntrance(h.landing.x,h.landing.y,h.landing.z) ||
           !h.nearby(h.entrance().x,h.entrance().y,h.entrance().z,false) ||
           !h.atEntrance(h.approach().x,h.approach().y,h.approach().z) ||
           (h.entrance().x==0.f && h.entrance().y==0.f) ||
           !h.nearby(h.roomX,h.roomY,h.roomZ,false) || !h.canLaunch(h.roomX,h.roomY,h.roomZ) ||
           !h.canLaunch(h.property->x,h.property->y,h.property->z))return false;
    }
    return true;
}());
static_assert(!all[0].nearby(0,0,0,false));
static_assert(jason[2].needsRepair(0xF7316F97) && !jason[2].needsRepair(0xA6C519F2));
static_assert(!jason[4].needsRepair(0xFD64F0C5) && jason[4].needsRepair(0xE24EB8EF));
}
