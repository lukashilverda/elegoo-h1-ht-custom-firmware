#include "cycle.hpp"
#include "fan_warmup.hpp"
#include "heat_control.hpp"
#include "humidity_sensor.hpp"
#include "storage.hpp"
#include "service.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>

using namespace h1;
using namespace h1::cold;

namespace {
constexpr Inputs ready{true, 220, true, false, true, 0};
constexpr std::uint32_t erased = 0xffffffffu;
using namespace journalFlash;
std::array<std::uint32_t, 2 * pageWords> flash;
int writesBeforeFailure = -1;

void testPresets() {
    constexpr int expected[]{55, 65, 70, 70, 80, 80, 80, 80, 80, 80, 80, 45};
    static_assert(sizeof expected / sizeof expected[0] == presetCount);
    Cycle cycle;
    for (unsigned i = 0; i < presetCount; ++i) {
        cycle.selectProfile(i);
        assert(presets[cycle.settings.profile].celsius == expected[i]);
        assert(cycle.seconds() == 28800);
    }
    cycle.restoreDefaults();
    assert(cycle.settings.profile == 0 && cycle.settings.lidDetection && cycle.settings.rotation == Rotation::interval);
}

void testVentContactDuringDrying() {
    VentDrive vent;
    for (unsigned ms = 0; ms <= 1200; ++ms) vent.update(VentTarget::open, false, ms);
    assert(vent.reached());
    vent.update(VentTarget::open, true, 1300);
    vent.update(VentTarget::open, false, 1400);
    vent.update(VentTarget::open, true, 2399);
    assert(vent.reached() && !vent.fault());
    vent.update(VentTarget::open, true, 2400);
    assert(!vent.reached() && vent.fault());
}

void testManualFan() {
    Cycle cycle;
    assert(cycle.manualFanAvailable() && !cycle.outputs(0).fan);
    cycle.setManualFan(65, false);
    assert(cycle.outputs(0).manualDuty == 65 && cycle.outputs(0).fan && !cycle.outputs(0).motor);
    assert(!Cycle(cycle.snapshot()).outputs(0).fan);
    cycle.setManualFan(0, false);
    assert(!cycle.outputs(0).fan);

    cycle.setManualFan(65, false);
    auto open = ready;
    open.lidOpen = true;
    cycle.update(10, open);
    cycle.setManualFan(65, true);
    assert(!cycle.outputs(10).fan);
    cycle.update(100, ready);
    assert(!cycle.outputs(100).fan);

    cycle.setManualFan(65, false);
    assert(cycle.start(110, ready) == StartResult::started);
    cycle.setManualFan(65, false);
    assert(!cycle.manualFanAvailable() && !cycle.manualFanDuty() && cycle.outputs(110).fan);
    cycle.pause(120);
    assert(cycle.manualFanAvailable() && !cycle.outputs(120).fan);
    cycle.setManualFan(65, false);
    assert(cycle.outputs(120).fan && !cycle.outputs(120).motor);
    assert(cycle.start(130, ready) == StartResult::started && !cycle.manualFanDuty());
    cycle.pause(140);
    cycle.setManualFan(65, false);
    cycle.stop();
    assert(!cycle.outputs(140).fan);
}

void testContinuousRotation() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    cycle.settings.rotation = Rotation::continuous;
    cycle.settings.rotationSpeed = 75;
    cycle.settings.rotationRuns = 4;
    assert(journal.save(cycle.snapshot()));
    auto restored = journal.load();
    assert(restored.settings.rotation == Rotation::continuous && restored.settings.volume == 100);
    assert(restored.settings.rotationSpeed == 75 && restored.settings.rotationRuns == 4);
    assert(cycle.start(0, ready) == StartResult::started && !cycle.outputs(0).motor);
    for (auto now : {1u, 60000u, 299999u, 300000u}) {
        cycle.update(now, ready);
        assert(cycle.outputs(now).motor && cycle.outputs(now).motorSpeed == 75);
    }
    cycle.pause(300001);
    assert(!cycle.outputs(300001).motor);
    assert(cycle.start(300002, ready) == StartResult::started);
    cycle.update(300003, ready);
    assert(cycle.outputs(300003).motor);
    auto open = ready;
    open.lidOpen = true;
    cycle.update(300004, open);
    assert(!cycle.outputs(300004).motor);
    cycle.stop();
    cycle.settings.rotation = Rotation::off;
    cycle.start(300005, ready);
    cycle.update(300006, ready);
    assert(!cycle.outputs(300006).motor);
    cycle.stop();
    cycle.settings.rotation = Rotation::interval;
    assert(cycle.start(0, ready) == StartResult::started);
    for (auto now : {1u, 59999u, 60000u, 149999u, 150000u, 210000u, 300000u, 450000u, 600000u}) {
        cycle.update(now, ready);
        assert(cycle.outputs(now).motor == (now % 150000 < 60000));
        assert(cycle.outputs(now).motorSpeed == maxRotationSpeed);
    }
}

void testFastRotation() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    auto& settings = cycle.settings;
    settings.rotation = Rotation::continuous;
    settings.rotationSpeed = 125;
    assert(!settings.valid() && !journal.save(cycle.snapshot()));
    settings.setFastRotation(true);
    settings.precisionHeat = true;
    settings.rotationRuns = 5;
    for (unsigned speed = 50; speed <= 200; speed += 25) {
        settings.rotationSpeed = speed;
        assert(journal.save(cycle.snapshot()));
        auto saved = journal.load();
        assert(saved.settings.fastRotation && saved.settings.rotationSpeed == speed);
        assert(saved.settings.precisionHeat && saved.settings.rotationRuns == 5);
        Cycle restored(saved);
        assert(restored.start(0, ready) == StartResult::started);
        restored.update(1, ready);
        assert(restored.outputs(1).motor && restored.outputs(1).motorSpeed == speed);
    }
    settings.rotationSpeed = 225;
    assert(!settings.valid());
    settings.rotationSpeed = 200;
    settings.rotation = Rotation::interval;
    assert(cycle.outputs(0).motorSpeed == 100);
    settings.setFastRotation(false);
    assert(settings.rotationSpeed == 100 && journal.save(cycle.snapshot()));
    assert(!journal.load().settings.fastRotation);
}

// The theme is read back after a restart, alongside the option bits it shares a word with,
// through checkpoints and across the switch to the other flash page.
void testTheme() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    auto& settings = cycle.settings;
    assert(Journal().load().settings.theme == 0);
    settings.theme = themeCount;
    assert(!settings.valid() && !journal.save(cycle.snapshot()));
    settings.setFastRotation(true);
    settings.rotation = Rotation::continuous;
    settings.rotationSpeed = 200;
    settings.precisionHeat = true;
    for (unsigned i = 0; i < 40; ++i) {
        settings.theme = (i * 3 + 1) % themeCount; // 1, 0, 3, 2, ...: every theme, and every change.
        assert(journal.save(cycle.snapshot()));
        Journal boot;
        const auto saved = boot.load();
        assert(saved.settings.theme == settings.theme);
        assert(saved.settings.fastRotation && saved.settings.rotationSpeed == 200 && saved.settings.precisionHeat);
    }

    // A running cycle saves checkpoints only; the theme comes from the record they follow.
    settings.theme = 2;
    assert(journal.save(cycle.snapshot()));
    assert(cycle.start(0, ready) == StartResult::started);
    for (std::uint32_t now = 1000; now <= 600000; now += 1000) cycle.update(now, ready);
    for (unsigned i = 0; i < 20; ++i) {
        assert(journal.save(cycle.snapshot()));
        Journal boot;
        const auto saved = boot.load();
        assert(saved.seconds && saved.settings.theme == 2);
    }

    // Back to the default look.
    settings.theme = 0;
    assert(journal.save(cycle.snapshot()) && Journal().load().settings.theme == 0);
}
void testNonStop() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    cycle.selectCustom(55, 60, 20, 30);
    assert(cycle.settings.setPowerOnProfile(0));
    cycle.setNonStop(true);
    assert(!cycle.canStartOnPowerOn());
    auto warm = ready;
    warm.thermistorTenths = warm.chamberTenths = warm.filteredChamberTenths = 540;
    warm.humidityTenths = 180;
    warm.openAirPath = true;
    assert(cycle.start(0, warm) == StartResult::started);
    assert(journal.save(cycle.snapshot()));
    Cycle reboot(journal.load());
    assert(reboot.phase() == Phase::idle && !reboot.nonStop() && !reboot.canStartOnPowerOn());
    assert(reboot.start(1, warm, StartTrigger::powerOn) == StartResult::unavailable);

    // Both the humidity hold and the configured hour must pass without finishing.
    for (unsigned now = 0; now <= 3600000; now += 250) cycle.update(now, warm);
    assert(cycle.running() && cycle.elapsedSeconds() == 3600 && cycle.effectiveSeconds() == 3300);
    cycle.pause(3600000);
    cycle.setNonStop(false);
    assert(cycle.nonStop() && !cycle.outputs(3600000).motor);
    assert(cycle.start(3700000, warm) == StartResult::started);
    // Exercise elapsed time and interval rotation through the 32-bit tick rollover.
    constexpr unsigned hours = 51 * 24;
    std::uint32_t now = 3700000;
    for (unsigned hour = 1; hour <= hours; ++hour) {
        now += 3600000;
        cycle.update(now, warm);
        assert(cycle.running() && cycle.elapsedSeconds() == (hour + 1) * 3600);
        assert(cycle.outputs(now).motor && !cycle.outputs(now + 60000).motor);
    }
    auto lid = warm;
    lid.lidOpen = true;
    cycle.update(now + 10, lid);
    assert(cycle.waitingForLid() && !cycle.outputs(now + 10).motor);
    assert(cycle.start(now + 200, warm, StartTrigger::lidClosed) == StartResult::started);
    auto fault = warm;
    fault.chamberValid = false;
    cycle.update(now + 300, fault);
    assert(cycle.notice() == Notice::humidity && !cycle.running() && !cycle.outputs(now + 300).motor);
    cycle.acknowledge();
    assert(cycle.start(now + 400, warm) == StartResult::started && cycle.nonStop());
    cycle.stop();
    assert(!cycle.nonStop() && cycle.seconds() == 3600 && cycle.settings.humidityHoldMinutes() == 30);
    assert(journal.save(cycle.snapshot()) && Cycle(journal.load()).canStartOnPowerOn());
}

void testTiming() {
    Cycle cycle;
    assert(cycle.start(20, {}) == StartResult::waitingForSensors);
    assert(cycle.start(20, ready) == StartResult::started);
    assert(cycle.outputs(20).vents == VentTarget::closed && cycle.outputs(20).fan);
    assert(!cycle.outputs(20).motor);

    cycle.update(120, ready);
    assert(cycle.outputs(120).motor);
    cycle.update(60020, ready);
    assert(!cycle.outputs(60020).motor);
    cycle.update(300020, ready);
    assert(cycle.outputs(300020).motor);
    assert(cycle.seconds() == presetSeconds - 300);

    auto atTarget = ready;
    atTarget.filteredChamberTenths = 550;
    cycle.update(300120, atTarget);
    assert(cycle.outputs(300120).vents == VentTarget::open);
    cycle.update(300220, ready);
    assert(cycle.outputs(300220).vents == VentTarget::open);

    cycle.pause(300520);
    assert(!cycle.outputs(300520).fan && !cycle.outputs(300520).motor);
    assert(cycle.seconds() == presetSeconds - 300);
    cycle.update(305519, ready);
    assert(cycle.outputs(305519).vents == VentTarget::open);
    cycle.update(305520, ready);
    assert(cycle.outputs(305520).vents == VentTarget::closed);

    assert(cycle.start(310020, ready) == StartResult::started);
    cycle.update(310520, ready);
    assert(cycle.seconds() == presetSeconds - 301 && cycle.outputs(310520).motor);
    cycle.stop();
    assert(cycle.phase() == Phase::idle && cycle.seconds() == presetSeconds);
}

void testDryingAt85() {
    Cycle cycle;
    cycle.selectCustom(85, 120);
    auto sample = ready;
    sample.filteredChamberTenths = 503;
    sample.thermistorTenths = 800;
    constexpr std::uint32_t start = 0xfffff000u;
    assert(cycle.start(start, sample) == StartResult::started);

    sample.thermistorTenths = 810;
    cycle.update(start + 100, sample);
    sample.thermistorTenths = 809;
    cycle.update(start + 7900, sample);
    sample.thermistorTenths = 850;
    cycle.update(start + 8100, sample);
    cycle.update(start + 16099, sample);
    assert(cycle.outputs(start + 16099).vents == VentTarget::closed);
    cycle.update(start + 16100, sample);
    assert(cycle.outputs(start + 16100).vents == VentTarget::open);

    sample.thermistorTenths = 805;
    cycle.update(start + 3600001, sample);
    assert(cycle.running() && cycle.outputs(start + 3600001).vents == VentTarget::open);
    cycle.pause(start + 3600100);
    cycle.update(start + 3605100, sample);
    assert(cycle.outputs(start + 3605100).vents == VentTarget::closed);
    sample.thermistorTenths = 850;
    assert(cycle.start(start + 3606000, sample) == StartResult::started);
    assert(cycle.phase() == Phase::warmStart && cycle.outputs(start + 3606000).vents == VentTarget::open);
    sample.thermistorTenths = 840;
    cycle.update(start + 3607000, sample);
    assert(cycle.phase() == Phase::drying);
    sample.ventFaults = 1;
    cycle.update(start + 3607100, sample);
    assert(cycle.notice() == Notice::exhaust && cycle.outputs(start + 3607100).vents == VentTarget::closed);

    // Passing the vent threshold alone does not clear the one-hour heat timeout.
    Cycle stalled;
    stalled.selectCustom(85, 120);
    sample.ventFaults = 0;
    sample.thermistorTenths = 799;
    assert(stalled.start(0, sample) == StartResult::started);
    sample.filteredChamberTenths = 850;
    stalled.update(1, sample);
    assert(stalled.outputs(1).vents == VentTarget::open);
    stalled.update(3600001, sample);
    assert(stalled.notice() == Notice::heatTimeout);

    HeatControl heater;
    assert(heater.demand(0, 85, 70, 5039, true));
    assert(!heater.demand(1, 85, 70, 8500, true));
    assert(!heater.demand(2, 85, 70, 8301, true));
    assert(heater.demand(3, 85, 70, 8300, true));
}

void testWarmAndWrap() {
    constexpr std::uint32_t start = 0xfffffff0u;
    auto warm = ready;
    warm.filteredChamberTenths = 550;
    Cycle cycle;
    assert(cycle.start(start, warm) == StartResult::started);
    assert(cycle.phase() == Phase::warmStart && cycle.outputs(start).vents == VentTarget::open);
    cycle.update(start + 1000, warm);
    assert(cycle.outputs(start + 1000).fan && !cycle.outputs(start + 1000).motor);
    assert(cycle.seconds() == presetSeconds - 1);
    cycle.update(start + 1100, ready);
    assert(cycle.phase() == Phase::drying && cycle.outputs(start + 1100).motor);

    warm.thermistorTenths = 550;
    Cycle hotCycle;
    assert(hotCycle.start(0, warm) == StartResult::started);
    hotCycle.update(presetSeconds * 1000, warm);
    assert(hotCycle.phase() == Phase::finished && hotCycle.seconds() == 0);
    assert(!hotCycle.outputs(0).fan && hotCycle.outputs(0).vents == VentTarget::closed);
    hotCycle.acknowledge();
    assert(hotCycle.seconds() == presetSeconds);
}

void testInterlocks() {
    Cycle cycle;
    auto open = ready;
    open.lidOpen = true;
    assert(cycle.start(0, open) == StartResult::closeLid);
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.update(1000, open);
    assert(cycle.notice() == Notice::lid && cycle.phase() == Phase::paused);
    cycle.update(5000, ready);
    assert(cycle.seconds() == presetSeconds - 1 && cycle.phase() == Phase::paused);

    cycle.settings.lidDetection = false;
    assert(cycle.start(5000, open) == StartResult::started);
    cycle.update(6000, open);
    const auto outputs = cycle.outputs(6000);
    assert(cycle.seconds() == presetSeconds - 2 && outputs.fan && outputs.motor && !outputs.lidDetection);

    auto fault = ready;
    fault.ventFaults = 2;
    cycle.update(7000, fault);
    assert(cycle.phase() == Phase::paused && cycle.notice() == Notice::inlet &&
           !cycle.outputs(7000).motor && cycle.outputs(7000).vents == VentTarget::closed);
    cycle.acknowledge();
    assert(cycle.start(8000, ready) == StartResult::started);
    fault.ventFaults = 1;
    cycle.update(9000, fault);
    assert(cycle.notice() == Notice::exhaust);

    assert(cycle.start(10000, ready) == StartResult::started);
    auto noPulse = ready;
    noPulse.fanPulse = false;
    cycle.update(11499, noPulse);
    assert(cycle.running() && !cycle.outputs(11499).motor);
    cycle.update(11500, noPulse);
    assert(cycle.notice() == Notice::fan && cycle.phase() == Phase::paused);

    assert(cycle.start(12000, ready) == StartResult::started);
    fault = ready;
    fault.chamberValid = false;
    cycle.update(12001, fault);
    assert(cycle.notice() == Notice::humidity);

    assert(cycle.start(13000, ready) == StartResult::started);
    fault = ready;
    fault.thermistorValid = false;
    cycle.update(13001, fault);
    assert(cycle.notice() == Notice::thermistor);
}

void testPausedProgramEdits() {
    constexpr unsigned elapsed = 45 * 60;
    Cycle cycle;
    assert(cycle.saveProfile(0, {"Short PLA", 55, 30}));
    cycle.selectCustom(55, 120);
    assert(cycle.start(0, ready) == StartResult::started && !cycle.optionsEditable());
    cycle.update(elapsed * 1000, ready);
    cycle.selectProfile(firstSavedProfile);
    cycle.selectCustom(65, 90);
    assert(cycle.settings.custom() && cycle.settings.targetCelsius() == 55 && cycle.totalSeconds() == 120 * 60);

    cycle.pause(elapsed * 1000);
    assert(cycle.optionsEditable() && cycle.seconds() == 75 * 60);
    cycle.selectProfile(firstSavedProfile);
    assert(cycle.phase() == Phase::paused && cycle.seconds() == 0);
    cycle.setManualFan(40, false);
    assert(cycle.outputs(elapsed * 1000).fan && !cycle.outputs(elapsed * 1000).motor);
    auto expired = cycle;
    assert(expired.start(elapsed * 1000 + 100, {}) == StartResult::finished);
    assert(expired.phase() == Phase::finished && !expired.outputs(elapsed * 1000 + 100).fan);

    cycle.selectCustom(65, 90, 20, 30);
    assert(cycle.seconds() == 45 * 60 && cycle.settings.targetCelsius() == 65);
    flash.fill(erased);
    Journal journal;
    journal.load();
    assert(journal.save(cycle.snapshot()));
    const auto saved = journal.load();
    assert(saved.settings.targetCelsius() == 65 && saved.seconds == 45 * 60 && saved.powerOnBlocked);
    assert(cycle.start(elapsed * 1000 + 100, ready) == StartResult::started);
    assert(cycle.seconds() == 45 * 60 && !cycle.manualFanDuty() && !cycle.optionsEditable());

    Cycle warming;
    warming.selectCustom(55, 120, 20, 30);
    assert(warming.start(0, ready) == StartResult::started);
    auto warm = ready;
    warm.filteredChamberTenths = warm.chamberTenths = 550;
    warm.humidityTenths = 300;
    warm.openAirPath = true;
    for (unsigned now = 100; now <= 360000; now += 100) warming.update(now, warm);
    assert(warming.effectiveSeconds() > 0);
    warming.pause(360000);
    const auto remaining = warming.seconds();
    warming.selectCustom(65, 120, 20, 30);
    assert(warming.effectiveSeconds() == 0 && warming.seconds() == remaining);
}

void testAutomaticLidResume() {
    Cycle cycle;
    auto open = ready;
    open.lidOpen = true;
    assert(cycle.start(100, ready) == StartResult::started);
    cycle.update(2100, open);
    assert(cycle.waitingForLid() && !cycle.outputs(2100).fan && !cycle.outputs(2100).motor);
    assert(cycle.start(4000, open, StartTrigger::lidClosed) == StartResult::closeLid);
    auto unready = ready;
    unready.chamberValid = false;
    cycle.update(4500, unready);
    assert(cycle.start(4500, unready, StartTrigger::lidClosed) == StartResult::waitingForSensors);
    assert(cycle.start(5000, ready, StartTrigger::lidClosed) == StartResult::started);
    assert(cycle.seconds() == presetSeconds - 2);
    cycle.pause(6000);
    cycle.update(6500, open);
    assert(cycle.start(7000, ready, StartTrigger::lidClosed) == StartResult::unavailable);
    assert(cycle.seconds() == presetSeconds - 3);

    assert(cycle.start(8000, ready) == StartResult::started);
    cycle.update(9000, open);
    auto hot = ready;
    hot.overTemperature = true;
    cycle.update(10000, hot);
    assert(cycle.notice() == Notice::overTemperature && cycle.snapshot().powerOnBlocked);
    assert(cycle.start(11000, ready, StartTrigger::lidClosed) == StartResult::unavailable);
}

void testPowerOnPrograms() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle(journal.load());
    assert(!cycle.canStartOnPowerOn());
    assert(cycle.settings.setPowerOnProfile(powerOnLast) && !cycle.canStartOnPowerOn());
    assert(!cycle.settings.setPowerOnProfile(customProfile));
    assert(!cycle.settings.setPowerOnProfile(firstSavedProfile));
    assert(cycle.saveProfile(0, {"PETG-CF", 65, 120, 18, 30}));
    assert(cycle.start(100, ready) == StartResult::started);
    cycle.update(3100, ready);
    assert(journal.save(cycle.snapshot()));
    Cycle recovered(journal.load());
    assert(recovered.canStartOnPowerOn());
    assert(recovered.powerOnProgramProfile() == firstSavedProfile);
    auto open = ready;
    open.lidOpen = true;
    recovered.settings.lidDetection = false;
    assert(recovered.start(4000, open, StartTrigger::powerOn) == StartResult::closeLid);
    assert(recovered.start(4100, ready, StartTrigger::powerOn) == StartResult::started);
    assert(recovered.seconds() == 120 * 60 - 3);
    recovered.pause(5100);
    assert(journal.save(recovered.snapshot()));
    assert(!Cycle(journal.load()).canStartOnPowerOn());

    cycle.stop();
    cycle.deleteProfile(0);
    cycle.selectProfile(2);
    assert(journal.save(cycle.snapshot()));
    Cycle repeat(journal.load());
    assert(repeat.powerOnProgramProfile() == customProfile && repeat.settings.profile == 2);
    assert(repeat.start(6000, ready, StartTrigger::powerOn) == StartResult::started);
    assert(repeat.settings.custom() && repeat.settings.targetCelsius() == 65 && repeat.seconds() == 120 * 60 &&
           repeat.settings.humidityTarget() == 18 && repeat.settings.humidityHoldMinutes() == 30);
    assert(repeat.settings.setPowerOnProfile(1));
    assert(journal.save(repeat.snapshot()));
    Cycle fixed(journal.load());
    assert(fixed.powerOnProgramProfile() == 1 && fixed.settings.custom());
    assert(fixed.start(7000, ready, StartTrigger::powerOn) == StartResult::started);
    assert(fixed.settings.profile == 1 && fixed.seconds() == presetSeconds);
    fixed.thermostatFault(7100);
    fixed.stop();
    assert(journal.save(fixed.snapshot()) && !Cycle(journal.load()).canStartOnPowerOn());

    cycle.stop();
    assert(cycle.saveProfile(0, {"PLA", 55, 180}));
    assert(cycle.settings.setPowerOnProfile(firstSavedProfile));
    cycle.deleteProfile(0);
    assert(cycle.settings.powerOnProfile == powerOnOff && cycle.settings.valid());

    Cycle experimental;
    experimental.settings.setHighTemperature(true);
    assert(experimental.saveProfile(0, {"High temperature", 95, 120}));
    assert(experimental.settings.setPowerOnProfile(powerOnLast));
    assert(experimental.start(0, ready) == StartResult::started);
    experimental.stop();
    assert(journal.save(experimental.snapshot()));
    Cycle locked(journal.load());
    assert(locked.powerOnProgramProfile() == firstSavedProfile);
    assert(locked.start(0, ready, StartTrigger::powerOn) == StartResult::started);
    assert(locked.settings.profile == firstSavedProfile && locked.settings.targetCelsius() == 85);
}

void testPagePreparation() {
    using namespace journalFlash;
    flash.fill(erased);
    Journal busy;
    busy.load();
    // Force both pages to be used and test rollover with a full configuration write.
    for (unsigned i = 1; i <= 300; ++i) assert(busy.save({{}, i}));
    assert(busy.load().seconds == 300);
    Settings changed;
    changed.displayTimeout = 2;
    const auto baseline = flash;
    for (int cut : {0, 1, 19, 74, 76}) {
        flash = baseline;
        assert(busy.load().seconds == 300);
        writesBeforeFailure = cut;
        assert(!busy.save({changed, 301}));
        writesBeforeFailure = -1;
        assert(busy.load().seconds == 300);
    }
    assert(busy.save({changed, 301}));
    assert(busy.load().seconds == 301);
    assert(busy.load().settings.displayTimeout == 2);
    for (unsigned i = 302; i <= 500 && !busy.needsPreparation(); ++i) assert(busy.save({changed, i}));
    assert(busy.needsPreparation());
    assert(busy.prepareNextPage() && !busy.needsPreparation() && busy.canSaveWithoutErase());
}

void testCustom() {
    flash.fill(erased);
    Journal journal;
    assert(journal.load().seconds == 0);
    Cycle cycle;

    cycle.selectCustom(105, 720);
    assert(cycle.settings.profile == 0);
    cycle.selectCustom(65, 45);
    assert(!cycle.settings.custom());
    cycle.selectCustom(100, 720);
    assert(!cycle.settings.custom());
    cycle.settings.setHighTemperature(true);
    cycle.selectCustom(100, 720);
    assert(cycle.settings.custom() && cycle.settings.targetCelsius() == 100 && cycle.seconds() == 43200);
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.update(3000, ready);
    assert(cycle.seconds() == 43197);
    cycle.selectCustom(45, 30);
    assert(cycle.settings.durationSeconds() == 43200);
    assert(journal.save(cycle.snapshot()));

    Cycle recovered(journal.load());
    assert(recovered.phase() == Phase::recovery && recovered.seconds() == 43197);
    assert(!recovered.settings.highTemperature && recovered.settings.targetCelsius() == 85);
    assert(recovered.settings.customTemperature == 100 && recovered.settings.customMinutes == 720);
    auto hot = ready;
    hot.overTemperature = true;
    assert(recovered.start(0, hot) == StartResult::tooHot);
    recovered.stop();
    recovered.selectProfile(0);
    assert(recovered.seconds() == presetSeconds && recovered.settings.customMinutes == 720);
    recovered.selectCustom(45, 30);
    assert(recovered.start(100, ready) == StartResult::started);
    recovered.update(1800100, ready);
    assert(recovered.phase() == Phase::finished);
    recovered.restoreDefaults();
    assert(recovered.settings.customTemperature == customTemperatureDefault &&
           recovered.settings.customMinutes == customTimeDefaultMinutes);
}

void testExtendedCustomStorage() {
    flash.fill(erased);
    // A Beta 0.9 record for a Custom cycle at 85 °C with 43,197 seconds left.
    flash[0] = 0x48435431;
    flash[1] = 41;
    flash[2] = 0xd8a8bdec;
    flash[3] = 0x3ce259d0;
    Journal journal;
    auto saved = journal.load();
    assert(saved.settings.targetCelsius() == 85 && saved.seconds == 43197 && saved.settings.customMinutes == 720);

    saved.settings.customTemperature = 95;
    saved.settings.customMinutes = 450;
    saved.seconds = 26000;
    saved.totalSeconds = 27000;
    assert(saved.settings.targetCelsius() == 85);
    saved.settings.setHighTemperature(true);
    assert(journal.save(saved));
    saved.settings.customMinutes = 480;
    saved.settings.lastProgram = saved.settings.program();
    saved.totalSeconds = 28800;
    saved.effectiveSeconds = 120;
    assert(journal.save(saved));
    Journal reloaded;
    const auto restored = reloaded.load();
    assert(restored.settings.targetCelsius() == 85 && restored.settings.customMinutes == 480);
    assert(!restored.settings.highTemperature && restored.settings.customTemperature == 95);
    assert(restored.seconds == 26000 && restored.effectiveSeconds == 0);

    auto appendCrc = [](std::uint32_t crc, std::uint32_t word) {
        crc ^= word;
        for (unsigned i = 0; i < 32; ++i) crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
        return crc;
    };

    flash.fill(erased);
    Journal oldConfig;
    saved.settings.lastProgram = {};
    assert(oldConfig.save(saved));
    assert(!(flash[5] & (1u << 11)));
    // Emulate an older full configuration with the unlock bit set and no last program.
    flash[0] = 0x48435433;
    flash[5] |= 1u << 11;
    auto crc = erased;
    for (unsigned i = 1; i <= 3; ++i) crc = appendCrc(crc, flash[i]);
    for (unsigned i = 5; i < 5 + 2 + savedProfileCount * 5 + FaultHistory::capacity; ++i) {
        crc = appendCrc(crc, flash[i]);
    }
    flash[4] = ~crc;
    const auto oldRestored = reloaded.load();
    assert(!oldRestored.settings.highTemperature && oldRestored.settings.targetCelsius() == 85);
    assert(oldRestored.settings.customTemperature == 95 && oldRestored.seconds == 26000);
    assert(oldRestored.effectiveSeconds == 0);

    flash.fill(erased);
    constexpr std::uint32_t legacyHigh = 0x090000ecu; // 100 °C, 30 min, idle
    flash[0] = 0x48435432;
    flash[1] = 1;
    flash[2] = legacyHigh;
    // CRC-32 over sequence, payload and extended signature.
    crc = erased;
    for (auto word : {flash[1], flash[2], flash[0]}) crc = appendCrc(crc, word);
    flash[3] = ~crc;
    const auto migrated = reloaded.load();
    assert(migrated.settings.custom() && migrated.settings.targetCelsius() == 85);
    assert(!migrated.settings.highTemperature && migrated.settings.customMinutes == 30);
}

void testLongProgram() {
    flash.fill(erased);
    Journal journal;
    journal.load();
    Cycle cycle;
    cycle.selectCustom(55, 96 * 60, 20, 95 * 60 + 30);
    assert(cycle.seconds() == 96 * 3600 && cycle.settings.custom());
    cycle.selectCustom(60, 96 * 60 + 30);
    assert(cycle.settings.targetCelsius() == 55 && cycle.seconds() == 96 * 3600);
    assert(!cycle.settings.precisionHeat);
    cycle.settings.precisionHeat = true;
    cycle.settings.rotation = Rotation::continuous;
    assert(cycle.saveProfile(0, {"Long print", 55, 96 * 60, 20, 95 * 60 + 30}));
    auto inputs = ready;
    inputs.thermistorTenths = 540;
    inputs.humidityTenths = 600;
    assert(cycle.start(0, inputs) == StartResult::started);
    assert(journal.save(cycle.snapshot()));
    unsigned preparations = 0;
    for (unsigned seconds = 30; seconds < 96 * 3600; seconds += 30) {
        cycle.update(seconds * 1000, inputs);
        assert(cycle.running() && cycle.outputs(seconds * 1000).motor);
        if (journal.needsPreparation()) {
            assert(journal.prepareNextPage());
            ++preparations;
        }
        assert(journal.canSaveWithoutErase() && journal.save(cycle.snapshot()));
        if (seconds % 3600 == 0 || seconds == 96 * 3600 - 30) {
            Journal reboot;
            auto restored = reboot.load();
            assert(restored.seconds == 96 * 3600 - seconds && restored.settings.precisionHeat);
            assert(restored.settings.customHumidityHoldMinutes == 5730);
            assert(restored.settings.filaments[0].minutes == 5760);
            assert(restored.settings.filaments[0].humidityHoldMinutes == 5730);
            assert(restored.settings.lastProgram.minutes == 5760 && restored.settings.lastProgram.humidityHoldMinutes == 5730);
        }
    }
    cycle.update(96 * 3600 * 1000, inputs);
    assert(preparations > 2 && cycle.phase() == Phase::finished);
}

void testPrecisionHeat() {
    HeatControl heater;
    // In a four-second window the warmer sensor sets the on-time.
    for (unsigned ms = 0; ms < 4000; ms += 100) {
        assert(heater.demand(ms, 55, 53.0f, 5300, true, true));
        assert(heater.demand(ms, 55, 54.0f, 5300, true, true) == (ms < 2000));
        assert(heater.demand(ms, 55, 50.0f, 5450, true, true) == (ms < 1000));
        assert(!heater.demand(ms, 55, 55.0f, 5350, true, true));
        assert(!heater.demand(ms, 55, 50.0f, 5700, true, true));
        assert(!heater.demand(ms, 55, 48.0f, 4900, false, true));
        assert(!heater.demand(ms, 55, 100.0f, 4900, true, true));
    }
}

void testFanWarmup() {
    FanWarmup fan;
    auto run = [&](unsigned first, unsigned last, unsigned pulseStep, bool airflow = true) {
        for (unsigned now = first; now <= last; now += 10) {
            fan.update(now, true, true, now % pulseStep == 0, airflow);
        }
    };
    run(0, 1240, 50);
    assert(fan.duty() == FanWarmup::normalDuty && fan.allowsHeat());
    run(1250, 1250, 50);
    assert(fan.duty() == FanWarmup::warmupDuty && !fan.allowsHeat());
    run(1260, 1750, 50);
    assert(fan.duty() == FanWarmup::warmupDuty && fan.allowsHeat());
    // Deteriorating feedback at the lower duty causes a return to the normal duty.
    run(1760, 2250, 140);
    assert(fan.duty() == FanWarmup::normalDuty && !fan.allowsHeat());
    run(2260, 2500, 50);
    assert(fan.duty() == FanWarmup::normalDuty && fan.allowsHeat());
    run(2510, 4000, 50);
    assert(fan.duty() == FanWarmup::normalDuty);

    fan.update(4001, false, false, false, false);
    run(4010, 5260, 50);
    assert(fan.duty() == FanWarmup::warmupDuty && !fan.allowsHeat());
    fan.update(5270, true, true, false, false);
    assert(fan.duty() == FanWarmup::normalDuty && !fan.allowsHeat());
}

class ChamberBus final : public h1::HumidityBus {
public:
    unsigned triggers = 0;
    unsigned checks = 0;
    unsigned setups = 0;
    bool connected = true;
    std::uint8_t status = 0x18;
    std::array<std::uint8_t, 7> frame{0x18, 0x80, 0, 6, 0, 0, 0x23};

    bool write(std::uint8_t address, const std::uint8_t* data, std::size_t size) override {
        assert(address == h1::humiditySensorAddress && size == h1::humidityMeasure.size());
        if (std::equal(h1::humidityInitialize.begin(), h1::humidityInitialize.end(), data)) {
            ++setups;
            return connected;
        }
        assert(std::equal(h1::humidityMeasure.begin(), h1::humidityMeasure.end(), data));
        ++triggers;
        return connected;
    }

    bool read(std::uint8_t address, std::uint8_t* data, std::size_t size) override {
        assert(address == h1::humiditySensorAddress);
        if (size == 1) {
            ++checks;
            *data = status;
        } else {
            assert(size == frame.size());
            std::copy(frame.begin(), frame.end(), data);
        }
        return connected;
    }
};

void testChamberCadence() {
    using h1::HumidityPollResult;
    ChamberBus bus;
    h1::HumiditySensor sensor(bus, 0);
    h1::ChamberReading reading{};
    assert(sensor.poll(40, reading) == HumidityPollResult::waiting && bus.triggers == 1);
    assert(sensor.poll(119, reading) == HumidityPollResult::waiting);
    assert(sensor.poll(120, reading) == HumidityPollResult::sample);
    assert(reading.status == h1::HumidityStatus::ready && reading.temperatureCelsius == 25.0f);
    assert(sensor.poll(239, reading) == HumidityPollResult::waiting && bus.triggers == 1);
    assert(sensor.poll(240, reading) == HumidityPollResult::waiting && bus.triggers == 2);
    assert(sensor.poll(319, reading) == HumidityPollResult::waiting);
    assert(sensor.poll(320, reading) == HumidityPollResult::sample);
    assert(bus.checks == 1 && bus.setups == 0);
}

void testChamberRecovery() {
    using h1::HumidityPollResult;
    using h1::HumidityStatus;
    ChamberBus bus;
    h1::HumiditySensor sensor(bus, 0);
    h1::ChamberReading reading{};
    const auto poll = [&](unsigned now) { return sensor.poll(now, reading); };
    assert(poll(40) == HumidityPollResult::waiting);
    assert(poll(120) == HumidityPollResult::sample && reading.status == HumidityStatus::ready);
    assert(poll(240) == HumidityPollResult::waiting);
    bus.connected = false;
    assert(poll(320) == HumidityPollResult::busError);
    assert(poll(439) == HumidityPollResult::waiting && bus.checks == 1);
    assert(poll(440) == HumidityPollResult::busError && bus.checks == 2);
    bus.connected = true;
    bus.status = 0;
    assert(poll(560) == HumidityPollResult::waiting && bus.checks == 3 && bus.setups == 1);
    assert(poll(569) == HumidityPollResult::waiting && bus.triggers == 2);
    bus.status = 0x18;
    assert(poll(570) == HumidityPollResult::waiting && bus.triggers == 3);
    assert(poll(650) == HumidityPollResult::sample && reading.status == HumidityStatus::ready);

    // A failed trigger requires a status check, but a healthy sensor needs no setup.
    bus.connected = false;
    assert(poll(770) == HumidityPollResult::busError);
    bus.connected = true;
    assert(poll(890) == HumidityPollResult::waiting && bus.checks == 4 && bus.setups == 1);
    bus.frame.back() ^= 1;
    assert(poll(970) == HumidityPollResult::sample && reading.status == HumidityStatus::badChecksum);
    assert(poll(1090) == HumidityPollResult::waiting && bus.checks == 5);
    bus.frame = {0x10, 0x80, 0, 6, 0, 0, 0xf9}; // Valid CRC, calibration lost.
    assert(poll(1170) == HumidityPollResult::sample && reading.status == HumidityStatus::uncalibrated);
    bus.status = 0x10;
    assert(poll(1290) == HumidityPollResult::waiting && bus.checks == 6 && bus.setups == 2);
}

void testHeat() {
    HeatControl regulator;
    assert(!regulator.demand(0, 55, 22.0f, 2200, false));
    assert(regulator.demand(0, 55, 22.0f, 2200, true));
    assert(!regulator.demand(1000, 55, 51.0f, 2200, true));
    assert(!regulator.demand(8999, 55, 52.0f, 2200, true));
    assert(regulator.demand(9000, 55, 52.0f, 2200, true));
    assert(!regulator.demand(10000, 55, 55.0f, 2200, true));
    assert(!regulator.demand(11000, 55, 54.0f, 2200, true));
    assert(regulator.demand(12000, 55, 53.0f, 2200, true));
    assert(!regulator.demand(13000, 55, 100.0f, 2200, true));
    assert(!regulator.demand(13001, 55, 25.0f, 2200, false));
    assert(regulator.demand(13002, 100, 90.0f, 2200, true));
    assert(!regulator.demand(13003, 100, 100.0f, 2200, true));
    HeatControl targetChange;
    assert(!targetChange.demand(0, 55, 50.0f, 5500, true));
    assert(targetChange.demand(1, 85, 70.0f, 5500, true));

    Cycle cycle;
    auto hot = ready;
    hot.overTemperature = true;
    assert(cycle.start(0, hot) == StartResult::tooHot);
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.update(3599999, ready);
    assert(cycle.running());
    cycle.update(3600000, ready);
    assert(cycle.notice() == Notice::heatTimeout && cycle.phase() == Phase::paused);
    auto formerlyHot = ready;
    formerlyHot.thermistorTenths = 550;
    assert(cycle.start(3600500, formerlyHot) == StartResult::started);
    cycle.update(3600501, hot);
    assert(cycle.notice() == Notice::overTemperature && !cycle.outputs(3600501).fan);
    cycle.stop();
    assert(cycle.start(0, formerlyHot) == StartResult::started);
    cycle.update(200, formerlyHot);
    cycle.update(3600200, ready);
    assert(cycle.notice() == Notice::heatTimeout);
    cycle.stop();
    auto warmRoom = ready;
    warmRoom.chamberTenths = warmRoom.filteredChamberTenths = 550;
    warmRoom.humidityTenths = 200;
    assert(cycle.start(0, warmRoom) == StartResult::started);
    cycle.update(3600200, warmRoom);
    assert(cycle.running() && cycle.notice() == Notice::none);
    cycle.stop();
    cycle.selectCustom(55, 30);
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.update(1800000, hot);
    assert(cycle.notice() == Notice::overTemperature && cycle.seconds() == 1);
}

void testExperimentalTemperatureLimit() {
    Cycle cycle;
    cycle.settings.setHighTemperature(true);
    cycle.selectCustom(100, 30);
    auto hot = ready;
    hot.overTemperature = true;
    hot.thermistorTenths = 1010;

    assert(cycle.start(0, hot) == StartResult::tooHot);
    assert(cycle.start(1000, ready) == StartResult::started);
    cycle.update(2000, hot);
    assert(!cycle.running() && cycle.notice() == Notice::overTemperature);
    cycle.acknowledge();
    cycle.update(3000, hot);
    assert(cycle.notice() == Notice::none && cycle.start(3000, hot) == StartResult::tooHot);
    cycle.update(4000, ready);
    cycle.update(4100, hot);
    assert(cycle.notice() == Notice::overTemperature);
    cycle.acknowledge();
    assert(cycle.start(5000, ready) == StartResult::started);

    auto invalid = ready;
    invalid.chamberValid = false;
    cycle.update(6000, invalid);
    assert(cycle.phase() == Phase::paused && cycle.notice() == Notice::humidity);

    cycle.stop();
    cycle.settings.setHighTemperature(false);
    assert(cycle.start(7000, hot) == StartResult::tooHot);
}

void testRecoveryAndJournal() {
    flash.fill(erased);
    Journal initial;
    assert(initial.load().seconds == 0);
    assert(initial.save({{11, true, Rotation::off, false, false}, 700}));

    Journal reloaded;
    auto saved = reloaded.load();
    assert(saved.settings.profile == 11 && saved.settings.fahrenheit && !saved.settings.soundMask);
    Cycle recovery(saved);
    assert(recovery.phase() == Phase::recovery && !recovery.outputs(0).fan);
    recovery.update(180000, ready);
    assert(recovery.seconds() == 700);
    assert(recovery.start(180000, ready) == StartResult::started);
    recovery.update(183000, ready);
    assert(recovery.seconds() == 697 && !recovery.outputs(183000).motor);

    // Cut power after every possible partial record, then retry in the same page.
    const auto baseline = flash;
    for (int n = 0; n < 4; ++n) {
        flash = baseline;
        Journal writer;
        writer.load();
        writesBeforeFailure = n;
        assert(!writer.save(recovery.snapshot()));
        writesBeforeFailure = -1;
        Journal afterCut;
        assert(afterCut.load().seconds == 700);
        assert(afterCut.save(recovery.snapshot()) && afterCut.load().seconds == 697);
    }

    for (unsigned i = 0; i < 2 * pageWords / 4; ++i) {
        assert(reloaded.save({{11, true, Rotation::off, false, false}, i + 1}));
    }
    Journal afterRoll;
    assert(afterRoll.load().seconds == 2 * pageWords / 4);
    recovery.restoreDefaults();
    assert(afterRoll.save(recovery.snapshot()));
    saved = afterRoll.load();
    assert(saved.seconds == 0 && saved.settings.profile == 0 && !saved.settings.fahrenheit &&
           saved.settings.lidDetection && saved.settings.soundMask == allSounds);
}
void testHumidityAndLegacyTiming() {
    flash.fill(erased);
    Journal exposureJournal;
    Cycle cycle;
    cycle.selectCustom(55, 120, 20, 30);
    auto in = ready;
    unsigned now = 0xffff0000u;
    assert(cycle.start(now, in) == StartResult::started);
    in.thermistorTenths = in.filteredChamberTenths = in.chamberTenths = 540;
    in.humidityTenths = 220;
    in.openAirPath = true;
    auto observe = [&](unsigned seconds) {
        for (unsigned i = 0; i < seconds * 4; ++i) {
            now += 250;
            cycle.update(now, in);
        }
    };
    observe(901);
    assert(cycle.running() && cycle.effectiveSeconds() == 600);
    assert(exposureJournal.save(cycle.snapshot()));
    observe(300);
    assert(exposureJournal.save(cycle.snapshot()));
    cycle = Cycle(exposureJournal.load());
    assert(cycle.effectiveSeconds() == 900 && cycle.settings.humidityHoldMinutes() == 30);
    assert(cycle.start(now, in) == StartResult::started);
    observe(1800);
    assert(cycle.running());
    observe(1);
    assert(cycle.phase() == Phase::finished && cycle.completion() == Completion::humidity);

    cycle.stop();
    cycle.selectCustom(55, 60, 20); // Early stop is off.
    assert(cycle.start(now, in) == StartResult::started);
    observe(3600);
    assert(cycle.completion() == Completion::humidityTimeLimit);

    cycle.stop();
    cycle.selectCustom(55, 60, 20, 30);
    assert(cycle.start(now, in) == StartResult::started);
    in.humidityTenths = 221;
    observe(3600);
    assert(cycle.completion() == Completion::humidityTimeLimit);
    in.humidityTenths = 220;

    cycle.stop();
    cycle.selectCustom(55, 360, 20, 120);
    assert(cycle.start(now, ready) == StartResult::started);
    in.chamberTenths = in.filteredChamberTenths = 350;
    in.openAirPath = false;
    observe(3600);
    in.humidityTenths = 190;
    observe(3600);
    assert(cycle.running());
    observe(1);
    assert(cycle.completion() == Completion::humidity && cycle.effectiveSeconds() == 0);

    cycle.stop();
    cycle.selectCustom(55, 360, 20, 30);
    assert(cycle.start(now, ready) == StartResult::started);
    observe(1700);
    in.humidityTenths = 221; // The first tenth of a point above the tolerance.
    observe(1);
    in.humidityTenths = 220;
    observe(1700);
    assert(cycle.running());
    in.humidityTenths = -1; // No usable humidity reading.
    observe(1);
    in.humidityTenths = 190;
    observe(1700);
    assert(cycle.running());
    cycle.settings.lidDetection = false;
    in.lidOpen = true;
    observe(1);
    in.lidOpen = false;
    observe(1700);
    assert(cycle.running());
    now += 5000;
    cycle.update(now, in);
    observe(1700);
    assert(cycle.running());
    cycle.pause(now);
    assert(cycle.start(now, in) == StartResult::started);
    observe(1800);
    assert(cycle.running());
    observe(1);
    assert(cycle.completion() == Completion::humidity);

    cycle.stop();
    cycle.selectCustom(55, 720);
    // Beta 0.14 could save a cycle extended beyond the currently selectable preset duration.
    const SavedCycle legacy{cycle.settings, 44500, 45000};
    Cycle recovered(legacy);
    assert(recovered.seconds() == 44500 && recovered.totalSeconds() == 45000);
    assert(recovered.start(0, ready) == StartResult::started);
    recovered.update(1000, ready);
    assert(recovered.seconds() == 44499);
    flash.fill(erased);
    Journal journal;
    assert(journal.save(recovered.snapshot()));
    const auto saved = journal.load();
    assert(saved.seconds == 44499 && saved.totalSeconds == 45000);
}

void testHumidityHoldMigration() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    cycle.selectCustom(60, 360, 25, 120);
    assert(cycle.saveProfile(0, {"PETG", 65, 360, 20, 120}));
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.update(1000, ready);
    assert(journal.save(cycle.snapshot()));

    // Both formats have the same payload. This header identifies the older time-at-temperature semantics.
    flash[0] = 0x48435434;
    const auto migrated = journal.load();
    assert(migrated.settings.customHumidity == 25 && migrated.settings.customHumidityHoldMinutes == 0);
    assert(migrated.settings.filament().humidity == 20 && migrated.settings.humidityHoldMinutes() == 0);
    assert(migrated.settings.lastProgram.humidity == 20 && migrated.settings.lastProgram.humidityHoldMinutes == 0);
    assert(migrated.seconds == 21599 && migrated.settings.durationSeconds() == 21600);

    assert(journal.save(cycle.snapshot()));
    const auto reloaded = journal.load();
    assert(reloaded.settings.customHumidityHoldMinutes == 120 && reloaded.settings.humidityHoldMinutes() == 120);
    assert(reloaded.settings.lastProgram.humidityHoldMinutes == 120 && reloaded.seconds == 21599);
}

void testSaveCurrentProfile() {
    flash.fill(erased);
    Journal journal;
    Cycle cycle;
    cycle.selectCustom(65, 360, 20, 180);
    const Filament unnamed{{}, cycle.settings.targetCelsius(), cycle.settings.durationSeconds() / 60,
                           cycle.settings.humidityTarget(), cycle.settings.humidityHoldMinutes()};
    assert(!cycle.saveProfile(0, unnamed) && cycle.settings.custom());
    auto named = unnamed;
    named.name[0] = 'A';
    assert(!cycle.saveProfile(savedProfileCount, named));
    assert(cycle.saveProfile(0, named) && cycle.settings.profile == firstSavedProfile);
    assert(journal.save(cycle.snapshot()));
    Cycle restored(journal.load());
    assert(restored.settings.profile == firstSavedProfile && restored.settings.filament().name[0] == 'A');
    assert(restored.settings.targetCelsius() == 65 && restored.settings.durationSeconds() == 21600 &&
           restored.settings.humidityTarget() == 20 && restored.settings.humidityHoldMinutes() == 180);
    assert(restored.start(0, ready) == StartResult::started);
    assert(!restored.saveProfile(1, named));
}

void testProfilesAndFaultHistory() {
    flash.fill(erased);
    Journal journal;
    journal.load();
    Cycle cycle;
    for (unsigned i = 0; i < savedProfileCount; ++i) {
        auto& profile = cycle.settings.filaments[i];
        std::snprintf(profile.name, sizeof profile.name, "Filament %u", i + 1);
        profile.temperature = 85;
        profile.minutes = 90 + i * 30;
        profile.humidity = i ? 20 + i : 0;
    }
    cycle.selectProfile(firstSavedProfile + 7);
    cycle.settings.setHighTemperature(true);
    cycle.settings.filaments[7].temperature = 95;
    cycle.settings.volume = 40;
    cycle.settings.soundMask = soundError;
    cycle.settings.displayTimeout = 4;
    FaultHistory faults;
    for (int i = 0; i < 34; ++i) faults.add(Notice::thermostat, 880 - i);
    assert(faults.size() == 30 && faults.heaterTenths(29) == 876);
    assert(journal.save(cycle.snapshot(), faults));
    const auto saved = journal.load();
    assert(!saved.settings.uartEnabled && saved.settings.filamentReminder);
    assert(saved.settings.profile == firstSavedProfile + 7 && saved.settings.targetCelsius() == 85);
    assert(!saved.settings.highTemperature && saved.settings.filament().temperature == 95);
    assert(saved.settings.humidityTarget() == 27 && saved.settings.durationSeconds() == 18000);
    assert(saved.settings.volume == 40 && saved.settings.soundMask == soundError && saved.settings.displayTimeout == 4);
    assert(journal.faults().size() == 30 && journal.faults().code(0) == Notice::thermostat &&
           journal.faults().heaterTenths(0) == 847);
    auto changed = saved;
    changed.settings.uartEnabled = true;
    changed.settings.filamentReminder = false;
    assert(journal.save(changed, faults));
    const auto updated = journal.load();
    assert(updated.settings.uartEnabled && !updated.settings.filamentReminder);
    assert(updated.settings.customHumidity == saved.settings.customHumidity);
    assert(updated.settings.filament().name[0] == saved.settings.filament().name[0]);
    assert(journal.save(saved, faults));
    const auto restored = journal.load();
    assert(!restored.settings.uartEnabled && restored.settings.filamentReminder);
    cycle.settings.setHighTemperature(false);
    assert(cycle.settings.targetCelsius() == 85 && cycle.settings.filaments[7].temperature == 95);
    assert(cycle.start(0, ready) == StartResult::started);
    cycle.thermostatFault(1);
    assert(cycle.notice() == Notice::thermostat && !cycle.outputs(1).fan);
    assert(cycle.snapshot().seconds == 0 && cycle.start(2, ready) == StartResult::unavailable);
}

void testHomeTemperature() {
    constexpr int bands[][2]{
        {4399, 4399}, {4400, 5500}, {4401, 5300},
        {4799, 5300}, {4800, 5300}, {4801, 5400},
        {5099, 5400}, {5100, 5400}, {5101, 5500},
        {5899, 5500}, {5900, 5500}, {5901, 5600},
        {6199, 5600}, {6200, 5600}, {6201, 5700},
        {6599, 5700}, {6600, 5700}, {6601, 6601},
    };
    for (const auto& band : bands) {
        HomeTemperature home;
        assert(home.update(0, 0, band[0], 55, true, true) == band[1]);
    }

    HomeTemperature swing;
    for (std::uint32_t now = 0; now <= 4000; now += 200) {
        assert(swing.update(now, now, now % 400 ? 5900 : 5300, 55, true, true) == 5500);
    }

    HomeTemperature average;
    assert(average.update(0, 0, 3000, 55, false, true) == 3000);
    for (std::uint32_t now = 200; now < 400; now += 20) {
        assert(average.update(now, 200, 3300, 55, false, true) == 3000);
    }
    for (std::uint32_t now = 400; now <= 800; now += 200) {
        assert(average.update(now, now, 3000, 55, false, true) == 3000);
    }
    assert(average.update(1000, 800, 3000, 55, false, true) == 3060);
    assert(average.update(1200, 1200, 3000, 55, false, true) == 3060);
    assert(average.update(2000, 2000, 3000, 55, false, true) == 3000);

    HomeTemperature fractionalEdge;
    assert(fractionalEdge.update(0, 0, 5900, 55, true, true) == 5500);
    assert(fractionalEdge.update(200, 200, 5901, 55, true, true) == 5500);
    for (std::uint32_t now = 400; now <= 1000; now += 200) {
        const int expected = now == 1000 ? 5600 : 5500;
        assert(fractionalEdge.update(now, now, 5900, 55, true, true) == expected);
    }

    HomeTemperature slew;
    assert(slew.update(0, 0, 5500, 55, false, true) == 5500);
    for (std::uint32_t now = 50; now <= 4000; now += 50) {
        const auto sampleAt = now / 200 * 200;
        const int measured = sampleAt == 0 ? 5500 : (sampleAt <= 2000 ? 7500 : 3500);
        const int seconds = static_cast<int>(now / 1000);
        const int expected = seconds <= 2 ? 5500 + seconds * 100 : 5900 - seconds * 100;
        assert(slew.update(now, sampleAt, measured, 55, false, true) == expected);
    }
    assert(slew.update(7000, 7000, 3500, 55, false, true) == 5200);
    assert(slew.update(7001, 7001, -1500, 55, false, false) == 0);
    assert(slew.update(7201, 7201, 3000, 55, false, true) == 3000);

    HomeTemperature wrap;
    constexpr std::uint32_t start = UINT32_MAX - 499u;
    assert(wrap.update(start, start, 5500, 55, false, true) == 5500);
    assert(wrap.update(start + 999u, start + 800u, 7500, 55, false, true) == 5500);
    assert(wrap.update(start + 1000u, start + 1000u, 7500, 55, false, true) == 5600);
}

void testManualControl() {
    ManualControl manual;
    assert(!manual.active() && !manual.outputs().fan && !manual.outputs().motor);
    manual.spool(SpoolCommand::forward, 0); // Ignored until the page opens it.
    assert(!manual.spoolRequested());

    manual.open();
    auto out = manual.outputs();
    assert(!out.fan && !out.motor && !out.motorReverse && !out.diagnosticHeat && !out.lidDetection);
    assert(out.vents == VentTarget::hold && out.manualDuty == 0);

    // The spool turns without the fan.
    manual.spool(SpoolCommand::forward, 1000);
    out = manual.outputs();
    assert(!out.fan && out.motor && out.motorWithoutFan && !out.motorReverse && out.motorSpeed == maxRotationSpeed);
    assert(manual.spoolStatus() == SpoolStatus::turning);
    manual.update(9000, false, 0, 0, 3);
    assert(manual.spoolRequested() && manual.spoolStatus() == SpoolStatus::turning);

    manual.spool(SpoolCommand::reverse, 2000);
    out = manual.outputs();
    assert(out.motor && out.motorReverse && manual.spoolStatus() == SpoolStatus::turning);
    manual.setSpeed(25, 100);
    assert(manual.speed() == minRotationSpeed);
    manual.setSpeed(200, 100);
    assert(manual.speed() == 100);
    manual.setSpeed(175, 200);
    assert(manual.outputs().motorSpeed == 175);
    manual.spool(SpoolCommand::stop, 3000);
    out = manual.outputs();
    assert(!out.motor && !out.motorReverse && !out.motorWithoutFan && manual.spoolStatus() == SpoolStatus::stopped);

    // The fan runs on its own and waits for its feedback.
    manual.fan(true, 4000);
    out = manual.outputs();
    assert(out.fan && !out.motor && manual.fanStatus() == FanStatus::starting && out.manualDuty == 90);
    manual.setFanDuty(5);
    assert(manual.fanDuty() == ManualControl::minFanDuty && manual.outputs().manualDuty == 10);
    manual.setFanDuty(150);
    assert(manual.outputs().manualDuty == 100);
    manual.setFanDuty(40);
    assert(manual.outputs().manualDuty == 40);
    manual.update(4500, false, 0, 0, 3);
    assert(manual.fanStatus() == FanStatus::starting);
    manual.update(4600, true, 0, 0, 3);
    assert(manual.fanStatus() == FanStatus::running);
    // Lost fan feedback stops the fan after the timeout.
    manual.update(7500, false, 0, 0, 3);
    assert(manual.fanRequested());
    manual.update(7600, false, 0, 0, 3);
    assert(!manual.fanRequested() && manual.fanStatus() == FanStatus::noFeedback && !manual.outputs().fan);
    manual.fan(true, 8000);
    manual.fan(false, 8100);
    assert(!manual.fanRequested() && manual.fanStatus() == FanStatus::off && manual.outputs().manualDuty == 0);

    // A forgotten fan or spool stops after ten minutes.
    manual.fan(true, 10000);
    manual.spool(SpoolCommand::forward, 10000);
    for (std::uint32_t now = 10000; now < 10000 + ManualControl::spoolLimitMs; now += 1000) {
        manual.update(now, true, 0, 0, 3);
        assert(manual.spoolStatus() == SpoolStatus::turning && manual.fanStatus() == FanStatus::running);
    }
    manual.update(10000 + ManualControl::spoolLimitMs, true, 0, 0, 3);
    assert(!manual.spoolRequested() && manual.spoolStatus() == SpoolStatus::timedOut);
    assert(!manual.fanRequested() && manual.fanStatus() == FanStatus::timedOut);
    manual.spool(SpoolCommand::forward, 700000);
    manual.spool(SpoolCommand::stop, 700001);
    assert(!manual.spoolRequested() && manual.spoolStatus() == SpoolStatus::stopped);

    // Vents report the closed switch until a command selects one channel.
    manual.update(800000, false, 0, 0, 2);
    assert(manual.ventStatus(0) == VentStatus::notClosed && manual.ventStatus(1) == VentStatus::closed);
    manual.vent(3, VentTarget::open, 800000);
    manual.vent(1, VentTarget::hold, 800000);
    assert(manual.ventMask() == 0);
    manual.vent(1, VentTarget::open, 800000);
    assert(!manual.takeRestart());
    out = manual.outputs();
    assert(out.vents == VentTarget::open && out.ventMask == 1 && !out.fan);
    // A stale report from the previous move is ignored briefly.
    manual.update(800010, false, 1, 0, 2);
    assert(manual.ventStatus(0) == VentStatus::moving && manual.ventStatus(1) == VentStatus::closed);
    manual.update(800400, false, 0, 0, 2);
    assert(manual.ventStatus(0) == VentStatus::moving);
    manual.update(801500, false, 1, 0, 0);
    assert(manual.ventStatus(0) == VentStatus::open && manual.ventStatus(1) == VentStatus::notClosed);
    manual.vent(1, VentTarget::closed, 802000);
    assert(!manual.takeRestart());
    // The new target does not inherit the old one's result: no false "Closed" while it moves.
    assert(manual.ventStatus(0) == VentStatus::moving);
    manual.update(808000, false, 0, 1, 0);
    assert(manual.ventStatus(0) == VentStatus::failed);
    // Repeating the command retries from the start.
    manual.vent(1, VentTarget::closed, 809000);
    assert(manual.takeRestart() && !manual.takeRestart());
    manual.vent(2, VentTarget::closed, 810000);
    out = manual.outputs();
    assert(out.vents == VentTarget::closed && out.ventMask == 2);
    manual.update(811500, false, 2, 0, 3);
    assert(manual.ventStatus(0) == VentStatus::closed && manual.ventStatus(1) == VentStatus::closed);

    manual.close();
    out = manual.outputs();
    assert(!manual.active() && out.vents == VentTarget::hold && !out.motor && !out.motorReverse);
}

void testService() {
    Cycle idle;
    auto sample = ready;
    idle.start(0, ready);
    idle.stop();
    sample.ventFaults = 1;
    idle.update(10000, sample);
    assert(idle.phase() == Phase::idle && idle.notice() == Notice::exhaust);
    idle.acknowledge();
    idle.update(10100, sample);
    assert(idle.notice() == Notice::none && idle.start(10200, sample) == StartResult::unavailable);
    idle.acknowledge();
    idle.update(10300, ready);
    sample.ventFaults = 2;
    idle.update(10400, sample);
    assert(idle.notice() == Notice::inlet);
    sample.overTemperature = true;
    idle.update(10500, sample);
    assert(idle.notice() == Notice::overTemperature && idle.snapshot().powerOnBlocked);
    idle.acknowledge();
    idle.update(10600, ready);
    idle.selectCustom(55, 30);
    assert(idle.start(11000, ready) == StartResult::started);
    idle.update(1811000, ready);
    assert(idle.phase() == Phase::finished);
    idle.update(1811100, sample);
    assert(idle.notice() == Notice::overTemperature);

    HeaterResponse response;
    sample = ready;
    sample.thermistorTenths = 220;
    sample.humidityTenths = 300;
    sample.chamberTenths = sample.filteredChamberTenths = 400;
    for (unsigned ms = 0; ms < 30000; ms += 100) assert(!response.update(ms, sample, true, 55));
    assert(response.update(30000, sample, true, 55));
    response = {};
    sample.chamberTenths = sample.filteredChamberTenths = 220;
    for (unsigned ms = 0; ms < 180000; ms += 100) assert(!response.update(ms, sample, true, 55));
    assert(!response.update(180000, sample, false, 55));
    assert(!response.update(240000, sample, true, 55));
    assert(response.update(240100, sample, true, 55));
    sample.thermistorTenths += 25;
    assert(!response.update(240200, sample, true, 55));

    HeatMonitor monitor;
    assert(!monitor.update(0, 200, true));
    assert(!monitor.update(60000, 810, true));
    assert(!monitor.update(60005, 0, false)); // Interlock during the initial drop.
    assert(!monitor.update(90000, 745, true));
    for (unsigned now = 90100; now < 210000; now += 100) {
        assert(!monitor.update(now, now < 110000 ? 745 : 710, now != 150000));
    }
    assert(!monitor.update(210000, 0, false)); // Never trip on an inhibited sample.
    assert(monitor.update(210005, 710, true));
    // Extended heater-off time restarts only the recovery window.
    assert(!monitor.update(210506, 0, false));
    assert(!monitor.update(211000, 690, true));
    assert(!monitor.update(330999, 690, true));
    assert(monitor.update(331000, 690, true));
    monitor.reset();
    assert(!monitor.update(500000, 400, true));
    assert(!monitor.update(630000, 400, true));

    ScreenIdle screen;
    assert(!screen.update(59999, 1, false) && screen.update(60000, 1, false));
    assert(!screen.touch(60010, true) && !screen.off());
    assert(!screen.touch(60020, false)); // A single released sample could be contact bounce.
    assert(!screen.touch(60030, true));
    assert(!screen.touch(60040, false) && !screen.touch(60060, false));
    assert(screen.touch(60080, true));
    screen.touch(60100, false);
    assert(screen.update(120080, 1, false));
    assert(!screen.update(120090, 1, true));
    assert(!screen.update(300000, 1, true));
    assert(!screen.update(300100, 1, false));
    assert(!screen.update(360099, 1, false));
    assert(screen.update(360100, 1, false));
    screen.wake(360101);
    assert(!screen.off());
    assert(!screen.update(500000, 1, true));
    assert(!screen.update(570000, 1, false));
    assert(screen.update(630000, 1, false));

    History history;
    for (unsigned i = 0; i <= 96; ++i) history.add(i * 30, {static_cast<std::int16_t>(i), 10, 20});
    assert(history.size() == 49 && history.intervalSeconds() == 60);
    assert(history[0].chamber == 0 && history[48].chamber == 96);

    SelfTest test;
    auto inputs = ready;
    inputs.lidOpen = true;
    inputs.thermistorTenths = 300;
    test.start(TestItem::count, 0);
    assert(test.outputs().ventMask == 1 && test.outputs().vents == VentTarget::open);
    test.update(1100, inputs, 1, false, true);
    assert(test.outputs().vents == VentTarget::closed);
    test.update(2200, inputs, 1, false, true);
    assert(test.outputs().ventMask == 2 && test.outputs().vents == VentTarget::open);
    test.update(3300, inputs, 2, false, true);
    test.update(4400, inputs, 2, false, true);
    assert(test.item() == TestItem::fan && test.outputs().fan);
    test.update(4600, inputs, 0, true, true);
    test.update(4605, inputs, 0, true, true);
    assert(test.heatRequested(inputs) && test.outputs().diagnosticHeat && !test.outputs().lidDetection);
    inputs.thermistorTenths = 330;
    test.update(9000, inputs, 0, true, true);
    assert(test.result(TestItem::heater) == TestResult::passed && !test.heatRequested(inputs));
    test.update(11000, inputs, 0, true, true);
    assert(test.result(TestItem::rotation) == TestResult::manual);
    test.confirm(11020, true);
    assert(test.takeBuzzer());
    test.update(14500, inputs, 0, false, true);
    test.confirm(14520, true);
    inputs.humidityTenths = 250;
    test.update(14540, inputs, 0, false, true);
    assert(!test.active() && !test.hasFailure() && test.result(TestItem::sensors) == TestResult::passed);
    test.start(TestItem::heater, 0);
    inputs.thermistorValid = false;
    test.update(5, inputs, 0, false, true);
    assert(test.hasFailure() && !test.heatRequested(inputs) && test.result(TestItem::heater) == TestResult::failed);
    inputs.thermistorValid = true;
    inputs.thermistorTenths = 401;
    test.start(TestItem::heater, 0);
    test.update(5, inputs, 0, true, true);
    assert(!test.heatRequested(inputs) && test.result(TestItem::heater) == TestResult::failed);
}

}

namespace h1::cold::journalFlash {
std::uint32_t read(unsigned word) {
    return flash.at(word);
}
bool program(unsigned word, std::uint32_t value) {
    if (writesBeforeFailure == 0) return false;
    if (writesBeforeFailure > 0) --writesBeforeFailure;
    assert(flash.at(word) == erased);
    flash.at(word) = value;
    return true;
}
bool erase(unsigned page) {
    for (unsigned i = page * pageWords; i < (page + 1) * pageWords; ++i) flash.at(i) = erased;
    return true;
}
}

int main() {
    testPresets();
    testManualFan();
    testVentContactDuringDrying();
    testContinuousRotation();
    testFastRotation();
    testTheme();
    testNonStop();
    testTiming();
    testDryingAt85();
    testWarmAndWrap();
    testInterlocks();
    testPausedProgramEdits();
    testAutomaticLidResume();
    testPowerOnPrograms();
    testCustom();
    testExtendedCustomStorage();
    testLongProgram();
    testPrecisionHeat();
    testFanWarmup();
    testChamberCadence();
    testChamberRecovery();
    testHeat();
    testExperimentalTemperatureLimit();
    testRecoveryAndJournal();
    testPagePreparation();
    testHumidityAndLegacyTiming();
    testHumidityHoldMigration();
    testSaveCurrentProfile();
    testProfilesAndFaultHistory();
    testHomeTemperature();
    testService();
    testManualControl();
    std::puts("Cycle, chamber sampling, interlocks, power loss and two-page journal passed.");
}

