#pragma once

#include "storage.hpp"

namespace h1::cold {

// Count only observed heater-on time, excluding interlocks and missed samples.
class HeaterResponse {
public:
    bool update(std::uint32_t now, const Inputs& in, bool energized, unsigned target);
private:
    bool active_ = false;
    bool belowAir_ = false;
    std::uint32_t last_ = 0;
    unsigned lowMs_ = 0;
    unsigned flatMs_ = 0;
    int baseline_ = 0;
};

class HeatMonitor {
public:
    bool update(std::uint32_t now, int heaterTenths, bool energized);
    void reset() { *this = {}; }

private:
    bool observed_ = false;
    bool tracking_ = false;
    int initial_ = 0;
    int peak_ = 0;
    int recoveryBaseline_ = 0;
    std::uint32_t recoveryAt_ = 0;
    std::uint32_t lastEnergized_ = 0;
};

class HomeTemperature {
public:
    int update(std::uint32_t now, std::uint32_t sampleAt, int heaterHundredths,
               unsigned targetCelsius, bool drying, bool valid);

private:
    struct Sample {
        int hundredths = 0;
        std::uint32_t at = 0;
    };

    // The heater sensor is sampled every 200 ms.
    std::array<Sample, 5> samples_{};
    unsigned sampleCount_ = 0;
    int sum_ = 0;
    int displayed_ = 0;
    std::uint32_t displayedAt_ = 0;
};

class ScreenIdle {
public:
    void wake(std::uint32_t now) { lastUse_ = now; off_ = false; }
    bool update(std::uint32_t now, unsigned timeoutMinutes, bool keepAwake);
    bool touch(std::uint32_t now, bool down);
    bool off() const { return off_; }

private:
    std::uint32_t lastUse_ = 0;
    bool off_ = false;
    bool keptAwake_ = false;
    bool swallowing_ = false;
    bool held_ = false;
    unsigned releases_ = 0;
};

struct ChartSample {
    static constexpr std::int16_t missing = INT16_MIN;
    std::int16_t chamber = missing;
    std::int16_t heater = missing;
    std::int16_t humidity = missing;
};

class History {
public:
    static constexpr unsigned capacity = 96;
    void clear() { count_ = 0; interval_ = 30; }
    void add(std::uint32_t elapsedSeconds, ChartSample sample);
    unsigned size() const { return count_; }
    unsigned intervalSeconds() const { return interval_; }
    const ChartSample& operator[](unsigned index) const { return samples_[index]; }

private:
    std::array<ChartSample, capacity> samples_{};
    unsigned count_ = 0;
    std::uint32_t interval_ = 30;
    std::uint32_t at_ = 0;
};

enum class TestItem : unsigned { exhaust, inlet, fan, heater, rotation, buzzer, sensors, count };
enum class TestResult : unsigned { pending, running, passed, failed, manual, skipped };

class SelfTest {
public:
    static constexpr unsigned count = static_cast<unsigned>(TestItem::count);
    void start(TestItem item, std::uint32_t now);
    void update(std::uint32_t now, const Inputs& inputs, unsigned ventsReached, bool airflow, bool soundDone);
    void confirm(std::uint32_t now, bool passed);
    void cancel();
    Outputs outputs() const;
    bool heatRequested(const Inputs& inputs) const;
    bool takeBuzzer();
    TestResult result(TestItem item) const { return results_[static_cast<unsigned>(item)]; }
    TestItem item() const { return item_; }
    bool active() const { return item_ != TestItem::count; }
    bool hasFailure() const;
    bool full() const { return full_; }
    const char* detail() const { return detail_; }

private:
    void next(std::uint32_t now, TestResult result, const char* detail);
    std::array<TestResult, count> results_{};
    TestItem item_ = TestItem::count;
    std::uint32_t since_ = 0;
    const char* detail_ = "";
    int baseline_ = 0;
    bool full_ = false;
    bool closing_ = false;
    bool baselineSet_ = false;
    bool playBuzzer_ = false;
};

enum class SpoolCommand : unsigned { stop, forward, reverse };
enum class SpoolStatus : unsigned { stopped, turning, timedOut };
enum class FanStatus : unsigned { off, starting, running, noFeedback, timedOut };
enum class VentStatus : unsigned { closed, notClosed, moving, open, failed };

// Live sensor data shown on the manual control pages.
struct ManualReadings {
    int fanRpm = -1; // Negative until the first measurement window completes.
    bool lidOpen = false;
    bool ventClosed[2]{};
    VentTarget ventDrive[2]{VentTarget::hold, VentTarget::hold};
};

// Direct control of the spool drive and vents from Diagnostics while no cycle exists.
// The fan and spool run independently; the heater stays off.
class ManualControl {
public:
    // Both the fan and the spool stop by themselves after ten minutes.
    static constexpr std::uint32_t spoolLimitMs = 10u * 60u * 1000u;
    static constexpr std::uint32_t fanTimeoutMs = 3000;
    static constexpr unsigned minFanDuty = 10;
    static constexpr unsigned maxFanDuty = 100;
    static constexpr unsigned fanDutyStep = 10;
    // A new vent move cannot be reached sooner than VentDrive's 300 ms settling time.
    static constexpr std::uint32_t ventReportDelayMs = 50;

    void open() { *this = {}; active_ = true; }
    void close() { *this = {}; }
    bool active() const { return active_; }
    void fan(bool on, std::uint32_t now);
    void setFanDuty(unsigned percent);
    void spool(SpoolCommand command, std::uint32_t now);
    void setSpeed(unsigned percent, unsigned limit);
    void vent(unsigned mask, VentTarget target, std::uint32_t now);
    void update(std::uint32_t now, bool airflow, unsigned reached, unsigned faults, unsigned closedMask);
    // True once after a repeated vent command, so the vent drive retries from the start.
    bool takeRestart();
    Outputs outputs() const;
    SpoolCommand spoolCommand() const { return command_; }
    SpoolStatus spoolStatus() const { return spool_; }
    bool fanRequested() const { return fanOn_; }
    FanStatus fanStatus() const { return fan_; }
    unsigned fanDuty() const { return fanDuty_; }
    unsigned speed() const { return speed_; }
    bool spoolRequested() const { return command_ != SpoolCommand::stop; }
    unsigned ventMask() const { return ventMask_; }
    VentTarget ventTarget() const { return ventTarget_; }
    VentStatus ventStatus(unsigned index) const;
    void report(const ManualReadings& readings) { readings_ = readings; }
    const ManualReadings& readings() const { return readings_; }

private:
    bool active_ = false;
    bool restart_ = false;
    SpoolCommand command_ = SpoolCommand::stop;
    SpoolStatus spool_ = SpoolStatus::stopped;
    bool fanOn_ = false;
    FanStatus fan_ = FanStatus::off;
    // Matches the fan's normal drying duty.
    unsigned fanDuty_ = 90;
    std::uint32_t fanSince_ = 0;
    unsigned speed_ = maxRotationSpeed;
    std::uint32_t spoolSince_ = 0;
    std::uint32_t airflowAt_ = 0;
    unsigned ventMask_ = 0;
    VentTarget ventTarget_ = VentTarget::hold;
    std::uint32_t ventSince_ = 0;
    bool ventReported_ = false;
    unsigned reached_ = 0;
    unsigned faults_ = 0;
    unsigned closed_ = 0;
    ManualReadings readings_{};
};

}  // namespace h1::cold
