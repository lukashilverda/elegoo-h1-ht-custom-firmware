#include "ui.hpp"
#include "board.hpp"
#include "cold_outputs.hpp"
#include "hal/buzzer.h"
#include "hal/display.h"
#include "heat_control.hpp"
#include "hal/thermistor.h"
#include "hal/touchscreen.h"
#include "humidity_sensor.hpp"
#include "storage.hpp"
#include "uart.hpp"

#include <cstring>

namespace h1::cold {
namespace {

constexpr unsigned drawRows = 24;
constexpr std::uint32_t thermistorPeriodMs = 200;
lv_color_t pixels[board::screenWidth * drawRows];
lv_disp_draw_buf_t drawBuffer;
lv_disp_drv_t displayDriver;
lv_indev_drv_t pointerDriver;
ScreenIdle screenIdle;
bool backlightOn = true;

void applyBacklight() {
    const bool enabled = !screenIdle.off();
    if (backlightOn != enabled) {
        backlightOn = enabled;
        board::setBacklight(enabled);
    }
}
static_assert(LV_COLOR_DEPTH == 16 && LV_COLOR_16_SWAP == 0 && sizeof(lv_color_t) == 2);

void flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* data) {
    const auto width = static_cast<unsigned>(area->x2 - area->x1 + 1);
    const auto height = static_cast<unsigned>(area->y2 - area->y1 + 1);
    board::writePixels(static_cast<unsigned>(area->x1), static_cast<unsigned>(area->y1), width, height, data);
    lv_disp_flush_ready(driver);
}

void touch(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    auto& touchscreen = *static_cast<board::Touchscreen*>(driver->user_data);
    board::TouchPoint point{};
    const bool down = screenIdle.touch(board::milliseconds(), touchscreen.read(point));
    applyBacklight();
    if (down) {
        data->point.x = static_cast<lv_coord_t>(point.x);
        data->point.y = static_cast<lv_coord_t>(point.y);
    }
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void initializeLvgl(board::Touchscreen& touchscreen) {
    lv_init();
    lv_disp_draw_buf_init(&drawBuffer, pixels, nullptr, board::screenWidth * drawRows);
    lv_disp_drv_init(&displayDriver);
    displayDriver.hor_res = board::screenWidth;
    displayDriver.ver_res = board::screenHeight;
    displayDriver.draw_buf = &drawBuffer;
    displayDriver.flush_cb = flush;
    displayDriver.full_refresh = 0;
    lv_disp_drv_register(&displayDriver);

    lv_indev_drv_init(&pointerDriver);
    pointerDriver.type = LV_INDEV_TYPE_POINTER;
    pointerDriver.user_data = &touchscreen;
    pointerDriver.read_cb = touch;
    lv_indev_drv_register(&pointerDriver);
}

int temperatureHundredths(float celsius) {
    const auto scaled = celsius * 100.0f;
    return static_cast<int>(scaled + (scaled < 0.0f ? -0.5f : 0.5f));
}

class Sensors {
public:
    explicit Sensors(HumiditySensor& chamber) : chamber_(chamber) {}

    Inputs poll(std::uint32_t now) {
        ChamberReading sample{};
        const auto result = chamber_.poll(now, sample);
        if (result == HumidityPollResult::sample && sample.status == HumidityStatus::ready) {
            chamberTenths_ = static_cast<int>(sample.temperatureCelsius * 10.0f);
            reading_.chamberHundredths = temperatureHundredths(sample.temperatureCelsius);
            reading_.humidityTenths = static_cast<int>(sample.relativeHumidityPercent * 10.0f);
            if (reading_.chamberValid) {
                // Preserve the roughly five-second smoothing with 200 ms samples.
                filtered_ = (26 * filtered_ + chamberTenths_ * 256) / 27;
            } else {
                filtered_ = chamberTenths_ * 256;
            }
            chamberFailures_ = 0;
            chamberAt_ = now;
            reading_.chamberValid = true;
        } else if (result != HumidityPollResult::waiting && chamberFailures_ < 2) {
            ++chamberFailures_;
            if (chamberFailures_ == 2) reading_.chamberValid = false;
        }
        if (firstPoll_ || now - reading_.thermistorAt >= thermistorPeriodMs) {
            const auto th = hal::thermistor::read();
            thermistorTenths_ = static_cast<int>(th.temperatureCelsius * 10.0f);
            reading_.thermistorHundredths = temperatureHundredths(th.temperatureCelsius);
            const bool valid = th.withinCalibrationRange && th.temperatureCelsius >= 0.0f;
            reading_.thermistorValid = valid;
            reading_.thermistorAt = now;
        }
        if (hardware::takeLidOpen()) {
            lastLidOpen_ = now;
            sawOpenLid_ = true;
        } else if (sawOpenLid_ && now - lastLidOpen_ >= 80) {
            sawOpenLid_ = false;
        }
        firstPoll_ = false;
        constexpr int ceiling = static_cast<int>(thermalSafetyCeiling) * 10;
        return {reading_.chamberValid, filtered_ / 256, reading_.thermistorValid, sawOpenLid_,
                hardware::takeFanPulse(), hardware::ventFaults(),
                (reading_.thermistorValid && thermistorTenths_ > ceiling) ||
                (reading_.chamberValid && chamberTenths_ > ceiling), thermistorTenths_,
                reading_.chamberValid && chamberFailures_ == 0 && now - chamberAt_ < 2000 ?
                reading_.humidityTenths : -1, chamberTenths_, hardware::openAirPath()};
    }

    std::uint32_t heatBudget(std::uint32_t now, bool diagnostic) const {
        constexpr std::uint32_t chamberValidMs = 2000;
        constexpr std::uint32_t thermistorValidMs = 330;
        const auto chamberAge = now - chamberAt_;
        const auto thermistorAge = now - reading_.thermistorAt;
        if (!reading_.chamberValid || chamberFailures_ != 0 || !reading_.thermistorValid ||
            (sawOpenLid_ && !diagnostic) || chamberAge >= chamberValidMs || thermistorAge >= thermistorValidMs ||
            chamberTenths_ >= static_cast<int>(thermalSafetyCeiling) * 10 ||
            thermistorTenths_ >= static_cast<int>(thermalSafetyCeiling) * 10) {
            return 0;
        }
        const auto chamberRemaining = chamberValidMs - chamberAge;
        const auto thermistorRemaining = thermistorValidMs - thermistorAge;
        return chamberRemaining < thermistorRemaining ? chamberRemaining : thermistorRemaining;
    }

    const Readings& values() const { return reading_; }
    int thermistorTenths() const { return thermistorTenths_; }

private:
    HumiditySensor& chamber_;
    Readings reading_{};
    unsigned chamberFailures_ = 0;
    std::uint32_t chamberAt_ = 0;
    std::uint32_t lastLidOpen_ = 0;
    int filtered_ = 0;
    int chamberTenths_ = 0;
    int thermistorTenths_ = 0;
    bool sawOpenLid_ = false;
    bool firstPoll_ = true;
};

enum class Sound { none, boot, start, finished, fault, test };
struct Note { unsigned frequency; unsigned duration; };
struct Melody { const Note* notes; unsigned count; };
constexpr unsigned steadyBuzzer = 1;

unsigned soundCategory(Sound sound) {
    switch (sound) {
    case Sound::boot: return soundBoot;
    case Sound::start: return soundStart;
    case Sound::finished: return soundStop;
    case Sound::fault: return soundError;
    default: return 0;
    }
}

template<unsigned Count>
constexpr Melody melodyOf(const Note (&notes)[Count]) {
    return {notes, Count};
}

Melody melodyFor(Sound sound) {
    constexpr static Note boot[]{
        {960, 90}, {0, 65}, {960, 90}
    };
    constexpr static Note start[]{
        {988, 90}, {0, 18}, {1319, 110}, {0, 18}, {1568, 170},
        {0, 30}, {steadyBuzzer, 35}, {0, 30}, {steadyBuzzer, 60}
    };
    constexpr static Note finished[]{
        {1568, 110}, {0, 25}, {1319, 150}, {0, 35}, {steadyBuzzer, 65}
    };
    constexpr static Note fault[]{
        {880, 135}, {0, 45}, {1320, 135}, {0, 45}, {1760, 230}, {0, 250},
        {880, 135}, {0, 45}, {1320, 135}, {0, 45}, {1760, 230}
    };
    constexpr static Note test[]{
        {600, 180}, {0, 90}, {1000, 180}, {0, 90}, {1500, 180}
    };
    switch (sound) {
    case Sound::boot: return melodyOf(boot);
    case Sound::start: return melodyOf(start);
    case Sound::finished: return melodyOf(finished);
    case Sound::fault: return melodyOf(fault);
    case Sound::test: return melodyOf(test);
    case Sound::none: return {};
    }
    return {};
}

class Application {
public:
    Application(Journal& journal, const SavedCycle& saved, Sensors& sensors, bool watchdogReady, bool powerOn) :
        journal_(journal), sensors_(sensors), cycle_(saved), faults_(journal.faults()), watchdogReady_(watchdogReady),
        powerOn_(powerOn) {
        ui_.setTheme(cycle_.settings.theme);
        go(Page::boot);
    }

    void update() {
        const auto now = board::milliseconds();
        const auto inputs = sensors_.poll(now);
        auto action = ui_.takeAction();
        const auto before = cycle_.phase();
        const auto beforeNotice = cycle_.notice();
        const bool testing = test_.active();
        const bool manual = manual_.active();
        const auto heatBudget = sensors_.heatBudget(now, testing);
        // Diagnostics handle their own vent feedback. P02 always takes priority.
        if (inputs.overTemperature) {
            cancelTest(now);
            closeManual(now);
        }
        auto monitored = inputs;
        if (test_.active() || manual_.active()) monitored.ventFaults = 0;
        cycle_.update(now, monitored);
        if (manual_.active()) {
            const auto telemetry = hardware::telemetry();
            const auto& report = telemetry.vents;
            manual_.update(now, hardware::airflowReady(), hardware::ventsReached(), hardware::ventFaults(),
                           (report.exhaustClosed ? 1u : 0u) | (report.inletClosed ? 2u : 0u));
            reportManual(now, inputs, telemetry);
            // Manual control never heats.
            hardware::publish(manual_.outputs(), now, manual_.takeRestart());
        } else if (test_.active()) {
            test_.update(now, inputs, hardware::ventsReached(), hardware::airflowReady(), playing_ != Sound::test);
            if (test_.takeBuzzer()) play(Sound::test, now);
            if (!test_.active()) cycle_.stop();
            hardware::publish(test_.active() ? test_.outputs() : cycle_.outputs(now), now, false,
                              test_.heatRequested(inputs) && watchdogReady_ ? heatBudget : 0);
        } else {
            const bool heatingPermitted = watchdogReady_ && cycle_.phase() == Phase::drying &&
                                          heatBudget > 0 && hardware::airflowReady();
            const auto target = cycle_.settings.targetCelsius();
            const auto thermistor = sensors_.thermistorTenths();
            const auto th = static_cast<float>(thermistor) / 10.0f;
            const bool heat = heater_.demand(now, target, th, sensors_.values().chamberHundredths,
                                             heatingPermitted, cycle_.settings.precisionHeat);
            const auto targetTenths = static_cast<int>(target) * 10;
            const bool warmup = cycle_.phase() == Phase::drying && heatBudget > 0 &&
                                inputs.filteredChamberTenths <= targetTenths - 50 && thermistor <= targetTenths - 60;
            const bool energized = heatingPermitted && !inputs.ventFaults && heat && hardware::heaterActive();
            if (response_.update(now, inputs, energized, target)) {
                cycle_.thermistorFault(now);
                hardware::inhibitHeat();
            } else if (heatMonitor_.update(now, thermistor, energized)) {
                cycle_.thermostatFault(now);
                hardware::inhibitHeat();
            }
            hardware::publish(cycle_.outputs(now), now, false, cycle_.running() && heat ? heatBudget : 0, warmup);
        }

        if (cycle_.running()) sampleChart(inputs);
        if (cycle_.phase() != before || cycle_.notice() != beforeNotice) {
            checkpoint_ = true;
            if (cycle_.phase() == Phase::finished && cycle_.notice() == Notice::none) {
                action = Action::none;
                showFinished(now);
            } else if (cycle_.notice() != Notice::none) {
                action = Action::none;
                if (cycle_.notice() == Notice::lid) go(Page::lid);
                else {
                    recordFault(cycle_.notice(), now);
                    go(Page::fault);
                }
            }
        }
        if (page_ == Page::boot) {
            if (!bootStarted_) {
                bootAt_ = now;
                bootStarted_ = true;
                play(Sound::boot, now);
            }
            if (now - bootAt_ >= 450) {
                if (powerOn_ && cycle_.canStartOnPowerOn()) {
                    powerOnAt_ = now;
                    go(Page::powerOnWait);
                } else {
                    go(startupPage());
                }
            }
        }

        dispatch(action, now, inputs);
        // Leaving the page by any route, including an alert, ends manual control.
        if (manual_.active() && !manualPage(page_)) closeManual(now);
        if (page_ == Page::powerOnWait) {
            const auto elapsed = now - powerOnAt_;
            constexpr auto delayMs = powerOnCountdownSeconds * 1000;
            if (elapsed < delayMs) {
                ui_.updatePowerOnCountdown((delayMs - elapsed + 999) / 1000);
            } else {
                start(now, inputs, StartTrigger::powerOn);
                if (page_ == Page::powerOnWait) ui_.updatePowerOnCountdown(0);
            }
        } else if (page_ == Page::lid && cycle_.waitingForLid() && watchdogReady_ && heatBudget) {
            start(now, inputs, StartTrigger::lidClosed);
        }
        if (deferredSave_ && page_ != Page::sound && page_ != Page::display &&
            page_ != Page::custom && page_ != Page::durationPicker && page_ != Page::temperature && page_ != Page::spoolRotation) checkpoint_ = true;
        const bool rotating = testing || manual || cycle_.outputs(now).motor;
        if (!testing && !manual && journal_.needsPreparation() && now - prepareAt_ >= 5000) {
            prepareAt_ = now;
            hardware::inhibitHeat();
            hardware::stopMotorForFlash();
            if (!journal_.prepareNextPage() && !retrySave_) {
                retrySave_ = true;
                if (!faultPage(page_) && page_ != Page::lid && page_ != Page::finished) alert(Page::storageError, page_);
            }
        }
        const bool saveDue = checkpoint_ || (deferredSave_ && now - settingsChangedAt_ >= 750) || (retrySave_ ? now - saveAt_ >= 5000 :
                              (cycle_.running() && !cycle_.nonStop() && now - saveAt_ >= 30000));
        if (saveDue && (!rotating || journal_.canSaveWithoutErase())) {
            checkpoint_ = false;
            deferredSave_ = false;
            saveAt_ = now;
            const bool saved = save();
            if (!saved && !retrySave_ && !faultPage(page_) && page_ != Page::lid && page_ != Page::finished) {
                retrySave_ = true;
                alert(Page::storageError, page_);
            }
            retrySave_ = !saved;
        }

        updateSound(board::milliseconds());
        ui_.update(cycle_, sensors_.values());
        if (cycle_.settings.uartEnabled) {
            const auto& reading = sensors_.values();
            uart::update(now, {reading.chamberHundredths, reading.thermistorHundredths, inputs.humidityTenths,
                               reading.chamberValid, reading.thermistorValid, inputs.lidOpen, hardware::telemetry(),
                               cycle_.settings.targetCelsius(), cycle_.effectiveSeconds(), cycle_.phase()});
            if (uart::takeMessagesChanged() && page_ == Page::uartMessages) showUartMessages();
        }
        if (page_ == Page::selfTest) ui_.updateTest(test_);
        if (manualPage(page_)) ui_.updateManual(manual_);
        if (page_ == Page::graph) ui_.updateChart(currentHistory_, cycle_.settings.fahrenheit);
        const bool keepAwake = page_ == Page::boot || page_ == Page::powerOnWait || test_.active() ||
                               manual_.spoolRequested() || manual_.fanRequested() ||
                               cycle_.notice() != Notice::none || retrySave_ || faultPage(page_) ||
                               (page_ == Page::faultLog && faultPage(logReturn_)) ||
                               page_ == Page::lid || page_ == Page::waitForSensors || page_ == Page::testUnavailable ||
                               page_ == Page::manualUnavailable ||
                               (page_ == Page::selfTest && test_.hasFailure());
        screenIdle.update(now, sleepMinutes[cycle_.settings.displayTimeout], keepAwake);
        applyBacklight();
    }

private:
    void sampleChart(const Inputs& inputs) {
        const auto& values = sensors_.values();
        const auto elapsedSeconds = cycle_.elapsedSeconds();
        if (!chartClockSet_) {
            chartClockSet_ = true;
            chartOrigin_ = elapsedSeconds;
        }
        currentHistory_.add(elapsedSeconds - chartOrigin_, {
            values.chamberValid ? static_cast<std::int16_t>(values.chamberHundredths / 10) : ChartSample::missing,
            values.thermistorValid ? static_cast<std::int16_t>(values.thermistorHundredths / 10) : ChartSample::missing,
            inputs.humidityTenths < 0 ? ChartSample::missing : static_cast<std::int16_t>(inputs.humidityTenths)
        });
    }

    Page startupPage() const {
        return cycle_.phase() == Phase::recovery ? Page::recovery : Page::home;
    }

    static bool faultPage(Page page) {
        return page == Page::fault || page == Page::storageError || page == Page::tooHot ||
               page == Page::controlUnavailable;
    }

    void recordFault(Notice notice, std::uint32_t now) {
        screenIdle.wake(now);
        applyBacklight();
        const auto& values = sensors_.values();
        faults_.add(notice, values.thermistorValid ? values.thermistorHundredths / 10 : FaultHistory::noTemperature);
        if (!retrySave_) checkpoint_ = true;
        play(Sound::fault, now);
    }

    void go(Page page) {
        page_ = page;
        ui_.show(page_, cycle_, {&draft_, &faults_, &test_, &currentHistory_, &manual_,
                                 editProfile_ < savedProfileCount && cycle_.settings.filaments[editProfile_].exists(),
                                 logOffset_, namedProfiles_, choosingPowerOn_ && page_ == Page::presets,
                                 cycle_.settings.powerOnProfile == firstSavedProfile + editProfile_});
        if (page_ == Page::uartMessages) showUartMessages();
    }

    void showUartMessages() {
        char messages[uart::historyCapacity * (uart::messageCapacity + 1) + 1];
        auto* end = messages;
        for (unsigned i = 0; i < uart::messageCount(); ++i) {
            if (i) *end++ = '\n';
            const auto* message = uart::message(i);
            const auto length = std::strlen(message);
            std::memcpy(end, message, length);
            end += length;
        }
        *end = '\0';
        ui_.updateUartMessages(messages);
    }

    void alert(Page alertPage, Page returnPage) {
        alertReturn_ = returnPage;
        Notice code = Notice::none;
        switch (alertPage) {
        case Page::storageError: code = Notice::storage; break;
        case Page::controlUnavailable: code = Notice::controller; break;
        case Page::tooHot: code = Notice::overTemperature; break;
        default: break;
        }
        if (code != Notice::none) recordFault(code, board::milliseconds());
        go(alertPage);
    }

    void setNote() {
        const auto frequency = melody_.notes[noteIndex_].frequency;
        const auto volume = cycle_.notice() == Notice::overTemperature ? 100u :
                            playing_ == Sound::test && !cycle_.settings.volume ? 50u : cycle_.settings.volume;
        hal::buzzer::setVolume(volume);
        if (frequency == 0) hal::buzzer::setEnabled(false);
        else if (frequency == steadyBuzzer && volume == 100) hal::buzzer::setEnabled(true);
        else hal::buzzer::setTone(frequency == steadyBuzzer ? 1000 : frequency);
    }

    void play(Sound sound, std::uint32_t now) {
        const auto category = soundCategory(sound);
        if (cycle_.notice() != Notice::overTemperature && category &&
            (!(cycle_.settings.soundMask & category) || !cycle_.settings.volume)) return;
        if (playing_ == Sound::fault && sound != Sound::fault && sound != Sound::test) return;
        playing_ = sound;
        melody_ = melodyFor(sound);
        noteIndex_ = 0;
        noteAt_ = now;
        setNote();
    }

    void silence() {
        playing_ = Sound::none;
        hal::buzzer::setEnabled(false);
    }

    void updateSound(std::uint32_t now) {
        if (playing_ == Sound::none) return;
        const auto previous = noteIndex_;
        while (now - noteAt_ >= melody_.notes[noteIndex_].duration) {
            noteAt_ += melody_.notes[noteIndex_].duration;
            if (++noteIndex_ == melody_.count) {
                if (cycle_.notice() == Notice::overTemperature) play(Sound::fault, now);
                else silence();
                return;
            }
        }
        if (noteIndex_ != previous) setNote();
    }

    bool save() {
        // Internal flash operations can stall instruction fetch and interrupts.
        hardware::inhibitHeat();
        return journal_.save(cycle_.snapshot(), faults_);
    }

    void saveAndRestart(const SavedCycle& saved, const FaultHistory& faults, Page returnPage) {
        hardware::inhibitHeat();
        if (!journal_.save(saved, faults)) {
            alert(Page::storageError, returnPage);
            return;
        }
        hardware::emergencyOff();
        silence();
        board::restart();
    }

    void start(std::uint32_t now, const Inputs& inputs, StartTrigger trigger = StartTrigger::manual) {
        if (test_.active() || manual_.active()) return;
        const auto previous = cycle_;
        const auto returnPage = startupPage();
        if (!watchdogReady_) {
            alert(Page::controlUnavailable, returnPage);
            return;
        }
        const bool automatic = trigger != StartTrigger::manual;
        switch (cycle_.start(now, inputs, trigger)) {
        case StartResult::unavailable:
            if (cycle_.notice() == Notice::exhaust || cycle_.notice() == Notice::inlet) go(Page::fault);
            return;
        case StartResult::finished:
            hardware::publish(cycle_.outputs(now), now);
            showFinished(now);
            return;
        case StartResult::closeLid:
            if (!automatic) alert(Page::lid, returnPage);
            return;
        case StartResult::tooHot: alert(Page::tooHot, returnPage); return;
        case StartResult::waitingForSensors:
            if (!automatic) alert(Page::waitForSensors, returnPage);
            return;
        case StartResult::started: break;
        }
        hardware::inhibitHeat();
        hardware::stopMotorForFlash();
        if (!journal_.prepareNextPage() || !save()) {
            cycle_ = previous;
            if (trigger == StartTrigger::lidClosed) cycle_.acknowledge();
            alert(Page::storageError, returnPage);
            return;
        }
        checkpoint_ = false;
        deferredSave_ = false;
        saveAt_ = now;
        retrySave_ = false;
        const auto outputNow = board::milliseconds();
        hardware::publish(cycle_.outputs(outputNow), outputNow, true);
        go(Page::home);
        if (previous.phase() == Phase::idle ||
            (trigger == StartTrigger::powerOn && cycle_.settings.powerOnProfile != powerOnLast)) {
            currentHistory_.clear();
            chartClockSet_ = false;
            play(Sound::start, outputNow);
        }
        // Automatic lid resume continues the same program and P03 history.
        if (trigger != StartTrigger::lidClosed) {
            heatMonitor_.reset();
            response_ = {};
        }
    }

    void showFinished(std::uint32_t now) {
        checkpoint_ = true;
        go(Page::finished);
        play(Sound::finished, now);
    }

    void stop(std::uint32_t now, bool chime = true) {
        const bool active = cycle_.cycleExists();
        cycle_.stop();
        hardware::publish(cycle_.outputs(now), now);
        checkpoint_ = true;
        go(Page::home);
        if (active && chime) play(Sound::finished, now);
    }

    void confirm(std::uint32_t now, const Inputs& inputs) {
        switch (page_) {
        case Page::start:
        case Page::recovery: start(now, inputs); break;
        case Page::powerOnWait: go(startupPage()); break;
        case Page::stop: stop(now); break;
        case Page::profileProgram:
            profileNameReturn_ = page_;
            go(Page::profileName);
            break;
        case Page::profileLimit:
            go(Page::presets);
            break;
        case Page::deleteProfile:
            cycle_.deleteProfile(editProfile_);
            checkpoint_ = true;
            go(Page::presets);
            break;
        case Page::unlock:
            if (!cycle_.cycleExists()) cycle_.settings.setHighTemperature(true);
            go(Page::temperatureLimit);
            break;
        case Page::uartRestart: {
            auto saved = cycle_.snapshot();
            saved.settings.uartEnabled = !saved.settings.uartEnabled;
            saveAndRestart(saved, faults_, Page::experimental);
            break;
        }
        case Page::reset:
            if (cycle_.settings.uartEnabled) {
                saveAndRestart({}, {}, Page::settings);
                break;
            }
            cycle_.restoreDefaults();
            faults_ = {};
            currentHistory_.clear();
            if (playing_ != Sound::none) silence();
            hardware::publish(cycle_.outputs(now), now, true);
            checkpoint_ = true;
            go(Page::settings);
            break;
        case Page::lid:
            if (cycle_.waitingForLid()) stop(now);
            else go(alertReturn_);
            break;
        case Page::fault:
            if (cycle_.notice() == Notice::overTemperature) silence();
            if (cycle_.notice() == Notice::thermostat) {
                stop(now, false);
                break;
            }
            [[fallthrough]];
        case Page::finished:
            cycle_.acknowledge();
            go(Page::home);
            break;
        case Page::storageError:
        case Page::controlUnavailable:
        case Page::tooHot:
        case Page::waitForSensors:
        case Page::testUnavailable:
        case Page::manualUnavailable: go(alertReturn_); break;
        default: break;
        }
    }

    void back(std::uint32_t now) {
        switch (page_) {
        case Page::presets:
            choosingPowerOn_ = false;
            go(presetReturn_);
            break;
        case Page::durationPicker: go(durationReturn_); break;
        case Page::temperature:
        case Page::custom: go(customReturn_); break;
        case Page::profileName: go(profileNameReturn_); break;
        case Page::profileLimit: go(Page::presets); break;
        case Page::profileProgram: go(Page::presets); break;
        case Page::spoolRotation:
        case Page::fanControl: go(Page::options); break;
        case Page::deleteProfile: go(Page::profileName); break;
        case Page::unlock: go(Page::temperatureLimit); break;
        case Page::temperatureLimit:
        case Page::uartMessages:
        case Page::uartRestart: go(Page::experimental); break;
        case Page::graph: go(graphReturn_); break;
        case Page::faultLog: go(logReturn_); break;
        case Page::selfTest:
            cancelTest(now);
            go(Page::diagnostics);
            break;
        case Page::manualControl:
            closeManual(now);
            go(Page::diagnostics);
            break;
        case Page::manualFan:
        case Page::manualSpool:
        case Page::manualVents: go(Page::manualControl); break;
        case Page::sound:
        case Page::experimental:
        case Page::display:
        case Page::powerOnSettings:
        case Page::about:
        case Page::reset:
        case Page::units:
        case Page::diagnostics: go(Page::settings); break;
        case Page::recovery: stop(now); break;
        case Page::powerOnWait: go(startupPage()); break;
        default: go(Page::home); break;
        }
    }

    Filament selectedProgram() const {
        const auto program = cycle_.settings.program();
        return {{}, program.temperature, program.minutes, program.humidity, program.humidityHoldMinutes};
    }

    void restrictDraft() {
        const auto limit = cycle_.settings.temperatureLimit();
        if (draft_.temperature > limit) draft_.temperature = limit;
    }

    bool applyDraft() {
        if (!cycle_.optionsEditable()) return false;
        const auto selected = selectedProgram();
        if (selected.temperature == draft_.temperature && selected.minutes == draft_.minutes &&
            selected.humidity == draft_.humidity && selected.humidityHoldMinutes == draft_.humidityHoldMinutes) return false;
        cycle_.selectCustom(draft_.temperature, draft_.minutes, draft_.humidity, draft_.humidityHoldMinutes);
        return true;
    }

    void deferSave(std::uint32_t now) {
        settingsChangedAt_ = now;
        deferredSave_ = true;
    }

    void updateProgram(std::uint32_t now) {
        if ((page_ == Page::custom || page_ == Page::temperature ||
             (page_ == Page::durationPicker && durationReturn_ == Page::custom)) && applyDraft()) deferSave(now);
        ui_.updateCustom(draft_, cycle_.settings.fahrenheit);
    }

    void editNamed(unsigned index) {
        if (!cycle_.optionsEditable() || !cycle_.settings.filaments[index].exists()) return;
        editProfile_ = index;
        draft_ = cycle_.settings.filaments[index];
        humidityDraft_ = draft_.humidity ? draft_.humidity : 20;
        restrictDraft();
        go(Page::profileProgram);
    }

    void saveCurrentProfile() {
        if (!cycle_.optionsEditable() || page_ != Page::presets || !namedProfiles_ || choosingPowerOn_) return;
        for (unsigned i = 0; i < savedProfileCount; ++i) {
            if (cycle_.settings.filaments[i].exists()) continue;
            editProfile_ = i;
            profileNameReturn_ = Page::presets;
            draft_ = selectedProgram();
            go(Page::profileName);
            return;
        }
        go(Page::profileLimit);
    }

    void storeNamed(std::uint32_t now) {
        const auto previous = cycle_;
        if (!cycle_.saveProfile(editProfile_, draft_)) return;
        hardware::inhibitHeat();
        hardware::stopMotorForFlash();
        if (!journal_.prepareNextPage() || !save()) {
            cycle_ = previous;
            alert(Page::storageError, page_);
            return;
        }
        checkpoint_ = false;
        retrySave_ = false;
        deferredSave_ = false;
        saveAt_ = now;
        namedProfiles_ = true;
        go(Page::presets);
    }

    void continueProfile(std::uint32_t now) {
        if (page_ != Page::profileName || editProfile_ >= savedProfileCount) return;
        const char* name = ui_.profileNameDraft();
        while (*name == ' ') ++name;
        auto length = std::strlen(name);
        while (length && name[length - 1] == ' ') --length;
        if (!length) {
            ui_.showMissingProfileName();
            return;
        }
        std::memset(draft_.name, 0, sizeof draft_.name);
        std::memcpy(draft_.name, name, length <= profileNameLength ? length : profileNameLength);
        storeNamed(now);
    }

    void changePowerOnProfile(unsigned profile) {
        const bool changed = cycle_.settings.powerOnProfile != profile;
        if (!cycle_.settings.setPowerOnProfile(profile)) return;
        if (changed) checkpoint_ = true;
        choosingPowerOn_ = false;
        go(Page::powerOnSettings);
    }

    void startTest(TestItem item, std::uint32_t now) {
        if (test_.active()) return;
        if (cycle_.cycleExists()) {
            alert(Page::testUnavailable, page_);
            return;
        }
        if (!watchdogReady_ && (item == TestItem::heater || item == TestItem::count)) {
            alert(Page::controlUnavailable, page_);
            return;
        }
        cycle_.setManualFan(0, false);
        test_.start(item, now);
        hardware::publish(test_.outputs(), now, true);
        if (test_.takeBuzzer()) play(Sound::test, now);
        go(Page::selfTest);
    }

    void cancelTest(std::uint32_t now) {
        if (!test_.active()) return;
        test_.cancel();
        if (playing_ == Sound::test) silence();
        cycle_.stop();
        hardware::publish(cycle_.outputs(now), now);
    }

    void openManual(std::uint32_t now) {
        if (page_ != Page::diagnostics) return;
        if (cycle_.cycleExists()) {
            alert(Page::manualUnavailable, page_);
            return;
        }
        cancelTest(now);
        cycle_.setManualFan(0, false);
        manual_.open();
        rpmWindowAt_ = 0;
        hardware::publish(manual_.outputs(), now, true);
        go(Page::manualControl);
    }

    void closeManual(std::uint32_t now) {
        if (!manual_.active()) return;
        manual_.close();
        // A full stop, as after a component test: it returns the vents to the idle position and
        // resets the whole cycle state. Known issue: this also clears an armed non-stop run, so
        // the next Start is a normal timed or humidity run unless Non-stop is enabled again.
        cycle_.stop();
        hardware::publish(cycle_.outputs(now), now);
    }

    // The fan tachometer gives two pulses per revolution; measure over half a second.
    void reportManual(std::uint32_t now, const Inputs& inputs, const hardware::Telemetry& telemetry) {
        constexpr std::uint32_t windowMs = 500;
        constexpr unsigned pulsesPerRevolution = 2;
        auto readings = manual_.readings();
        if (!rpmWindowAt_) {
            rpmWindowAt_ = now;
            rpmCaptures_ = telemetry.fanCaptures;
        } else if (now - rpmWindowAt_ >= windowMs) {
            const auto interval = now - rpmWindowAt_;
            const auto pulses = telemetry.fanCaptures - rpmCaptures_;
            readings.fanRpm = static_cast<int>((pulses * (60000u / pulsesPerRevolution) + interval / 2) / interval);
            rpmWindowAt_ = now;
            rpmCaptures_ = telemetry.fanCaptures;
        }
        readings.lidOpen = inputs.lidOpen;
        readings.ventClosed[0] = telemetry.vents.exhaustClosed;
        readings.ventClosed[1] = telemetry.vents.inletClosed;
        readings.ventDrive[0] = telemetry.exhaustDrive;
        readings.ventDrive[1] = telemetry.inletDrive;
        manual_.report(readings);
    }

    static bool manualPage(Page page) {
        return page == Page::manualControl || page == Page::manualFan || page == Page::manualSpool ||
               page == Page::manualVents;
    }

    void openManualPage(Page page) {
        if (page_ == Page::manualControl && manual_.active()) go(page);
    }

    void manualCommand(Action action, std::uint32_t now) {
        if (!manualPage(page_) || !manual_.active()) return;
        switch (action) {
        case Action::manualFanOn: manual_.fan(true, now); break;
        case Action::manualFanOff: manual_.fan(false, now); break;
        case Action::manualFanSpeed:
            manual_.setFanDuty(ManualControl::minFanDuty + ui_.sliderValue() * ManualControl::fanDutyStep);
            return;
        case Action::spoolReverse: manual_.spool(SpoolCommand::reverse, now); break;
        case Action::spoolStop: manual_.spool(SpoolCommand::stop, now); break;
        case Action::spoolForward: manual_.spool(SpoolCommand::forward, now); break;
        case Action::manualSpeed:
            manual_.setSpeed(minRotationSpeed + ui_.sliderValue() * rotationSpeedStep, cycle_.settings.rotationLimit());
            return;
        case Action::exhaustOpen: manual_.vent(1, VentTarget::open, now); break;
        case Action::exhaustClose: manual_.vent(1, VentTarget::closed, now); break;
        case Action::inletOpen: manual_.vent(2, VentTarget::open, now); break;
        case Action::inletClose: manual_.vent(2, VentTarget::closed, now); break;
        default: return;
        }
        // Send a vent command now, so its report delay runs from when the drive actually changes.
        if (action == Action::exhaustOpen || action == Action::exhaustClose || action == Action::inletOpen ||
            action == Action::inletClose) {
            hardware::publish(manual_.outputs(), now, manual_.takeRestart());
        }
        go(page_);
    }

    void dispatch(Action action, std::uint32_t now, const Inputs& inputs) {
        const auto index = static_cast<unsigned>(action);
        const auto first = static_cast<unsigned>(Action::presetBase);
        const auto edit = static_cast<unsigned>(Action::profileEditBase);
        const auto test = static_cast<unsigned>(Action::testBase);
        if (index >= first && index - first < firstSavedProfile + savedProfileCount) {
            if (page_ != Page::presets) return;
            if (choosingPowerOn_) {
                changePowerOnProfile(index - first);
                return;
            }
            const auto previous = cycle_.settings.profile;
            cycle_.selectProfile(index - first);
            if (cycle_.settings.profile != previous) checkpoint_ = true;
            if (cycle_.settings.profile == index - first) go(Page::home);
            return;
        }
        if (index >= edit && index - edit < savedProfileCount) {
            if (page_ == Page::presets) editNamed(index - edit);
            return;
        }
        if (index >= test && index - test <= SelfTest::count) {
            if (index - test == SelfTest::count) go(Page::selfTest);
            else startTest(static_cast<TestItem>(index - test), now);
            return;
        }
        switch (action) {
        case Action::home: go(Page::home); break;
        case Action::options: go(Page::options); break;
        case Action::settings: go(Page::settings); break;
        case Action::powerOnSettings: go(Page::powerOnSettings); break;
        case Action::powerOnOff: changePowerOnProfile(powerOnOff); break;
        case Action::powerOnLast: changePowerOnProfile(powerOnLast); break;
        case Action::choosePowerOnProfile:
            choosingPowerOn_ = true;
            presetReturn_ = Page::powerOnSettings;
            namedProfiles_ = cycle_.settings.powerOnProfile >= firstSavedProfile &&
                             cycle_.settings.hasProfile(cycle_.settings.powerOnProfile);
            go(Page::presets);
            break;
        case Action::presets:
            if (!cycle_.optionsEditable()) break;
            choosingPowerOn_ = false;
            presetReturn_ = page_;
            namedProfiles_ = cycle_.settings.named();
            go(Page::presets);
            break;
        case Action::builtInProfiles:
        case Action::myProfiles:
            if (page_ == Page::presets) {
                namedProfiles_ = action == Action::myProfiles;
                go(Page::presets);
            }
            break;
        case Action::editTemperature:
        case Action::editCustom:
            if (cycle_.optionsEditable()) {
                customReturn_ = page_;
                draft_ = selectedProgram();
                humidityDraft_ = draft_.humidity ? draft_.humidity : 20;
                go(action == Action::editTemperature ? Page::temperature : Page::custom);
            }
            break;
        case Action::saveCurrentProfile: saveCurrentProfile(); break;
        case Action::continueProfile: continueProfile(now); break;
        case Action::deleteProfile: go(Page::deleteProfile); break;
        case Action::setTemperature:
            draft_.temperature = customTemperatureMin + ui_.sliderValue() * customTemperatureStep;
            updateProgram(now);
            break;
        case Action::chooseDuration:
            durationReturn_ = page_;
            go(Page::durationPicker);
            break;
        case Action::shorterTime:
        case Action::longerTime:
        case Action::time8h:
        case Action::time24h:
        case Action::time48h:
        case Action::time72h:
        case Action::time96h:
            if (action == Action::shorterTime) {
                if (draft_.minutes > customTimeStepMinutes) draft_.minutes -= customTimeStepMinutes;
            } else if (action == Action::longerTime) {
                if (draft_.minutes < customTimeMaxMinutes) draft_.minutes += customTimeStepMinutes;
            } else {
                constexpr unsigned hours[]{8, 24, 48, 72, 96};
                draft_.minutes = hours[index - static_cast<unsigned>(Action::time8h)] * 60;
            }
            if (draft_.humidityHoldMinutes >= draft_.minutes) {
                draft_.humidityHoldMinutes = draft_.minutes - customTimeStepMinutes;
            }
            updateProgram(now);
            break;
        case Action::setHumidityHold:
            draft_.humidityHoldMinutes = ui_.sliderValue() * customTimeStepMinutes;
            updateProgram(now);
            break;
        case Action::setHumidity:
            draft_.humidity = humidityDraft_ = ui_.sliderValue();
            updateProgram(now);
            break;
        case Action::timedMode:
        case Action::humidityMode: {
            const auto humidity = action == Action::timedMode ? 0u : humidityDraft_;
            if (humidity != draft_.humidity) {
                draft_.humidity = humidity;
                if (!humidity) draft_.humidityHoldMinutes = 0;
                if (page_ == Page::custom && applyDraft()) deferSave(now);
                go(page_);
            }
            break;
        }
        case Action::back: back(now); break;
        case Action::start:
            if (cycle_.nonStop() || cycle_.settings.filamentReminder) go(Page::start);
            else start(now, inputs);
            break;
        case Action::pause:
            cycle_.pause(now);
            hardware::publish(cycle_.outputs(now), now);
            checkpoint_ = true;
            go(cycle_.phase() == Phase::finished ? Page::finished : Page::home);
            break;
        case Action::resume: start(now, inputs); break;
        case Action::stop: go(Page::stop); break;
        case Action::confirm: confirm(now, inputs); break;
        case Action::units: go(Page::units); break;
        case Action::celsius:
        case Action::fahrenheit:
            cycle_.settings.fahrenheit = action == Action::fahrenheit;
            checkpoint_ = true;
            go(Page::settings);
            break;
        case Action::rotate:
            if (cycle_.optionsEditable()) go(Page::spoolRotation);
            break;
        case Action::rotationOff:
        case Action::rotationContinuous:
        case Action::rotationInterval: {
            if (!cycle_.optionsEditable() || page_ != Page::spoolRotation) break;
            const auto mode = action == Action::rotationOff ? Rotation::off :
                              (action == Action::rotationContinuous ? Rotation::continuous : Rotation::interval);
            if (mode != cycle_.settings.rotation) {
                cycle_.settings.rotation = mode;
                checkpoint_ = true;
                go(Page::spoolRotation);
            }
            break;
        }
        case Action::rotationSpeed:
        case Action::rotationRuns:
            if (!cycle_.optionsEditable() || page_ != Page::spoolRotation) break;
            if (action == Action::rotationSpeed) {
                cycle_.settings.rotationSpeed = minRotationSpeed + ui_.sliderValue() * rotationSpeedStep;
            } else {
                cycle_.settings.rotationRuns = ui_.sliderValue();
            }
            deferSave(now);
            break;
        case Action::lid:
            if (cycle_.cycleExists()) break;
            cycle_.settings.lidDetection = !cycle_.settings.lidDetection;
            checkpoint_ = true;
            break;
        case Action::filamentReminder:
            cycle_.settings.filamentReminder = !cycle_.settings.filamentReminder;
            checkpoint_ = true;
            break;
        case Action::fanControl:
            if (cycle_.manualFanAvailable()) go(Page::fanControl);
            break;
        case Action::manualFan: cycle_.setManualFan(ui_.sliderValue(), inputs.lidOpen); break;
        case Action::sound: go(Page::sound); break;
        case Action::soundBoot:
        case Action::soundStart:
        case Action::soundStop:
        case Action::soundError:
            cycle_.settings.soundMask ^= 1u << (index - static_cast<unsigned>(Action::soundBoot));
            if (playing_ != Sound::none && !(cycle_.settings.soundMask & soundCategory(playing_))) silence();
            checkpoint_ = true;
            go(Page::sound);
            break;
        case Action::volume:
            cycle_.settings.volume = ui_.sliderValue() * 10;
            if (!cycle_.settings.volume && playing_ != Sound::none) silence();
            deferSave(now);
            ui_.updateVolume(cycle_.settings.volume);
            break;
        case Action::display: go(Page::display); break;
        case Action::displayTimeout:
            cycle_.settings.displayTimeout = ui_.sliderValue();
            deferSave(now);
            break;
        case Action::themeDefault:
        case Action::themeAmber:
        case Action::themeJade:
        case Action::themePaper: {
            const unsigned theme = action == Action::themeAmber ? 1u : action == Action::themeJade ? 2u :
                                   action == Action::themePaper ? 3u : 0u;
            if (page_ != Page::display || cycle_.settings.theme == theme) break;
            cycle_.settings.theme = theme;
            ui_.setTheme(theme);
            go(Page::display);
            deferSave(now);
            break;
        }
        case Action::experimental: go(Page::experimental); break;
        case Action::fastRotation:
            if (!cycle_.optionsEditable()) break;
            cycle_.settings.setFastRotation(!cycle_.settings.fastRotation);
            checkpoint_ = true;
            go(Page::experimental);
            break;
        case Action::nonStop:
            cycle_.setNonStop(!cycle_.nonStop());
            go(Page::experimental);
            break;
        case Action::precisionHeat:
            if (cycle_.cycleExists()) break;
            cycle_.settings.precisionHeat = !cycle_.settings.precisionHeat;
            checkpoint_ = true;
            go(Page::experimental);
            break;
        case Action::temperatureLimit: go(Page::temperatureLimit); break;
        case Action::uartToggle: go(Page::uartRestart); break;
        case Action::uartMessages: go(Page::uartMessages); break;
        case Action::changeLimit:
            if (!cycle_.cycleExists() && cycle_.settings.highTemperature) {
                cycle_.settings.setHighTemperature(false);
                go(Page::temperatureLimit);
            } else if (!cycle_.cycleExists()) {
                go(Page::unlock);
            }
            break;
        case Action::allTests: startTest(TestItem::count, now); break;
        case Action::manualControl: openManual(now); break;
        case Action::manualFanPage: openManualPage(Page::manualFan); break;
        case Action::manualSpoolPage: openManualPage(Page::manualSpool); break;
        case Action::manualVentsPage: openManualPage(Page::manualVents); break;
        case Action::spoolReverse:
        case Action::spoolStop:
        case Action::spoolForward:
        case Action::manualSpeed:
        case Action::exhaustOpen:
        case Action::exhaustClose:
        case Action::inletOpen:
        case Action::inletClose:
        case Action::manualFanOn:
        case Action::manualFanOff:
        case Action::manualFanSpeed: manualCommand(action, now); break;
        case Action::testPassed:
        case Action::testFailed:
            test_.confirm(now, action == Action::testPassed);
            if (!test_.active()) {
                cycle_.stop();
                hardware::publish(cycle_.outputs(now), now);
            }
            break;
        case Action::faultLog:
            logReturn_ = page_;
            logOffset_ = 0;
            go(Page::faultLog);
            break;
        case Action::nextLog:
            if (logOffset_ + faultRowsPerPage < faults_.size()) logOffset_ += faultRowsPerPage;
            go(Page::faultLog);
            break;
        case Action::previousLog:
            if (logOffset_ >= faultRowsPerPage) logOffset_ -= faultRowsPerPage;
            go(Page::faultLog);
            break;
        case Action::coolFan:
            if (cycle_.notice() == Notice::thermostat) {
                stop(now, false);
                go(Page::fanControl);
            }
            break;
        case Action::graph:
            if (!cycle_.cycleExists() && !currentHistory_.size()) break;
            graphReturn_ = page_;
            go(Page::graph);
            break;
        case Action::about: go(Page::about); break;
        case Action::reset: go(Page::reset); break;
        case Action::diagnostics: go(Page::diagnostics); break;
        case Action::chamber: go(Page::chamber); break;
        default: break;
        }
    }

    Journal& journal_;
    Sensors& sensors_;
    Cycle cycle_;
    FaultHistory faults_;
    const bool watchdogReady_;
    const bool powerOn_;
    HeaterResponse response_;
    HeatMonitor heatMonitor_;
    SelfTest test_;
    ManualControl manual_;
    std::uint32_t rpmWindowAt_ = 0;
    std::uint32_t rpmCaptures_ = 0;
    History currentHistory_;
    HeatControl heater_;
    Ui ui_;
    Page page_ = Page::boot;
    Page presetReturn_ = Page::home;
    Page alertReturn_ = Page::home;
    Page customReturn_ = Page::home;
    Page profileNameReturn_ = Page::presets;
    Page logReturn_ = Page::settings;
    Page durationReturn_ = Page::custom;
    Page graphReturn_ = Page::diagnostics;
    Filament draft_{};
    unsigned editProfile_ = savedProfileCount;
    unsigned humidityDraft_ = 20;
    bool namedProfiles_ = false;
    bool choosingPowerOn_ = false;
    unsigned logOffset_ = 0;
    unsigned chartOrigin_ = 0;
    bool chartClockSet_ = false;
    Sound playing_ = Sound::none;
    Melody melody_{};
    unsigned noteIndex_ = 0;
    std::uint32_t bootAt_ = 0;
    std::uint32_t powerOnAt_ = 0;
    std::uint32_t noteAt_ = 0;
    std::uint32_t saveAt_ = 0;
    std::uint32_t prepareAt_ = 0;
    std::uint32_t settingsChangedAt_ = 0;
    bool deferredSave_ = false;
    bool bootStarted_ = false;
    bool checkpoint_ = false;
    bool retrySave_ = false;
};

}  // namespace
}  // namespace h1::cold

extern "C" void firmwareTick(std::uint32_t now) {
    h1::cold::hardware::tick(now);
}

extern "C" void firmwareFault() {
    h1::cold::hardware::emergencyOff();
    h1::hal::buzzer::setEnabled(false);
    h1::board::setBacklight(true);
}

extern "C" void runFirmware() {
    using namespace h1;
    using namespace h1::cold;

    Journal journal;
    const auto saved = journal.load();
    const bool startUart = saved.settings.uartEnabled;
    if (startUart) uart::preparePins();
    hardware::initialize();
    hal::buzzer::initialize();
    board::initializeDisplay();
    board::I2cBus touchBus(6, 7);
    board::Touchscreen touchscreen(touchBus);
    board::I2cBus chamberBus(10, 11);
    HumiditySensor chamber(chamberBus, board::milliseconds());
    Sensors sensors(chamber);

    initializeLvgl(touchscreen);
    const bool powerOn = board::takePowerOnReset();
    const bool watchdogReady = board::startWatchdog();
    if (startUart) uart::initialize();
    Application app(journal, saved, sensors, watchdogReady, powerOn);
    for (;;) {
        app.update();
        lv_timer_handler();
        if (watchdogReady) board::feedWatchdog();
        board::delay(5);
    }
}


extern "C" [[noreturn]] void Default_Handler();

extern "C" std::uint32_t firmwareUiMilliseconds() {
    return h1::board::milliseconds();
}

extern "C" void firmwareUiFault() {
    Default_Handler();
}
