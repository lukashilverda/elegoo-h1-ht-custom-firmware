#pragma once

#include "cycle.hpp"
#include "sensors.hpp"

namespace h1::cold::hardware {

struct Telemetry {
    std::uint32_t fanCaptures;
    unsigned fanDuty;
    VentReport vents;
    VentTarget exhaustDrive;
    VentTarget inletDrive;
    bool heaterOn;
    std::uint32_t heaterOnTicks;
};

void initialize();
void publish(Outputs outputs, std::uint32_t now, bool restart = false, std::uint32_t heatForMs = 0, bool lowerWhileWarming = false);
bool takeFanPulse();
Telemetry telemetry();
bool takeLidOpen();
bool airflowReady();
bool openAirPath();
bool heaterActive();
unsigned ventsReached();
void inhibitHeat();
void stopMotorForFlash();
unsigned ventFaults();
void tick(std::uint32_t now);
void emergencyOff();

}  // namespace h1::cold::hardware

