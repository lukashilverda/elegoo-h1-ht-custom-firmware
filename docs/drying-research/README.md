# ELEGOO H1 HT drying research

This investigation compared factory v1.2.5 with a beta 0.17 development build that included UART, on the SPA001-MB V1.2 board. It informed the drying controls in [beta 0.18](../beta-0.18.md). The firmware and simulation tests were run in software. The physical experiments below are proposals. The model parameters have yet to be calibrated on this dryer.

| Document | What it covers |
| --- | --- |
| [Conclusions](04-conclusions.md) | Selecting a drying program and a first vent-timing experiment |
| [Firmware comparison](01-firmware-comparison.md) | Factory binary observations, beta behavior and five edge cases |
| [Reproducible simulation](02-simulation.md) | Chamber, outer and inner windings, four control strategies, sensor error and 16 sensitivity scenarios |
| [Device test plan](03-test-plan.md) | Matched spools, water in the inner windings, mass loss, time and energy |

## Design priorities

1. **Keep the fixed-time program as a reference.** Factory firmware counts from Start, which suits recipes specifying time from power-on. Show measured time at temperature alongside it. Make qualified drying an explicit profile choice and preserve the meaning of existing profiles and recovered timers.
2. **Show how long the chamber stays warm.** The chamber has its own sensor. Factory firmware controls the vents using a processed heater temperature (TH). With a 55 °C setpoint, the factory binary treated a steady 51.1 °C TH input as a control value of 55 °C. Beta 0.17 can open the vents at a different point. For comparisons, record actual chamber temperature, setpoint, phase and time at temperature. Keep TH available separately. [Factory test](01-firmware-comparison.md)
3. **Use the inner windings to evaluate dryness.** In the base simulation the RH rule stopped after nine minutes with 98.5% of the initial water still in the filament. With slower internal transport, six qualified hours and the same air criterion left 2.18 g/kg in the core, compared with 1.46 g/kg in the base case. Establish minimum time for each tested product and load. Until then, a timed program can show air conditions and finish at the selected time. [Simulation results](02-simulation.md)
4. **Validate heating and ventilation separately.** First compare the two existing heat cycles at equal core moisture. Factory firmware repeats an eight-second rest when reheating, while beta 0.17 can reheat immediately. Measure the outer-winding peak, its difference from the core, Wh and time at temperature with a light and a full spool. Test vent strategies separately. The regular product limit is 85 °C. [Control differences](01-firmware-comparison.md) · [ELEGOO product specifications](https://www.elegoo.com/products/h1ht-filament-dryer-box)

## Proposed control sequence

The candidate measures exposure in the loaded chamber. Thermal protection, sensor fault shutdown and fan monitoring take priority throughout. It uses the existing heater limit. Time windows and bands below are design variables pending physical tests.

| Stage | What the user sees | Control decision |
| --- | --- | --- |
| Start checks | Profile, setpoint and maximum session time | Check for fresh chamber and TH readings, lid state, fan readiness and vent status. Residual heater warmth earns no exposure credit for a replacement spool. |
| Warm-up | Current chamber temperature, target and warm-up time | Start the maximum active-runtime clock. Run the existing supervised heater and fan. Qualify the chamber independently of TH. |
| Stabilization | Chamber at temperature, stabilization in progress | Require uninterrupted time within the material's band, e.g. five minutes in the simulation. Reset qualification on lid opening or invalid data. Apply the same check after a warm restart. |
| Drying at temperature | Accumulated exposure and time remaining to the minimum | Count valid warm operation with the lid closed. Suspend counting if the temperature drops. Retain earned time for the same spool, then requalify and restart the humidity window. |
| Completion window | Material exposure and chamber air conditions | A validated automatic profile requires both minimum exposure and an uninterrupted valid humidity window at stable temperature with a known vent position. The two periods may overlap. Vent movement, sensor loss or excessive humidity resets the window. |
| Completion or interruption | A specific stop reason | Distinguish a completed timed program, both automatic criteria met, maximum time reached, and fault. On timeout show missing exposure or the outstanding condition. On manual pause show remaining time. |

**Timing and recovery.** Use a monotonic clock and the existing flash journal for qualified time and remaining active runtime. Time paused or without power does not count. Leaving the lid open with automatic pause disabled consumes active runtime and earns no exposure. On resume, confirm the same spool is present. Start a new session after changing spools. Read older recovery records using their original timing rules. Save a concise summary and stop reason at a transition or existing checkpoint. [Cycle](../../firmware/cycle.cpp) · [Storage](../../firmware/storage.cpp)

**Heating faults.** Record whether the powered heater responds and whether the loaded chamber reaches and holds its band. During warm-up, log cumulative heater on-time, TH change and chamber response. Requalify after a prolonged deviation and flag sustained loss of heat. Tune the windows against cold loaded cycles and normal vent opening, including slow-warming PA and full spools. Verify that a simultaneous fault takes priority over normal completion. [Cycle logic](../../firmware/cycle.cpp) · [Heater monitoring](../../firmware/service.cpp)

**Humidity measurement.** Use valid chamber RH and temperature to derive vapor pressure or dew point and compare air conditions at a fixed reference temperature. If uncertainty is too large or unknown, a profile can end on a preselected time limit with its own status. Estimating grams of water removed per hour also requires inlet humidity and actual airflow. Fan pulses measure rotation. A chamber reading before starting may approximate ambient conditions after equilibration, but a warm restart invalidates that assumption. [Vaisala humidity definitions](https://www.vaisala.com/en/application-note/many-faces-of-water-vapor-relative-humidity-dewpoint-mixing-ratio)

**Sensor sampling.** The driver waits 80 ms for conversion and 120 ms between measurements. The installed sensor model is unconfirmed. For the AHT20, Aosong recommends intervals over one second to reduce self-heating and quotes typical ±2 percentage point accuracy at 25 °C. Compare the current and slower sampling rates with a reference logger at drying temperature and low RH. If the sampling period changes, adjust filtering, loss detection and maximum reading age together. Verify rapid TH and output shutdown on sensor failure. [Sensor timing](../../firmware/drivers/sensors.hpp) · [Reading freshness](../../firmware/app.cpp) · [Aosong AHT20 datasheet, §4.4](https://www.aosong.com/userfiles/files/media/Data%20Sheet%20AHT20%20%20A2.pdf)

## Implementation and test order

1. **Instrument the cycle.** Log timestamp, phase, profile/setpoint, qualified seconds, stop reason and heater-on milliseconds per interval. Distinguish chamber air from TH on Home. Replay the five edge cases and check how the logs distinguish cold air, an open lid, stale data, a spool change and lost vent position.
2. **Predict the endpoint during timed runs.** Let each reference program finish. Record when the candidate would have stopped. Sample separately conditioned, matched spools at that time to establish inner-winding moisture by product and load.
3. **Enable automatic stopping for a validated profile.** Keep ventilation fixed and test pause, power loss, recovery and the time limit. Require inner-layer moisture within the prespecified margin and observe all temperature limits before comparing time and Wh.
4. **Test ventilation separately.** Compare continuous opening after warm-up with a bounded pulsed schedule. Record commands, switches, humidity and measured energy. The base simulation required 96 joint vent changes in eight hours for the pulsed schedule versus one for continuous opening. Test a vent that falls back after movement. Change the schedule only if measured gains repeat and the mechanism can tolerate the extra cycles.

Calibrate on separate runs. Use independent temperature traces at two loads to estimate chamber, surface and core warm-up. Measure empty-chamber humidity response with vents open and closed, then compare loaded runs. Estimate material transport from water or mass measurements over time. Validate against a load or ambient condition held out from calibration. A good fit to a single RH curve can still give an incorrect core water estimate. [Test plan and decision criteria](03-test-plan.md)
