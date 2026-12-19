#include "drivetrain.h"
#include <string>
#include "drivetrain_tuning_logic.h"
#include "drivetrain_boost.h"
#include "drivetrain_probe.h"
namespace util { struct Ini; }
namespace drive {
template<class T, class... Fields> void restoreFields(T& current, Fields... fields) {
    const T defaults{};
    ((current.*fields = defaults.*fields), ...);
}
const Input* menuEngine();
std::string rpmPercentText(int percent);
void rpmControl(int page, const char* label, int* fixed, int lo, int hi, int step,
                int* percent, int pctLo, int pctHi, const char* description);
namespace tuning {
struct Pages {int burble, instruments, timer, results, turbo, fuel, engine, flames;};
Pages createPages();
void buildMenu(const Pages&,int automaticId,int manualId,util::Ini&);
void writeDefaults(util::Ini&);
void resetAutomatic();
void resetManual();
void resetAll();
bool readRatios();
}
struct Car {
    tuning::Ratios ratios;
    uintptr_t box = 0, engine = 0, control = 0;
    uint32_t ecs = 0;
    int first = 1, reverse = 0, count = 0;
    bool cvt = false;
    bool telemetryOnly() const { return cvt || count == 1; }
    int stockLo = 0, stockHi = 0;
    float stockFinal = 1.f;
    uint64_t plate = 0;
    float factor = 1.f;
    bool touched = false, changedRatio = false, factorChanged = false, open = false, neutral = false;
};
bool inspectCar(const Vehicle&, Car&, Input&, const char*& why);
boost::Sample turboSignal(const Car&);
void sampleDashboard(uint32_t, probe::Packet&, Ms&, bool&);
probe::Direct engineProbe(const Car&);
bool apply(Car&, const Command&, float multiplier);
void release(Car&);
void soundTick(uint32_t seated, bool fullTurbo = false, bool keepLift = false);
const char* turboState();
void effects(const Car&, float throttle, float smoke, float pitch = -1.f);
bool sound(const Car&, bool, tuning::Note note = {});
const char* soundState();
bool emitterReady();
unsigned liftGap();
void shutdownSound();
