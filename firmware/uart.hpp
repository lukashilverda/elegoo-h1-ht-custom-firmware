#pragma once

#include "cold_outputs.hpp"

namespace h1::cold::uart {

inline constexpr unsigned historyCapacity = 8;
inline constexpr unsigned messageCapacity = 96;

struct Sample {
    int chamberHundredths;
    int heaterHundredths;
    int humidityTenths;
    bool chamberValid;
    bool heaterValid;
    bool lidOpen;
    hardware::Telemetry outputs;
    unsigned targetC;
    unsigned effectiveSeconds;
    Phase phase;
};

void preparePins();
void initialize();
void update(std::uint32_t now, const Sample& sample);
unsigned messageCount();
const char* message(unsigned index);
bool takeMessagesChanged();

}  // namespace h1::cold::uart
