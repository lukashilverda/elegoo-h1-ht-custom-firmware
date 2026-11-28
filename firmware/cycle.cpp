#include "cycle.hpp"

namespace h1::cold {
namespace {
constexpr unsigned fanTimeoutMs = 1500;
constexpr unsigned pauseCloseMs = 5000;
constexpr unsigned rotationMs = 60000;
constexpr unsigned rotationPeriodMs = 300000;
// Use the heater's first soak band and duration to qualify a warm exhaust path.
constexpr int ventWarmupMarginTenths = 40;
constexpr unsigned ventQualificationMs = 8000;
constexpr unsigned heatTimeoutMs = 3600000;
constexpr int heatTimeoutMarginTenths = 50;
constexpr unsigned chamberQualificationMs = 5 * 60 * 1000;
constexpr unsigned humidityQualificationMs = 20 * 60 * 1000;
constexpr unsigned maxObservationGapMs = 300; // Same maximum gap as the output lease.

// Saturation pressure in Pa at 40, 45, ... 105 C (Buck equation).
// Linear interpolation is used only within 2 C of a selectable target.
int saturationPa(int tenths) {
    constexpr int pressure[]{7382, 9592, 12349, 15760, 19945, 25041, 31201,
                             38595, 47410, 57854, 70152, 84549, 101308, 120713};
    const auto index = (tenths - 400) / 50;
    return pressure[index] + (pressure[index + 1] - pressure[index]) * ((tenths - 400) % 50) / 50;
}

bool validProgram(unsigned temperature, unsigned minutes, unsigned humidity, unsigned minimum) {
    return temperature >= customTemperatureMin && temperature <= maxDryingTemperature &&
           (temperature - customTemperatureMin) % customTemperatureStep == 0 &&
           minutes >= customTimeStepMinutes && minutes <= customTimeMaxMinutes &&
           minutes % customTimeStepMinutes == 0 && humidity < 100 && minimum % customTimeStepMinutes == 0 &&
           (minimum == 0 || (humidity && minimum < minutes));
}
}

bool Filament::valid() const {
    return name[profileNameLength] == 0 && validProgram(temperature, minutes, humidity, minimumMinutes);
}

void Settings::nextRotation() {
    switch (rotation) {
    case Rotation::off: rotation = Rotation::interval; break;
    case Rotation::interval: rotation = Rotation::continuous; break;
    case Rotation::continuous: rotation = Rotation::off; break;
    }
}

unsigned Settings::targetCelsius() const {
    auto requested = customTemperature;
    if (named()) requested = filament().temperature;
    else if (!custom()) requested = static_cast<unsigned>(presets[profile].celsius);
    return requested > temperatureLimit() ? temperatureLimit() : requested;
}

unsigned Settings::durationSeconds() const {
    if (named()) return filament().minutes * 60;
    return custom() ? customMinutes * 60 : presetSeconds;
}

unsigned Settings::humidityTarget() const {
    if (named()) return filament().humidity;
    return custom() ? customHumidity : 0;
}

unsigned Settings::minimumMinutes() const {
    if (named()) return filament().minimumMinutes;
    return custom() ? customMinimumMinutes : 0;
}

bool Settings::customValid() const {
    return validProgram(customTemperature, customMinutes, customHumidity, customMinimumMinutes);
}

bool Settings::valid() const {
    if (profile >= firstSavedProfile + filaments.size() ||
        (named() && !filament().exists()) || !customValid() ||
        volume > 100 || displayTimeout >= sleepMinutes.size() || (soundMask & ~allSounds)) return false;
    for (const auto& item : filaments) {
        if (!item.valid()) return false;
    }
    return true;
}

void Settings::setHighTemperature(bool enabled) {
    highTemperature = enabled;
}

Cycle::Cycle(SavedCycle saved) : settings(saved.settings) {
    if (saved.seconds != 0) {
        phase_ = Phase::recovery;
        remainingMs_ = saved.seconds * 1000;
        effectiveMs_ = saved.effectiveSeconds * 1000;
        totalSeconds_ = saved.totalSeconds ? saved.totalSeconds : settings.durationSeconds();
    }
}

unsigned Cycle::seconds() const {
    if (phase_ == Phase::idle) return settings.durationSeconds();
    return (remainingMs_ + 999) / 1000;
}

SavedCycle Cycle::snapshot() const {
    const bool recoverable = cycleExists() && notice_ != Notice::thermostat;
    return {settings, recoverable ? seconds() : 0u, recoverable ? totalSeconds_ : 0u,
            recoverable ? effectiveSeconds() : 0u};
}

void Cycle::selectProfile(unsigned profile) {
    if (phase_ != Phase::idle) return;
    if (profile < firstSavedProfile ||
        (profile - firstSavedProfile < settings.filaments.size() &&
         settings.filaments[profile - firstSavedProfile].exists())) settings.profile = profile;
}

bool Cycle::saveProfile(unsigned slot, const Filament& item) {
    if (phase_ != Phase::idle || slot >= settings.filaments.size() || !item.exists() ||
        !item.valid() || item.temperature > settings.temperatureLimit()) return false;
    settings.filaments[slot] = item;
    settings.profile = firstSavedProfile + slot;
    return true;
}

void Cycle::selectCustom(unsigned temperature, unsigned minutes, unsigned humidity, unsigned minimumMinutes) {
    if (phase_ != Phase::idle) return;
    if (!validProgram(temperature, minutes, humidity, minimumMinutes) || temperature > settings.temperatureLimit()) return;
    settings.profile = customProfile;
    settings.customTemperature = temperature;
    settings.customMinutes = minutes;
    settings.customHumidity = humidity;
    settings.customMinimumMinutes = minimumMinutes;
}

StartResult Cycle::start(std::uint32_t now, const Inputs& inputs) {
    if (phase_ != Phase::idle && phase_ != Phase::paused && phase_ != Phase::recovery) {
        return StartResult::unavailable;
    }
    if (notice_ == Notice::thermostat) return StartResult::unavailable;
    if (inputs.overTemperature) return StartResult::tooHot;
    if (settings.lidDetection && inputs.lidOpen) return StartResult::closeLid;
    if (!inputs.chamberValid || !inputs.thermistorValid) return StartResult::waitingForSensors;

    const bool freshStart = phase_ == Phase::idle;
    if (freshStart) {
        totalSeconds_ = settings.durationSeconds();
        remainingMs_ = totalSeconds_ * 1000;
        effectiveMs_ = 0;
    }
    const int target = static_cast<int>(settings.targetCelsius()) * 10;
    const bool warm = inputs.filteredChamberTenths >= target || inputs.thermistorTenths >= target;
    phase_ = warm ? Phase::warmStart : Phase::drying;
    vents_ = warm ? VentTarget::open : VentTarget::closed;
    notice_ = Notice::none;
    lastTick_ = rotationAt_ = fanFeedbackAt_ = heatStartedAt_ = now;
    stableChamberMs_ = stableHumidityMs_ = 0;
    previousChamberOk_ = previousHumidityOk_ = false;
    timingWarmThermistor_ = false;
    sawFanPulse_ = pendingVentClose_ = false;
    manualFan_ = 0;
    return StartResult::started;
}

void Cycle::advance(std::uint32_t now) {
    if (!running()) return;
    const auto elapsed = now - lastTick_;
    lastTick_ = now;
    if (elapsed >= remainingMs_) {
        finish(settings.humidityTarget() ? Completion::humidityTimeLimit : Completion::time);
    } else {
        remainingMs_ -= elapsed;
    }
}

void Cycle::finish(Completion completion) {
    remainingMs_ = 0;
    completion_ = completion;
    phase_ = Phase::finished;
    vents_ = VentTarget::closed;
}

void Cycle::thermostatFault(std::uint32_t now) {
    if (running()) suspend(now, Notice::thermostat);
}

void Cycle::suspend(std::uint32_t now, Notice reason) {
    phase_ = Phase::paused;
    notice_ = reason;
    pendingVentClose_ = reason == Notice::none;
    if (!pendingVentClose_) vents_ = VentTarget::closed;
    pausedAt_ = now;
}

void Cycle::pause(std::uint32_t now) {
    advance(now);
    if (running()) suspend(now, Notice::none);
}

void Cycle::stop() {
    remainingMs_ = effectiveMs_ = 0;
    phase_ = Phase::idle;
    notice_ = Notice::none;
    vents_ = VentTarget::closed;
    pendingVentClose_ = false;
    manualFan_ = 0;
}

void Cycle::acknowledge() {
    notice_ = Notice::none;
    if (phase_ == Phase::finished) stop();
}

void Cycle::restoreDefaults() {
    stop();
    settings = {};
}

void Cycle::setManualFan(unsigned percent, bool lidOpen) {
    if (manualFanAvailable() && percent <= 100) {
        manualFan_ = lidOpen && settings.lidDetection ? 0 : static_cast<std::uint8_t>(percent);
    }
}

void Cycle::update(std::uint32_t now, const Inputs& inputs) {
    const unsigned elapsed = now - lastTick_;
    const bool lidPause = inputs.lidOpen && settings.lidDetection;
    if (lidPause) manualFan_ = 0;
    if (phase_ == Phase::paused && pendingVentClose_ &&
        (lidPause || now - pausedAt_ >= pauseCloseMs)) {
        vents_ = VentTarget::closed;
        pendingVentClose_ = false;
    }
    if (!running()) return;

    if (inputs.fanPulse) {
        sawFanPulse_ = true;
        fanFeedbackAt_ = now;
    }
    const int target = static_cast<int>(settings.targetCelsius()) * 10;
    if (inputs.lidOpen) heatStartedAt_ = now;
    const bool chamberAtTarget = inputs.filteredChamberTenths >= target;
    if (phase_ == Phase::drying && vents_ != VentTarget::open) {
        if (inputs.thermistorTenths < target - ventWarmupMarginTenths) {
            timingWarmThermistor_ = false;
        } else if (!timingWarmThermistor_) {
            timingWarmThermistor_ = true;
            warmThermistorAt_ = now;
        }
        if (chamberAtTarget || (timingWarmThermistor_ && now - warmThermistorAt_ >= ventQualificationMs)) {
            vents_ = VentTarget::open;
        }
    }
    if (inputs.thermistorValid && !inputs.lidOpen) {
        // A hot chamber can legitimately keep the heater off, including on warm starts.
        const bool chamberWarm = inputs.chamberValid && inputs.humidityTenths >= 0 &&
                                 inputs.chamberTenths >= target - 20 && inputs.filteredChamberTenths >= target - 20;
        if (chamberWarm || inputs.thermistorTenths >= target - heatTimeoutMarginTenths) heatStartedAt_ = now;
    }

    Notice reason = Notice::none;
    if (inputs.overTemperature) reason = Notice::overTemperature;
    else if (lidPause) reason = Notice::lid;
    else if (!inputs.thermistorValid) reason = Notice::thermistor;
    else if (!inputs.chamberValid) reason = Notice::humidity;
    else if (inputs.ventFaults & 1u) reason = Notice::exhaust;
    else if (inputs.ventFaults & 2u) reason = Notice::inlet;
    else if (now - fanFeedbackAt_ >= fanTimeoutMs) reason = Notice::fan;
    else if (now - heatStartedAt_ >= heatTimeoutMs) {
        reason = Notice::heatTimeout;
    }
    if (reason != Notice::none) {
        // Surface a fault even on the last tick. A confirmed resume can finish the remainder.
        remainingMs_ = elapsed < remainingMs_ ? remainingMs_ - elapsed : 1;
        suspend(now, reason);
        return;
    }

    advance(now);
    if (!running()) return;
    trackExposure(elapsed, inputs, target);

    if (phase_ == Phase::warmStart && !chamberAtTarget && inputs.thermistorTenths < target) {
        phase_ = Phase::drying;
        rotationAt_ = now;
        // The vents stay open once driven open during a warm start.
    }
}

void Cycle::trackExposure(unsigned elapsed, const Inputs& inputs, int target) {
    if (elapsed > maxObservationGapMs) {
        stableChamberMs_ = stableHumidityMs_ = 0;
        previousChamberOk_ = previousHumidityOk_ = false;
    }
    const bool warm = phase_ == Phase::drying && !inputs.lidOpen && inputs.humidityTenths >= 0 && inputs.openAirPath &&
                      inputs.chamberTenths >= target - 20 && inputs.chamberTenths <= target + 20 &&
                      inputs.filteredChamberTenths >= target - 20 && inputs.filteredChamberTenths <= target + 20;
    if (warm && previousChamberOk_) {
        const unsigned needed = chamberQualificationMs - stableChamberMs_;
        const unsigned settling = elapsed < needed ? elapsed : needed;
        stableChamberMs_ += settling;
        effectiveMs_ += elapsed - settling;
    } else {
        stableChamberMs_ = 0;
    }
    previousChamberOk_ = warm;
    const auto rh = static_cast<int>(settings.humidityTarget());
    const bool dry = rh && stableChamberMs_ == chamberQualificationMs &&
                     inputs.humidityTenths <= rh * 10 &&
                     inputs.humidityTenths * saturationPa(inputs.chamberTenths) <= rh * 10 * saturationPa(target);
    stableHumidityMs_ = dry && previousHumidityOk_ ? stableHumidityMs_ + elapsed : 0;
    previousHumidityOk_ = dry;
    const unsigned minimum = settings.minimumMinutes();
    if (minimum && effectiveSeconds() >= minimum * 60 && stableHumidityMs_ >= humidityQualificationMs) {
        finish(Completion::humidity);
    }
}

Outputs Cycle::outputs(std::uint32_t now) const {
    const bool rotate = settings.rotation == Rotation::continuous ||
                        (settings.rotation == Rotation::interval && (now - rotationAt_) % rotationPeriodMs < rotationMs);
    return {vents_, running() || manualFan_, phase_ == Phase::drying && sawFanPulse_ && rotate,
            settings.lidDetection, manualFan_};
}

}  // namespace h1::cold

