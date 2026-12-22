#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace trainer {
enum class FeatureGroup { Player, Weapons, Vehicle, Travel, Climate, World };
enum class Feature : unsigned {
    Vitals, MaxHealth, Wanted, WantedCap, PoliceIgnore, EveryoneIgnore, Stamina, Run, SuperJump, Launch,
    Loadout, ExplosiveShots, OneShot, AutoRepair, Wash, Tyres, Doors, Locks, Lights, Engine, Boost, Stop,
    CarJump, Upright, Power, Seatbelt, CarVisible, Detonate, NearestSeat, ToPartner, BringPartner,
    StepForward, StepUp, StepDown, Hour, PcClock, Speed, HoldWeather, Rain, Wind, Traffic, PedDensity,
    NoCops, NoTrains, NoBoats, Flee, Gravity, ClearArea, Explosion, Coords, Speedometer, ClearEffects,
    SkipTrack, StopShake, LogPosition, PlayerInvisible, NoRagdoll, CarProtection, Movement, EntityCounts,
    Regen, Focus, RefillFocus, NoReload, RefillAmmo, IncendiaryShots, ForceShots, TopSpeed, Grip, Count
};
constexpr std::size_t featureCount = static_cast<std::size_t>(Feature::Count);
// Preserve the v1 snapshot offsets for other installed modules.
constexpr auto originalFeatureCount=static_cast<std::size_t>(Feature::Regen);
// Action rows send zero from the menu. The keypad uses a smaller boost step.
constexpr int vehicleShortcut = 1;
constexpr float vehicleBoostStep(int source) {
    return source == vehicleShortcut ? 15.f / 3.6f : 15.f;
}
enum class FeatureMode { Action, Toggle, Setting, Preset };
struct Choice { const char* label; int value; };
struct FeatureRow {
    Feature id;
    FeatureGroup group;
    const char* label;
    FeatureMode mode = FeatureMode::Action;
    std::span<const Choice> choices{};
};
inline constexpr Choice healthChoices[]{{"100",100},{"200",200},{"500",500},{"1,000",1000},{"5,000",5000},{"10,000",10000}};
inline constexpr Choice stars[]{{"0 星",0},{"1 星",1},{"2 星",2},{"3 星",3},{"4 星",4},{"5 星",5},{"6 星",6}};
inline constexpr Choice caps[]{{"0 星",0},{"1 星",1},{"2 星",2},{"3 星",3},{"4 星",4},{"5 星",5},{"6 星",6}};
inline constexpr Choice rates[]{{"原版",0},{"1.25×",125},{"1.5×",150},{"2×",200},{"2.5×",250},{"3×",300}};
inline constexpr Choice powers[]{{"原版",0},{"2×",2},{"5×",5},{"10×",10},{"25×",25},{"50×",50}};
inline constexpr Choice loadouts[]{{"基础套装",0},{"枪手套装",1},{"重武器套装",2},{"潜行套装",3}};
inline constexpr Choice doors[]{{"全部打开",1},{"全部关闭",0}};
inline constexpr Choice locks[]{{"上锁",2},{"解锁",1}};
inline constexpr Choice lights[]{{"强制开启",3},{"自动",0}};
inline constexpr Choice hours[]{{"早晨 07:00",7},{"正午 12:00",12},{"傍晚 19:00",19},{"午夜 00:00",0}};
inline constexpr Choice speeds[]{{"原版",0},{"0.75×",75},{"0.5×",50},{"0.25×",25}};
inline constexpr Choice rain[]{{"无雨",0},{"25%",25},{"50%",50},{"100%",100}};
inline constexpr Choice wind[]{{"静风",0},{"3 m/s",3},{"8 m/s",8},{"12 m/s",12}};
inline constexpr Choice densities[]{{"原版",0},{"0%",-1},{"25%",25},{"50%",50},{"75%",75},{"150%",150},{"200%",200}};
inline constexpr Choice gravity[]{{"正常",0},{"低重力",1},{"极低重力",2},{"无重力",3}};
inline constexpr Choice movement[]{{"正常移动",0},{"固定当前位置",1},{"自由穿行（W/S、空格、Ctrl、Shift）",2}};
inline constexpr Choice topSpeeds[]{{"原版",0},{"+10%",10},{"+20%",20},{"+40%",40},{"+60%",60},{"+80%",80},{"+100%",100}};
inline constexpr Choice grips[]{{"原版",0},{"1.5×",150},{"2×",200},{"2.5×",250},{"3×",300},{"4×",400},{"5×",500}};
inline constexpr FeatureRow featureRows[]{
    {Feature::Regen,FeatureGroup::Player,"快速恢复生命",FeatureMode::Toggle},
    {Feature::Focus,FeatureGroup::Player,"无限专注",FeatureMode::Toggle},
    {Feature::RefillFocus,FeatureGroup::Player,"补满专注"},
    {Feature::NoReload,FeatureGroup::Weapons,"无需换弹",FeatureMode::Toggle},
    {Feature::RefillAmmo,FeatureGroup::Weapons,"补满当前武器弹药"},
    {Feature::IncendiaryShots,FeatureGroup::Weapons,"燃烧射击",FeatureMode::Toggle},
    {Feature::ForceShots,FeatureGroup::Weapons,"冲击射击",FeatureMode::Toggle},
    {Feature::Grip,FeatureGroup::Vehicle,"公路车辆抓地力",FeatureMode::Setting,grips},
    {Feature::TopSpeed,FeatureGroup::Vehicle,"最高车速提升",FeatureMode::Setting,topSpeeds},
    {Feature::Vitals,FeatureGroup::Player,"补满六项生理指标"},
    {Feature::MaxHealth,FeatureGroup::Player,"生命上限并回满",FeatureMode::Preset,healthChoices},
    {Feature::Wanted,FeatureGroup::Player,"设置当前通缉星级",FeatureMode::Preset,stars},
    {Feature::WantedCap,FeatureGroup::Player,"设置通缉星级上限",FeatureMode::Preset,caps},
    {Feature::PoliceIgnore,FeatureGroup::Player,"警察忽略玩家",FeatureMode::Toggle},
    {Feature::EveryoneIgnore,FeatureGroup::Player,"所有人忽略玩家",FeatureMode::Toggle},
    {Feature::Stamina,FeatureGroup::Player,"无限耐力",FeatureMode::Toggle},
    {Feature::Run,FeatureGroup::Player,"奔跑速度",FeatureMode::Setting,rates},
    {Feature::SuperJump,FeatureGroup::Player,"超级跳跃",FeatureMode::Toggle},
    {Feature::Launch,FeatureGroup::Player,"原地弹起"},
    {Feature::Loadout,FeatureGroup::Weapons,"发放原版武器套装",FeatureMode::Preset,loadouts},
    {Feature::ExplosiveShots,FeatureGroup::Weapons,"爆炸射击（瞄准目标）",FeatureMode::Toggle},
    {Feature::OneShot,FeatureGroup::Weapons,"一击击倒（瞄准人物）",FeatureMode::Toggle},
    {Feature::AutoRepair,FeatureGroup::Vehicle,"自动修复当前车辆",FeatureMode::Toggle},
    {Feature::Wash,FeatureGroup::Vehicle,"清洗车身"},
    {Feature::Tyres,FeatureGroup::Vehicle,"修复全部轮胎"},
    {Feature::Doors,FeatureGroup::Vehicle,"车门开合",FeatureMode::Preset,doors},
    {Feature::Locks,FeatureGroup::Vehicle,"门锁",FeatureMode::Preset,locks},
    {Feature::Lights,FeatureGroup::Vehicle,"车灯",FeatureMode::Preset,lights},
    {Feature::Engine,FeatureGroup::Vehicle,"启动引擎"},
    {Feature::Boost,FeatureGroup::Vehicle,"加速 15 m/s"},
    {Feature::Stop,FeatureGroup::Vehicle,"立即刹停"},
    {Feature::CarJump,FeatureGroup::Vehicle,"让车辆跃起"},
    {Feature::Upright,FeatureGroup::Vehicle,"翻正车辆"},
    {Feature::Power,FeatureGroup::Vehicle,"引擎动力倍率",FeatureMode::Setting,powers},
    {Feature::Seatbelt,FeatureGroup::Vehicle,"防止摔出车辆",FeatureMode::Toggle},
    {Feature::CarVisible,FeatureGroup::Vehicle,"当前车辆隐形",FeatureMode::Toggle},
    {Feature::Detonate,FeatureGroup::Vehicle,"引爆当前车辆"},
    {Feature::NearestSeat,FeatureGroup::Travel,"坐进附近车辆的驾驶位"},
    {Feature::ToPartner,FeatureGroup::Travel,"前往另一位主角身边"},
    {Feature::BringPartner,FeatureGroup::Travel,"将另一位主角带到身边"},
    {Feature::StepForward,FeatureGroup::Travel,"向前移动 5 米"},
    {Feature::StepUp,FeatureGroup::Travel,"向上移动 5 米"},
    {Feature::StepDown,FeatureGroup::Travel,"向下移动 5 米"},
    {Feature::Hour,FeatureGroup::Climate,"设为指定时刻",FeatureMode::Preset,hours},
    {Feature::PcClock,FeatureGroup::Climate,"跟随电脑本地时间",FeatureMode::Toggle},
    {Feature::Speed,FeatureGroup::Climate,"游戏速度",FeatureMode::Setting,speeds},
    {Feature::HoldWeather,FeatureGroup::Climate,"保持上次选择的天气",FeatureMode::Toggle},
    {Feature::Rain,FeatureGroup::Climate,"设置雨量",FeatureMode::Preset,rain},
    {Feature::Wind,FeatureGroup::Climate,"设置风速",FeatureMode::Preset,wind},
    {Feature::Traffic,FeatureGroup::World,"道路与停放车辆密度",FeatureMode::Setting,densities},
    {Feature::PedDensity,FeatureGroup::World,"行人与场景人物密度",FeatureMode::Setting,densities},
    {Feature::NoCops,FeatureGroup::World,"停止生成随机警察",FeatureMode::Toggle},
    {Feature::NoTrains,FeatureGroup::World,"停止生成随机列车",FeatureMode::Toggle},
    {Feature::NoBoats,FeatureGroup::World,"停止生成随机船只",FeatureMode::Toggle},
    {Feature::Flee,FeatureGroup::World,"让路人逃散",FeatureMode::Toggle},
    {Feature::Gravity,FeatureGroup::World,"重力",FeatureMode::Preset,gravity},
    {Feature::ClearArea,FeatureGroup::World,"清理周围 50 米"},
    {Feature::Explosion,FeatureGroup::World,"在前方 12 米引爆"},
    {Feature::Coords,FeatureGroup::World,"显示实时坐标",FeatureMode::Toggle},
    {Feature::Speedometer,FeatureGroup::World,"显示时速（km/h）",FeatureMode::Toggle},
    {Feature::ClearEffects,FeatureGroup::World,"清除画面滤镜"},
    {Feature::SkipTrack,FeatureGroup::World,"电台切换下一首"},
    {Feature::StopShake,FeatureGroup::World,"停止镜头震动"},
    {Feature::LogPosition,FeatureGroup::World,"记录当前坐标到日志"},
    {Feature::PlayerInvisible,FeatureGroup::Player,"玩家隐形",FeatureMode::Toggle},
    {Feature::NoRagdoll,FeatureGroup::Player,"防止玩家摔倒",FeatureMode::Toggle},
    {Feature::CarProtection,FeatureGroup::Vehicle,"保护车身与轮胎",FeatureMode::Toggle},
    {Feature::Movement,FeatureGroup::Travel,"固定位置与自由穿行",FeatureMode::Setting,movement},
    {Feature::EntityCounts,FeatureGroup::World,"统计已载入的人物、车辆与物体"}
};
constexpr const FeatureRow* findFeature(std::uint64_t key) {
    for (const auto& row : featureRows) if (static_cast<unsigned>(row.id) == key) return &row;
    return nullptr;
}
static_assert([] {
    if (std::size(featureRows) != featureCount) return false;
    for (unsigned i=0; i<featureCount; ++i) if (!findFeature(i)) return false;
    return true;
}());
}
