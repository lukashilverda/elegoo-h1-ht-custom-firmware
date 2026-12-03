# Factory v1.2.5 and beta 0.17 drying control

With a 55 °C setpoint, beta 0.17 can finish on humidity while the chamber remains below 55 °C. The heater needs to reach target only once before five minutes of low relative humidity (RH) can end the cycle. Factory firmware continues its timed program through the same RH drop. Determining how much water remains in the inner windings requires a filament sample. [Test plan](03-test-plan.md)

## Versions and sensors

The v1.2.5 factory reference is for SPA001-MB V1.2. The archived ZIP entry, extracted BIN and research binary had SHA-256 `2db644db76cb215ea8ee633e5aac67d7a78b53cc90e85d33894a5a9aa413d73a`. The beta comparison used commit `bc7fe9a` with UART changes. Register tests used Unicorn 2.1.4 and synthetic inputs. Physical spool moisture and temperature were not measured. [Beta release notes](../beta-0.17.md) · [UART](../uart-experiment.md)

TH is measured at the heater thermistor. Beta 0.17 obtains chamber air temperature and RH from the combined air sensor and keeps a weighted moving average of chamber temperature for the cycle. Factory function `0x0802D2B4` averages TH from `0x200052A0`, stores it at `0x200051CC`, applies temperature bands and writes the value used by the vents to `0x200051C8`. The independent air sensor can therefore read below setpoint when the factory vents open.

## Normal timed operation

| Feature | Factory v1.2.5 | Beta 0.17 |
| --- | --- | --- |
| Materials and duration | Twelve eight-hour presets including PLA at 55 °C and PETG at 65 °C. Warm-up counts. | Same presets and eight hours from Start. Personal profiles support time or humidity endpoints. |
| First warm-up | TH determines demand. At target minus 4 °C, rest for eight seconds, then heat to target as needed. | Same first rest. Chamber air at target also inhibits heat, releasing it at target minus 2 °C. |
| Reheating | After cooling to roughly target minus 2 °C, the sequence restarts. If TH stays above target minus 4 °C, another eight-second rest follows. | At target minus 2 °C the controller calls for heat directly until target, subject to the other interlocks. |
| First vent opening | Open both vents when the TH-derived control value reaches target. Keep them open. | Open both when filtered air reaches target or TH stays at least target minus 4 °C for eight consecutive seconds. Opening order depends on temperature and filter history. |
| Spool and fan | Rotate for 60 s, rest for 240 s. The fan runs during the program. Its inferred nominal drive is about 90%. | Same rotation window, with fan feedback required. A cold start can trial 80% fan drive by comparing pulses per 500 ms against a 90% reference. Measuring airflow through a loaded spool requires a separate test. |

At a 55 °C target the factory test held TH at about 52.6 °C (ADC sum 5350) after first reaching target. Factory firmware returned to phase 1, switched on briefly, then stayed off for eight seconds before reheating. At the same TH with sufficiently cold chamber air, custom firmware called for continuous heat. Compare peak temperatures, time in band and energy on the device to quantify the effect. [Heat control](../../firmware/drivers/heat_control.cpp) · [Fan trial](../../firmware/fan_warmup.cpp) · [Presets](../../firmware/cycle.hpp)

## Five edge cases

| Input | Observed in 0.17 | Proposed verification |
| --- | --- | --- |
| Chamber cold, TH briefly reaches 55 °C, RH at or below target for five minutes | The TH condition stays satisfied after TH falls. The cycle can finish on RH while the chamber stays cold. Factory firmware continues to its timed endpoint. | Require time in a measured chamber band and a minimum validated by material and load. Sample both outer and inner windings. |
| TH reaches 50 °C once at a 55 °C target | That reading satisfies P01 for the rest of the uninterrupted session. The 85 °C host test illustrates this behavior with filtered air at 50.3 °C. P03 requires a previous peak of at least 70 °C and a rise of at least 8 °C, so it misses this failed 55 °C warm-up. Factory P01 compares its control temperature to target after just over an hour when enabled. | Log heater response separately from the loaded chamber reaching and maintaining temperature. |
| Lid stays open with detection disabled | The timer runs, normal heat is inhibited, RH qualification breaks and the P01 timer origin advances. Timed mode may finish without the intended exposure. With detection enabled, a pause requires explicit resume. | Test both settings at the same point in a session. Report time with the lid open or heating interrupted. |
| TH at target on start or resume, chamber cold | Warm start opens the vents and waits for both TH and air to fall below target before heating and rotating. The timer runs and low RH can satisfy the five-minute condition during warm start. Factory firmware uses its control value for warm start and resumes a pause directly into active operation. | Test residual heater warmth separately from a warm chamber. Show elapsed time and remaining required exposure. |
| Vent feedback changes after acceptance | For an unchanged command, beta remains in `reached` and ignores a contradictory switch, with no V01/V02. An inactive closed switch only indicates that closed is not reported. The factory driver checks after movement and completes a successful command. | Test both channels with correct feedback followed by sustained contradiction or brief chatter. Flag persistent differences after a tested delay and verify mechanical position and airflow. |

[Historical cycle source](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/blob/bc7fe9a/firmware/cycle.cpp) · [Heat monitoring](../../firmware/service.cpp) · [Vent driver](../../firmware/drivers/vent_control.cpp)

### Additional host tests on the original cycle code

| Input | Result |
| --- | --- |
| Chamber 30 °C, target 55 °C, RH 19% with a 20% target. TH reaches target around minute one and falls to 48 °C. | Humidity completion at 360 s. The thermal simulation assumes TH first crosses at minute four, giving its separate nine-minute endpoint. |
| 55 °C timed cycle for 120 min. Chamber stays at 30 °C, TH briefly reaches 50 °C and falls to 30 °C. Valid sensors, fan feedback and sustained drive reported to the heat monitor. | Timed completion without P01 or P03. |
| Open lid, automatic pause off, 30 °C air, 30-minute timed program | Normal timed completion without earned exposure. The hardware output path inhibits heat. |
| Open position accepted, then closed reported for over 118 s with open still requested | Driver stayed in `reached` without movement or fault. |
| Cold start at 55 °C, chamber 30 °C. TH stays at 51 °C from the first update at 0.2 s. | Beta requests open vents at 8.2 s. This does not establish a fixed order relative to factory firmware. |

## Interpreting 55 °C on Home

The top **Heater** tile shows filtered TH. At a 55 °C target, an average TH above 51.00 °C up to and including 59.00 °C gives 55 °C. Exactly 51.00 °C gives 54 °C. A special case at exactly 44.00 °C also gives 55 °C. After the first valid reading, the display changes by at most 1 °C per second. The special case and band edges were reproduced with a fresh filter in the factory binary. To describe a spool's environment, record chamber temperature and time in band. The detail screen displays chamber and heater values separately. [Display filter](../../firmware/service.cpp) · [Host tests](../../firmware/cycle_test.cpp)

## Recovery, temperature limits and build identification

- During drying, the firmware schedules remaining-time checkpoints approximately every 30 s. Each of the two graphs holds up to 96 points in RAM. When full it drops alternate points and doubles the interval. A restart can restore remaining time but loses the previous temperature and humidity trace. Proposed additions include a summary with stop reason, time in band and interruption duration, and a monotonic timestamp and phase in UART telemetry. [Storage](../../firmware/storage.cpp) · [Telemetry](../uart-experiment.md#telemetry-and-messages)
- The regular limit is 85 °C. The experimental setting brings both the maximum setpoint and software ceiling to 100 °C. At a valid 100 °C reading in tenths, heat is inhibited. P02 triggers above the ceiling, so slight overshoot can pause a session. Use the regular limit in comparative drying tests and independently validate the margin between setpoint, uncertainty and cutoff. The factory P02 trigger is unknown. [Temperature limits](../../firmware/drivers/heat_control.hpp)
- Two historical 0.17 packages shared a name. The regular BIN had SHA-256 `c2c0f4f9e3dbf1a9629993a8d752e607de27644bb18ce08832e95da7e6928174`. The separate rebuild archive BIN had SHA-256 `fb60dc239f0c347146f579c6a5686a27b8c660a7e9230dbd559bd343dc21d236`. Both matched their respective notes. Separate experimental UART packages also existed. Give each build a visible identifier and record the BIN hash for each test. [Original release](../beta-0.17.md#build-and-verification)
- A clean build of the historical UART version with ARM GCC 14.2.1 produced 225,124 application bytes and a 262,692-byte update BIN with SHA-256 `2be9ae0d84809105acf2285d4c873b3c215c808aacad691a39148f6eb106de59`. Cycle, journal, touchscreen and ARM register tests including UART passed. The earlier regular build with the same visible version had 221,352 application bytes.
- The code ends before the settings journal. The packager pads the update with `0xFF` beyond both journal pages. Whether the SD updater erases or overwrites them requires an on-device test. Record the initial state, including two identifiable profiles and a fault log, before testing. Recovery from ordinary power loss was tested separately. [Packager](../../firmware/package.py) · [Flash layout](../../firmware/gd32f303.ld)

## Reproduce the factory temperature-band test

Extract the factory v1.2.5 `ELEGOO_DryerBox.bin`. Run the following Python example in the same directory with Unicorn 2.1.4. Each case starts with zeroed model RAM, an active program, a 55 °C target and a fixed TH input. The first call collects the sample and the second processes the period flag. The result is the control value read by the factory vent logic. The separate research archive contains the original heater tests in `reverse-engineering/test_stock_heat.py` and the heat, vent and integration traces.
```python
from pathlib import Path
from hashlib import sha256
from struct import pack, unpack
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_FPEXC, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP

image = Path("ELEGOO_DryerBox.bin").read_bytes()
assert sha256(image).hexdigest() == "2db644db76cb215ea8ee633e5aac67d7a78b53cc90e85d33894a5a9aa413d73a"
for th, expected in [(44, 55), (51, 54), (51.1, 55), (53, 55), (59, 55), (59.1, 56)]:
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    for address, size in [(0x08008000, 0x78000), (0x20000000, 0x10000), (0x40000000, 0x40000)]:
        cpu.mem_map(address, size)
    cpu.mem_write(0x08008000, image)
    cpu.reg_write(UC_ARM_REG_SP, 0x2000FFF8)
    cpu.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    cpu.mem_write(0x20005240, bytes([1]))
    cpu.mem_write(0x200052A8, pack("<I", 55))
    cpu.mem_write(0x200052A0, pack("<f", th))
    for period_elapsed in [0, 1]:
        cpu.mem_write(0x2000D12C, bytes([period_elapsed]))
        cpu.reg_write(UC_ARM_REG_LR, 0x0807FFF1)
        cpu.emu_start(0x0802D2B5, 0x0807FFF0, count=10000)
        assert cpu.reg_read(UC_ARM_REG_PC) == 0x0807FFF0
    control, = unpack("<f", cpu.mem_read(0x200051C8, 4))
    assert control == expected
    print(th, control)
```
