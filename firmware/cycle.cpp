#include "cycle.hpp"

namespace h1::cold {
namespace {
constexpr unsigned fanTimeoutMs = 1500;
constexpr unsigned pauseCloseMs = 5000;
constexpr unsigned rotationMs = 60000;
constexpr unsigned rotationWindowMs = 10 * 60000;
// Use the heater's first soak band and duration to qualify a warm exhaust path.
constexpr int ventWarmupMarginTenths = 40;
constexpr unsigned ventQualificationMs = 8000;
constexpr unsigned heatTimeoutMs = 3600000;
constexpr int heatTimeoutMarginTenths = 50;
constexpr unsigned chamberQualificationMs = 5 * 60 * 1000;
constexpr unsigned maxObservationGapMs = 300; // Same maximum gap as the output lease.
constexpr int humidityToleranceTenths = 20;

bool validProgram(unsigned temperature, unsigned minutes, unsigned humidity, unsigned humidityHoldMinutes) {
    return temperature >= customTemperatureMin && temperature <= maxDryingTemperature &&
           (temperature - customTemperatureMin) % customTemperatureStep == 0 &&
           minutes >= customTimeStepMinutes && minutes <= customTimeMaxMinutes &&
           minutes % customTimeStepMinutes == 0 && humidity < 100 && humidityHoldMinutes % customTimeStepMinutes == 0 &&
           (humidityHoldMinutes == 0 || (humidity && humidityHoldMinutes < minutes));
}
}

bool Filament::valid() const {
    return name[profileNameLength] == 0 && validProgram(temperature, minutes, humidity, humidityHoldMinutes);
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

unsigned Settings::humidityHoldMinutes() const {
    if (named()) return filament().humidityHoldMinutes;
    return custom() ? customHumidityHoldMinutes : 0;
}

DryingProgram Settings::program() const {
    return {targetCelsius(), durationSeconds() / 60, humidityTarget(), humidityHoldMinutes(), profile};
}

bool Settings::hasProfile(unsigned index) const {
    return index < firstSavedProfile ||
           (index - firstSavedProfile < filaments.size() && filaments[index - firstSavedProfile].exists());
}

bool Settings::setPowerOnProfile(unsigned index) {
    if (index != powerOnOff && index != powerOnLast && (index == customProfile || !hasProfile(index))) {
        return false;
    }
    powerOnProfile = index;
    return true;
}

bool Settings::customValid() const {
    return validProgram(customTemperature, customMinutes, customHumidity, customHumidityHoldMinutes);
}

bool Settings::valid() const {
    if (!hasProfile(profile) || !customValid() ||
        volume > 100 || displayTimeout >= sleepMinutes.size() || (soundMask & ~allSounds) ||
        theme >= themeCount) return false;
    if (rotationSpeed < minRotationSpeed || rotationSpeed > rotationLimit() ||
        (rotationSpeed - minRotationSpeed) % rotationSpeedStep ||
        !rotationRuns || rotationRuns > maxRotationRuns) return false;
    if (powerOnProfile != powerOnOff && powerOnProfile != powerOnLast &&
        (powerOnProfile == customProfile || !hasProfile(powerOnProfile))) return false;
    if (lastProgram.profile != powerOnOff &&
        (lastProgram.profile >= firstSavedProfile + filaments.size() ||
         !validProgram(lastProgram.temperature, lastProgram.minutes, lastProgram.humidity, lastProgram.humidityHoldMinutes))) {
        return false;
    }
    for (const auto& item : filaments) {
        if (!item.valid()) return false;
    }
    return true;
}

void Settings::setHighTemperature(bool enabled) {
    highTemperature = enabled;
}

Cycle::Cycle(SavedCycle saved) : settings(saved.settings), powerOnBlocked_(saved.powerOnBlocked) {
    if (saved.seconds != 0) {
        phase_ = Phase::recovery;
        effectiveMs_ = saved.effectiveSeconds * 1000;
        totalSeconds_ = saved.totalSeconds ? saved.totalSeconds : settings.durationSeconds();
        elapsedMs_ = (totalSeconds_ - saved.seconds) * 1000;
    }
}

unsigned Cycle::seconds() const {
    if (nonStop_ || phase_ == Phase::finished) return 0;
    if (phase_ == Phase::idle) return settings.durationSeconds();
    const auto elapsed = elapsedSeconds();
    return elapsed < totalSeconds_ ? totalSeconds_ - elapsed : 0;
}

SavedCycle Cycle::snapshot() const {
    // Non-stop runs require a fresh manual start after power loss, even with auto-start enabled.
    const unsigned remaining = cycleExists() && notice_ != Notice::thermostat ? seconds() : 0;
    const bool blockRestart = powerOnBlocked_ || (nonStop_ && cycleExists()) ||
                              (phase_ == Phase::paused && !waitingForLid());
    return {settings, remaining, remaining ? totalSeconds_ : 0u, remaining ? effectiveSeconds() : 0u, blockRestart};
}

void Cycle::adjustPausedProgram(const DryingProgram& previous) {
    if (phase_ != Phase::paused) return;
    if (settings.targetCelsius() != previous.temperature) effectiveMs_ = 0;
    if (nonStop_) return;

    const unsigned duration = settings.durationSeconds();
    if (duration == previous.minutes * 60 && (!settings.humidityTarget() || totalSeconds_ == duration)) return;
    totalSeconds_ = duration;
}

void Cycle::selectProfile(unsigned profile) {
    if (!optionsEditable() || !settings.hasProfile(profile) || settings.profile == profile) return;
    const auto previous = settings.program();
    settings.profile = profile;
    adjustPausedProgram(previous);
}

void Cycle::deleteProfile(unsigned slot) {
    if (!optionsEditable() || slot >= settings.filaments.size()) return;
    const auto profile = firstSavedProfile + slot;
    if (settings.profile == profile) selectProfile(0);
    if (settings.powerOnProfile == profile) settings.powerOnProfile = powerOnOff;
    settings.filaments[slot] = {};
}

bool Cycle::saveProfile(unsigned slot, const Filament& item) {
    if (!optionsEditable() || slot >= settings.filaments.size() || !item.exists() ||
        !item.valid() || item.temperature > settings.temperatureLimit()) return false;
    const auto previous = settings.program();
    settings.filaments[slot] = item;
    settings.profile = firstSavedProfile + slot;
    adjustPausedProgram(previous);
    return true;
}

void Cycle::selectCustom(unsigned temperature, unsigned minutes, unsigned humidity, unsigned humidityHoldMinutes) {
    if (!optionsEditable()) return;
    if (!validProgram(temperature, minutes, humidity, humidityHoldMinutes) || temperature > settings.temperatureLimit()) return;
    const auto previous = settings.program();
    settings.profile = customProfile;
    settings.customTemperature = temperature;
    settings.customMinutes = minutes;
    settings.customHumidity = humidity;
    settings.customHumidityHoldMinutes = humidityHoldMinutes;
    adjustPausedProgram(previous);
}

bool Cycle::canStartOnPowerOn() const {
    if (nonStop_ || powerOnBlocked_ || (phase_ != Phase::idle && phase_ != Phase::recovery)) return false;
    const auto preset = settings.powerOnProfile;
    if (preset == powerOnLast) return phase_ == Phase::recovery || settings.lastProgram.profile != powerOnOff;
    return preset != customProfile && settings.hasProfile(preset);
}

void Cycle::selectPowerOnProgram() {
    if (settings.powerOnProfile != powerOnLast) {
        stop();
        selectProfile(settings.powerOnProfile);
    } else if (phase_ == Phase::idle) {
        auto last = settings.lastProgram;
        if (last.temperature > settings.temperatureLimit()) last.temperature = settings.temperatureLimit();
        if (settings.hasProfile(last.profile)) selectProfile(last.profile);
        if (settings.profile != last.profile || !settings.program().matches(last)) {
            selectCustom(last.temperature, last.minutes, last.humidity, last.humidityHoldMinutes);
        }
    }
}

unsigned Cycle::powerOnProgramProfile() const {
    if (!canStartOnPowerOn()) return settings.profile;
    auto preview = *this;
    preview.selectPowerOnProgram();
    return preview.settings.profile;
}

StartResult Cycle::start(std::uint32_t now, const Inputs& inputs, StartTrigger trigger) {
    if (phase_ != Phase::idle && phase_ != Phase::paused && phase_ != Phase::recovery) {
        return StartResult::unavailable;
    }
    if (trigger == StartTrigger::powerOn && !canStartOnPowerOn()) return StartResult::unavailable;
    if (trigger == StartTrigger::lidClosed && !waitingForLid()) return StartResult::unavailable;
    if (notice_ == Notice::thermostat) return StartResult::unavailable;
    if (phase_ == Phase::paused && !nonStop_ && !seconds()) {
        finish(settings.humidityTarget() ? Completion::humidityTimeLimit : Completion::time);
        return StartResult::finished;
    }
    if (inputs.overTemperature) return StartResult::tooHot;
    if (inputs.lidOpen && (settings.lidDetection || trigger != StartTrigger::manual)) return StartResult::closeLid;
    if (!inputs.chamberValid || !inputs.thermistorValid) return StartResult::waitingForSensors;
    if (inputs.ventFaults) {
        notice_ = inputs.ventFaults & 1u ? Notice::exhaust : Notice::inlet;
        powerOnBlocked_ = true;
        return StartResult::unavailable;
    }

    if (trigger == StartTrigger::powerOn) selectPowerOnProgram();
    const bool freshStart = phase_ == Phase::idle;
    if (freshStart) {
        totalSeconds_ = nonStop_ ? 0 : settings.durationSeconds();
        elapsedMs_ = effectiveMs_ = 0;
    }
    if (!nonStop_) settings.lastProgram = settings.program();
    powerOnBlocked_ = hotReported_ = false;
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
    elapsedMs_ += now - lastTick_;
    lastTick_ = now;
    if (!nonStop_ && elapsedMs_ >= totalSeconds_ * 1000) {
        finish(settings.humidityTarget() ? Completion::humidityTimeLimit : Completion::time);
    }
}

void Cycle::finish(Completion completion) {
    completion_ = completion;
    phase_ = Phase::finished;
    vents_ = VentTarget::closed;
    manualFan_ = 0;
}

void Cycle::thermostatFault(std::uint32_t now) {
    if (running()) suspend(now, Notice::thermostat);
}

void Cycle::suspend(std::uint32_t now, Notice reason) {
    phase_ = Phase::paused;
    notice_ = reason;
    if (reason != Notice::none && reason != Notice::lid) powerOnBlocked_ = true;
    pendingVentClose_ = reason == Notice::none;
    if (!pendingVentClose_) vents_ = VentTarget::closed;
    pausedAt_ = now;
}

void Cycle::pause(std::uint32_t now) {
    advance(now);
    if (running()) suspend(now, Notice::none);
}

void Cycle::stop() {
    elapsedMs_ = effectiveMs_ = 0;
    nonStop_ = false;
    phase_ = Phase::idle;
    notice_ = Notice::none;
    vents_ = VentTarget::closed;
    pendingVentClose_ = false;
    manualFan_ = 0;
}

void Cycle::acknowledge() {
    if (notice_ == Notice::exhaust) reportedVents_ |= 1u;
    if (notice_ == Notice::inlet) reportedVents_ |= 2u;
    notice_ = Notice::none;
    if (phase_ == Phase::finished) stop();
}

void Cycle::restoreDefaults() {
    stop();
    settings = {};
    powerOnBlocked_ = false;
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
    if (!inputs.overTemperature) hotReported_ = false;
    reportedVents_ &= inputs.ventFaults;
    if (!running()) {
        Notice fault = Notice::none;
        if (inputs.overTemperature && !hotReported_) {
            hotReported_ = true;
            fault = Notice::overTemperature;
        } else if (notice_ == Notice::none || waitingForLid()) {
            const unsigned fresh = inputs.ventFaults & ~reportedVents_;
            if (fresh & 1u) fault = Notice::exhaust;
            else if (fresh & 2u) fault = Notice::inlet;
        }
        if (fault != Notice::none && notice_ != fault) {
            if (phase_ == Phase::paused) suspend(now, fault);
            else notice_ = fault;
            powerOnBlocked_ = true;
        }
    }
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
    if (inputs.overTemperature) {
        hotReported_ = true;
        reason = Notice::overTemperature;
    } else if (!inputs.thermistorValid) reason = Notice::thermistor;
    else if (!inputs.chamberValid) reason = Notice::humidity;
    else if (inputs.ventFaults & 1u) reason = Notice::exhaust;
    else if (inputs.ventFaults & 2u) reason = Notice::inlet;
    else if (lidPause) reason = Notice::lid;
    else if (now - fanFeedbackAt_ >= fanTimeoutMs) reason = Notice::fan;
    else if (now - heatStartedAt_ >= heatTimeoutMs) {
        reason = Notice::heatTimeout;
    }
    if (reason != Notice::none) {
        // Surface a fault even on the last tick. A confirmed resume can finish the remainder.
        elapsedMs_ += elapsed;
        if (!nonStop_ && elapsedMs_ >= totalSeconds_ * 1000) elapsedMs_ = totalSeconds_ * 1000 - 1;
        suspend(now, reason);
        return;
    }

    advance(now);
    if (!running()) return;
    // Rebase before the millisecond clock wraps on long runs.
    const auto rotationElapsed = now - rotationAt_;
    if (rotationElapsed >= rotationWindowMs) rotationAt_ = now - rotationElapsed % rotationWindowMs;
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
    if (nonStop_) return;
    const unsigned holdMinutes = settings.humidityHoldMinutes();
    const auto humidityCeiling = static_cast<int>(settings.humidityTarget()) * 10 + humidityToleranceTenths;
    const bool dry = holdMinutes && phase_ == Phase::drying && !inputs.lidOpen &&
                     inputs.humidityTenths >= 0 && inputs.humidityTenths <= humidityCeiling;
    stableHumidityMs_ = dry && previousHumidityOk_ ? stableHumidityMs_ + elapsed : 0;
    previousHumidityOk_ = dry;
    if (dry && stableHumidityMs_ >= holdMinutes * 60 * 1000) {
        finish(Completion::humidity);
    }
}

Outputs Cycle::outputs(std::uint32_t now) const {
    const bool continuous = settings.rotation == Rotation::continuous;
    const bool rotate = continuous ||
                        (settings.rotation == Rotation::interval &&
                         (now - rotationAt_) % (rotationWindowMs / settings.rotationRuns) < rotationMs);
    return {vents_, running() || manualFan_, phase_ == Phase::drying && sawFanPulse_ && rotate,
            settings.lidDetection, manualFan_, 3, false,
            static_cast<std::uint8_t>(continuous ? settings.rotationSpeed : maxRotationSpeed)};
}

}  // namespace h1::cold

