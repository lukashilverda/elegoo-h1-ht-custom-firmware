# Hardware

**Scope.** What is known about the internals of the ELEGOO H1 HT (mainboard **SPA001-MB V1.2**), gathered on 2026-12-03. Every statement carries a source tag. Product features and specifications are in [FEATURES_SPECS.md](FEATURES_SPECS.md).

| Tag | Meaning |
| --- | --- |
| **[Device]** | Marking read from the unit. Transcribed as reported; case and `?` are preserved where characters were uncertain. |
| **[ELEGOO]** | Published by ELEGOO. |
| **[Firmware]** | From the source in this repository. |
| **[Component]** | Manufacturer datasheet or catalog for a component or related variant; not proof of the fitted variant or its board connections. |
| **[Inferred]** | Interpretation or candidate identification, not confirmed by board-level tracing or measurement. |

## Sources

- **[ELEGOO]** [Product page](https://us.elegoo.com/products/h1ht-filament-dryer-box) and [H1 HT FAQ](https://wiki.elegoo.com/en/faq/h1-ht).
- **[ELEGOO]** Wiki pages under <https://wiki.elegoo.com/en/filament-dryer/h1-ht>: [Mainboard Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/mainboard-replacement), [Power Supply Board Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/power-supply-board-replacement), [Moisture Vent Assembly Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/moisture-vent-assembly-replacement), [Fan Assembly Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/fan-assembly-replacement), [Temperature and Humidity Sensor Board and Cable Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/temperature-humidity-sensor-board-cable-replacement), [Motor Compartment Assembly Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/motor-compartment-assembly-replacement), [PTC Assembly and Temperature Control Switch](https://wiki.elegoo.com/en/filament-dryer/h1-ht/ptc-assembly-and-temperature-control-switch-fixing-part-replacement), [Touch Screen Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/touch-screen-replacement), [Power Switch Fuse Replacement](https://wiki.elegoo.com/en/filament-dryer/h1-ht/power-switch-fuse-replacement), [Firmware Update Guide](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide), [Error H01](https://wiki.elegoo.com/en/filament-dryer/h1-ht/error-h01-humidity-sensor-abnormal).
- **[Component]** [GigaDevice GD32F303VET6](https://www.gigadevice.com/product/mcu/mcus-product-selector/gd32f303vet6), [GD32F303xx datasheet Rev 1.9](https://www.gd32mcu.com/data/documents/datasheet/GD32F303xx_Datasheet_Rev1.9.pdf), [AT8833 manufacturer datasheet](https://www.lcsc.com/datasheet/C575404.pdf), [Winbond W25Q64JV datasheet](https://docs.rs-online.com/53b3/0900766b8162304e.pdf), Aosong AHT20 datasheets ([Aosong](https://www.aosong.com/userfiles/files/media/Data%20Sheet%20AHT20%20%20A2.pdf), [2024 revision](https://www.lcsc.com/datasheet/C2757850.pdf)), and [WObit 28BYJ28-03 listing](https://wobit.com.pl/en/produkt/7892/silniki-krokowe-z-przekladnia/28byj28-03/).
- **[Firmware]** `firmware/drivers/` (board, timers, pins), `firmware/drivers/hal/` (per-device drivers), [firmware/gd32f303.ld](../firmware/gd32f303.ld), [firmware/package.py](../firmware/package.py), [docs/uart-experiment.md](uart-experiment.md).

## 1. System overview

- **Mains input.** 100–240 VAC, 50/60 Hz, through a power switch that holds a fuse **[ELEGOO]**. Fuse: glass tube, 3 A, 250 V, 5 × 20 mm **[ELEGOO]**.
- **Power supply board.** Screw terminals `L-IN` (red, live), `N-IN` (black, neutral), `PE-IN` (yellow, earth), and `OUT-L` / `OUT-N`, which feed the two PTC heater cables (not polarised). A separate cable runs to the mainboard **[ELEGOO]**.
- **Internal rails.** The fan and spool motor are marked 24 V, and a regulator is marked 3.3 V **[Device]**. These suggest 24 V and 3.3 V rails, but their connections have not been measured **[Inferred]**. The PTC heater is fed from the power supply board at mains potential **[Inferred from the OUT-L/OUT-N naming]**.
- **Heat.** A PTC heater assembly with a temperature-control switch (thermostat) **[ELEGOO]**, with the fan blowing through the air duct.
- **Air path.** Fan, two motorised moisture vents (A and B), and air inlet and outlet on the casing **[ELEGOO]**.

## 2. Boards

| Board | Identification | Source |
| --- | --- | --- |
| Mainboard | `SPA001-MB V1.2`, mounted on one side of the bottom cover, four Phillips screws | **[ELEGOO]** ([README.md](../README.md), firmware file name) |
| Power supply board | Marked `POWER SUPPLY`, `REV A15+`; see markings table | **[Device]** |
| Moisture vent board | `SPA001_wet_V1.1` | **[Device]** |
| Temperature and humidity sensor board | Small separate board on the inner tray, one screw, cable to the mainboard | **[ELEGOO]** |
| Display module | Ribbon cable with a latched connector on the mainboard | **[ELEGOO]**, **[Device]** |

## 3. Mainboard connectors

| Port label | Connects to | Firmware pins | Source |
| --- | --- | --- | --- |
| `power` | Cable from the power supply board | | **[Device]**, **[ELEGOO]** |
| `driver` (`DRIVE` in the ELEGOO guide) | Motor compartment assembly (spool drive) | PC1 enable (active low), PC2 direction, PC3 step | **[Device]**, **[ELEGOO]**, **[Firmware]** |
| `hall` | Lid sensor (Hall type) | PA2 | **[Device]**, **[Firmware]** |
| `fan0` (`FAN0`) | Fan assembly | PA8 PWM, PA9 tach | **[Device]**, **[ELEGOO]**, **[Firmware]** |
| `at20` | Temperature and humidity sensor board cable | PB10 clock, PB11 data (I²C) | **[Device]**, **[Firmware]** |
| `th` | Heater thermistor | PA0, ADC channel 0 | **[Device]**, **[Firmware]** |
| `valvea` (`VALVEA`) | Moisture Vent A, located above the power supply board | One vent channel, see section 11 | **[Device]**, **[ELEGOO]** |
| `valveb` (`VALVEB`) | Moisture Vent B, located on the mainboard side | The other vent channel | **[Device]**, **[ELEGOO]** |
| Ribbon, latched | Display cable | 16-bit parallel bus | **[ELEGOO]**, **[Firmware]** |
| Ribbon, latched | Touchscreen cable | PB6, PB7, PB12, PB13 | **[ELEGOO]**, **[Firmware]** |
| Card slot | microSD card, behind the top of the touchscreen. Read by the stock loader for updates. | | **[ELEGOO]** |
| Header `CLK`, `DIO`, `GND`, `RST` | Debug/programming header | PA14, PA13 | **[Firmware]** |

The firmware names its two vent channels `exhaust` and `inlet`. Which one is `VALVEA` and which is `VALVEB` is not documented.

## 4. Parts and markings

| Marking as read | Where | Identified as | Confidence | Evidence |
| --- | --- | --- | --- | --- |
| `GIGADEVICE`, `ARM`, `6d32f303`, `vet6`, `fx0p978`, `ac2611` | Mainboard | GigaDevice **GD32F303VET6** microcontroller | High | **[Device]**, **[ELEGOO]** firmware file name, [README.md](../README.md). `fx0p978` and `ac2611` look like lot and date lines (not decoded). |
| `AMS1117-3.3`, `s2545` | Mainboard, beside `at20` | Fixed 3.3 V low-dropout linear regulator, AMS1117 series | High | **[Device]**. `s2545` is probably a date or lot code **[Inferred]**. |
| `AT8833`, `gao3bay` | Mainboard, beside `valvea` | Hangzhou Zhongke Microelectronics **AT8833 dual H-bridge motor driver** | High for the chip family; board function unconfirmed | **[Device]**, **[Component]**. A vent driver is plausible, but its connections are untraced **[Inferred]**; see below. |
| `WINBOND`, `25064jysiq`, `2542` | Mainboard | Candidate **W25Q64JVSSIQ**, a 2.7–3.6 V, 64 Mbit (8 MiB) serial NOR flash | Medium | **[Device]**, **[Component]**. Winbond specifies top marking `25Q64JVSIQ` for W25Q64JVSSIQ; the reported `0`/`Q` and `y`/`V` differ. Confirm the marking. This firmware has no identified use for the external flash **[Firmware]**. |
| `COOLCOX BF6020H24D` | Fan assembly | Coolcox 24 V DC fan | High for brand and voltage | **[Device]**, **[ELEGOO]** port `FAN0`. The model string suggests a 60 × 60 × 20 mm frame **[Inferred]**. Speed and airflow are not known. |
| `lb2ow-24v-ac`, `2026-12-19`, `rev a15+`, `POWER SUPPLY` | Power supply board | Board-mount AC/DC supply with a 24 V output, possibly 20 W | Low to medium | **[Device]**. Reads as `LB20W-24V` **[Inferred]**. See the date warning below. |
| `28byj28-j4??4`, `DC 24V`, `1:32`, `260???`, `kelimotor` | Motor compartment | 24 V, 1:32 geared motor; likely a 28BYJ28-family stepper | Medium | **[Device]**. The incomplete marking, a related geared-stepper listing and the firmware's STEP/DIR/enable signals support the identification, but the exact motor and wiring are unconfirmed **[Component]**, **[Firmware]**, **[Inferred]**; see section 9. |
| `slm3.5-239bl`, `6p-a`, `3166`, `35109-1`, `20260512`, `stl3.0-239-719-a` | Display module | The 3.5-inch touch display | High for size, rest undecoded | **[Device]**, **[ELEGOO]** (3.5-inch). `20260512` reads as 2026-05-12 **[Inferred]**. |
| `slm3.5-239fpc-a` | Display cable | Flat cable for the same display family | | **[Device]** |
| `SPA001_wet_v1.1`, `U2`, pads `V S G M1 M2`, `R1`, `LED1`, `C1`, `C2` | Moisture vent board | Vent assembly board; `U2` and pad functions unidentified | | **[Device]**. The markings alone do not establish whether `U2` drives the motor or what each pad does. |

**Date warning.** The power supply board date as read, `2026-12-19`, is later than the display's date code and later than this note (2026-12-03). It is probably a misread and should be checked.

### AT8833 details

- **Function.** The AT8833 has two N-channel MOSFET H-bridges, capable of driving two brushed DC motors, one bipolar stepper, or other inductive loads. Each bridge has current-limiting circuitry **[Component]**.
- **Ratings.** The datasheet recommends a 2.7–15 V motor supply and up to 1.0 A RMS per bridge at 25 °C. Its absolute limits include 18 V supply and ±1.2 A output current **[Component]**. These are chip ratings, not measured board values. The marked 24 V fan and spool motor do not establish the AT8833 supply; 24 V exceeds its absolute supply limit **[Device]**, **[Inferred]**.
- **Control and protection.** `nSLEEP` is high for normal operation; `nFAULT` is an active-low open-drain fault output. The chip has overcurrent, short-circuit, undervoltage-lockout and overtemperature protection **[Component]**.
- **Packages.** The datasheet lists exposed-pad ETSSOP-16 (`AT8833CT`) and QFN-16 in 4 × 4 mm (`AT8833CQ`) or 3 × 3 mm (`AT8833CR`); the fitted suffix and package are not confirmed **[Component]**, **[Device]**.
- **Possible role on this board.** Its position beside `VALVEA`, and the firmware's four vent direction outputs plus shared enable and status signals, are consistent with the dual bridge and its sleep/fault pins **[Device]**, **[Firmware]**, **[Component]**, **[Inferred]**. PCB traces, actual supply and vent connections remain unverified.

## 5. Microcontroller

- **Part.** GD32F303VET6, ARM Cortex-M4 in LQFP100, rated up to 120 MHz, with 512 KB flash and 64 KB SRAM; specified for −40 to +85 °C **[Device]**, **[Component]**. The firmware is built with `-mcpu=cortex-m4` **[Firmware]**.
- **Flash.** For the VE part, the first 256 KB (`0x08000000`–`0x0803FFFF`) is the code area, read with zero wait states; the upper 256 KB is the data area, which reads more slowly (the datasheet lists 56–4176 HCLK cycles). Rated endurance is 100,000 program/erase cycles minimum and retention 20 years. A page erase takes 45 ms typical, 800 ms maximum; a word program 47.5 µs typical, 215 µs maximum **[Component]**.
- **Clock.** External crystal ÷ 2 × 30 = **120 MHz**, with APB1 divided by 2 and both timer buses at 120 MHz **[Firmware]**. That implies an 8 MHz crystal **[Inferred]**. If the external oscillator or 120 MHz PLL setup fails, firmware tries the internal RC PLL at 48 MHz; if that also fails, it remains on the nominal 8 MHz internal oscillator **[Firmware]**.
- **Watchdog.** Firmware attempts to start the independent watchdog; if startup fails, it inhibits heating and reports `C01` when drying or a heater self-test is requested **[Firmware]**.

### Memory map

| Region | Address | Size | Use |
| --- | --- | --- | --- |
| Loader | `0x08000000` | 32 KB | Stock microSD loader. Not touched by this firmware **[Firmware]**, **[Inferred]** from the application base |
| Application | `0x08008000` | 252 KB | This firmware **[Firmware]** |
| Settings journal | `0x08047000` | 4 KB | Profiles, settings, saved cycle and fault log **[Firmware]** |
| Remaining MCU flash | `0x08048000`–`0x0807FFFF` | 224 KB | Outside the loader, application and journal regions **[Component]**, **[Firmware]** |
| SRAM | `0x20000000` | 64 KB | Data, BSS and stack **[Firmware]** |

The custom update ZIP contains only `ELEGOO_DryerBox.bin`, padded with `0xFF` to 262,692 bytes. The padding covers the entire settings journal and extends 548 bytes past it; whether the stock updater preserves journal data is unverified **[Firmware]**, **[Inferred]**. ELEGOO's official update guide uses a FAT32 microSD card and directs users to copy both the official BIN and `pic` folder; it says the device may modify the files, so use a fresh copy for another update **[ELEGOO]**.

**Code area boundary.** The image with the stack guard ends at `0x080413FC`, 5,116 bytes past the end of the code area at `0x08040000`. Program code ends at `0x0802FF84`; the linker places constant data after it, so the tail of the 24 px font images and small LVGL tables lie in the slower data area **[Firmware]**. The link fails if program code ends past `0x08040000`. Constant data may still extend up to the settings journal. The settings journal is in the data area **[Firmware]**, **[Component]**.

**Stack guard.** The stack grows down from the top of SRAM toward `.bss`. A 32-byte guard band sits between them. Boot fills it with a fixed pattern and SysTick checks it every millisecond. If any guard word changes, the firmware enters its fault handler, which switches the heater and outputs off until the watchdog resets the board. The link requires at least 4 KB between the guard band and the stack top. In Cortex-M4 emulation of Beta 0.21, the deepest stack use observed was 5,444 bytes of about 10.3 KB available **[Firmware]**.

**Settings journal.** Two 2 KB pages used alternately. A full record is 80 words; a recovery checkpoint is 4 words, written about every 30 s while a cycle runs. One page holds 108 checkpoints after a full record, so each page is erased about once per 1.8 h of drying **[Firmware]**. At the rated 100,000 cycles that is about 180,000 hours of drying, so wear is not a practical limit **[Component]**, **[Inferred]**. The flash driver waits at most 100 ms for an erase or program to finish, less than the 800 ms maximum page erase time. The independent watchdog times out after about 1.0 s at the nominal 40 kHz IRC40K; the datasheet gives no tolerance for that oscillator **[Firmware]**, **[Component]**. The firmware treats a flash erase as stalling code fetch and interrupts, so it does not erase while the spool motor turns. With continuous rotation the standby page is therefore never erased during drying. Checkpoints stop once fewer than 80 blank words remain on the active page, between 0 and about 44 minutes after Start, and resume when the motor stops (pause, fault or finish). After a power loss later in such a cycle, recovery resumes from the last checkpoint and repeats the time since **[Firmware]**.

## 6. Display and touch

- **Panel.** 320 × 480 portrait, 16-bit parallel on the EXMC bus **[Firmware]**. Command register at `0x60000000`, data register at `0x60020000` (address line A16 selects data) **[Firmware]**.
- **Controller init sequences in the firmware** **[Firmware]**:
  - ST7796, the default when the panel ID is not recognised.
  - ILI9488, used when the ID reads `0x9488`.
  - A factory sequence used when the ID reads `0x00FF`.
- **Reset.** PD6. **Backlight.** PD13, on or off only **[Firmware]**.
- **Touch controller.** Not identified **[Firmware]**. The firmware probes four controller types: address `0x38` (FocalTech-style), `0x5D` (Goodix GT911-style), `0x5A` and `0x15` (Hynitron-style), or takes a fixed address at build time **[Firmware]**. It uses I²C on PB6/PB7, reset on PB12 and interrupt on PB13 **[Firmware]**.
- **Languages.** The stock touchscreen interface is English/Chinese **[ELEGOO]**.

## 7. Sensors

- **Chamber temperature and humidity.** Connector `at20` **[Device]**. The firmware uses an AHT20-compatible protocol: address `0x38`, init `BE 08 00`, measure `AC 33 00`, 80 ms conversion, 120 ms idle and a 7-byte frame with CRC-8 **[Firmware]**. The part marking is unread, so the fitted model is unconfirmed **[Inferred]**. Aosong recommends intervals over one second for an AHT20 to reduce self-heating; the effect of this firmware's roughly 200 ms cycle on this unit needs measurement **[Component]**, [research notes](drying-research/README.md). Stock error `H01: Humidity Sensor Abnormal` covers a loose or faulty sensor **[ELEGOO]**.
- **Heater thermistor.** Connector `th` **[Device]**. NTC on ADC channel 0; each reading takes six 12-bit samples, shifts each right by two bits, then sums them. A 64-point table copied from stock firmware maps the sums to 300 °C down to −15 °C in 5 °C steps **[Firmware]**.
- **Lid.** Hall sensor on connector `hall` **[Device]**, read on PA2; high is interpreted as open **[Firmware]**. Sold as "Lid Open Detection" **[ELEGOO]**.

## 8. Heater, fan and vents

### Heater

- **Type.** PTC assembly with a temperature-control switch **[ELEGOO]**.
- **Feed.** Two cables from the power supply board's `OUT-L` / `OUT-N` terminals **[ELEGOO]**.
- **Control.** On/off output on PB1 **[Firmware]**.
- **Protections.** Overheat protection and fan-malfunction detection **[ELEGOO]**. The firmware stops heat at 100 °C on either sensor and raises `P03` when it suspects the thermostat has opened **[Firmware]**, [docs/beta-0.17.md](beta-0.17.md).

### Fan

- **Part.** Coolcox BF6020H24D, 24 V **[Device]**, on port `FAN0` **[ELEGOO]**.
- **Control.** 25 kHz PWM on PA8, tachometer input on PA9 **[Firmware]**. The tach capture uses the timer's input filter, which ignores pulses shorter than about 8.5 µs. Without it, noise from the PWM switching was counted as tach pulses, and 90 % read faster than 100 % **[Device]**. Nominal duty is 90 %, with an 80 % trial on a cold start. Loss of tach pulses for 1.5 s raises a fan fault **[Firmware]**.
- **Heat interlock.** The output path requires three qualifying fan pulses within 350 ms and inhibits heat when pulses stop for 350 ms. It also checks sensor freshness and a 300 ms output lease; the application inhibits heat if the watchdog did not start **[Firmware]**. Tach feedback measures rotation, not airflow **[Inferred]**.
- **Tach scaling.** Two pulses per revolution is an assumption, not a measurement **[Firmware]** ([docs/uart-experiment.md](uart-experiment.md)).

### Moisture vents

- **Count and position.** Two vents. Vent A (`VALVEA`) sits above the power supply board; Vent B (`VALVEB`) on the mainboard side **[ELEGOO]**.
- **Board.** `SPA001_wet_V1.1` **[Device]**.
- **Signals per vent** **[Firmware]**: two direction outputs (toward open, toward closed) and one closed-position switch input. High is interpreted as closed; low means only that closed is not reported, not that the vent is fully open.
- **Bridge signals** **[Firmware]**: one active-high enable output (PC10) and one status input (PC11; high means available), shared by both vents. Their connection to the AT8833 has not been traced **[Inferred]**.
- **Behaviour.** During drying, firmware opens both vents when filtered chamber air reaches target or the heater thermistor remains at least target minus 4 °C for eight seconds; a warm start can request them open sooner. It closes them after a pause, stop or fault, and flags feedback that contradicts an accepted position for one second **[Firmware]**. Stock closes them when drying completes **[ELEGOO]**.

## 9. Spool drive

- **Motor.** Marked `28byj28-j4??4`, `DC 24V`, `1:32`, `Kelimotor` **[Device]**. It sits in a "motor compartment assembly" connected to `DRIVE` **[ELEGOO]**. A related 28BYJ28-03 is a geared stepper, but is a different 12 V, 64:1 variant; it does not establish this motor's exact specifications or wiring **[Component]**.
- **Signals.** Firmware generates step, direction and enable (PC3, PC2, PC1) with a timer interrupt **[Firmware]**. These signals and the related motor listing suggest a stepper and an intervening driver stage, but the motor type, wiring and driver location have not been confirmed **[Inferred]**.
- **Timing** **[Firmware]**: ramps from 125 to 500 steps/s in 650 ms, 40 µs step pulse. Continuous mode runs at 50–100 % of 500 steps/s. Interval mode runs at full speed for 60 s, 1 to 5 times per 10 minutes.
- **Support rollers.** Separate front and rear roller assemblies **[ELEGOO]**.

## 10. Other parts

- **Buzzer.** Tones are generated by toggling PA10 **[Firmware]**. Sold as "Audible Fault Alerts" **[ELEGOO]**.
- **Serial.** UART is disabled by default; when enabled, the debug pins provide 9600 baud, 8N1 software UART: PA14 (`CLK`) transmits and PA13 (`DIO`) receives **[Firmware]**. Use an isolated 3.3 V TTL adapter as described in [docs/uart-experiment.md](uart-experiment.md).
- **Casing.** PC and PA, with a UL 94 V-0 inner shell **[ELEGOO]**.

## 11. Firmware pin map

Values in the third column are the `pinMode` argument from [firmware/drivers/board.hpp](../firmware/drivers/board.hpp). File paths are under `firmware/`.

| Pin | Use | Mode value | File |
| --- | --- | --- | --- |
| PA0 | Heater thermistor, ADC channel 0 | `0x0` (analog) | `drivers/hal/thermistor.cpp` |
| PA1 | Exhaust vent closed-position switch | `0x8` (input) | `drivers/hal/exhaust_vent.cpp` |
| PA2 | Lid sensor | `0x8` (input) | `drivers/hal/lid_sensor.cpp` |
| PA8 | Fan PWM | `0xB` (alternate-function output) | `drivers/hal/fan.cpp` |
| PA9 | Fan tachometer | `0x8` (input) | `drivers/hal/fan.cpp` |
| PA10 | Buzzer | `0x3` (output) | `drivers/hal/buzzer.cpp` |
| PA13 | SWDIO, serial receive | `0x8` (input) | `uart.cpp` |
| PA14 | SWCLK, serial transmit | `0x2` (output) | `uart.cpp` |
| PB1 | Heater on/off | `0x2` (output) | `drivers/hal/heater.cpp` |
| PB6 | I²C clock, touchscreen bus | `0x6` (open-drain) | `drivers/i2c.cpp`, `app.cpp` |
| PB7 | I²C data, touchscreen bus | `0x6` (open-drain) | `drivers/i2c.cpp`, `app.cpp` |
| PB10 | I²C clock, chamber sensor bus | `0x6` (open-drain) | `drivers/i2c.cpp`, `app.cpp` |
| PB11 | I²C data, chamber sensor bus | `0x6` (open-drain) | `drivers/i2c.cpp`, `app.cpp` |
| PB12 | Touch controller reset | `0x3` (output) | `drivers/hal/touchscreen.cpp` |
| PB13 | Touch controller interrupt | `0x4` (input) | `drivers/hal/touchscreen.cpp` |
| PC0 | Inlet vent closed-position switch | `0x8` (input) | `drivers/hal/inlet_vent.cpp` |
| PC1 | Spool drive enable (active low) | `0x3` (output) | `drivers/hal/stepper.cpp` |
| PC2 | Spool drive direction | `0x3` (output) | `drivers/hal/stepper.cpp` |
| PC3 | Spool drive step | `0x3` (output) | `drivers/hal/stepper.cpp` |
| PC6 | Exhaust vent: drive toward closed | `0x3` (output) | `drivers/hal/exhaust_vent.cpp` |
| PC7 | Exhaust vent: drive toward open | `0x3` (output) | `drivers/hal/exhaust_vent.cpp` |
| PC8 | Inlet vent: drive toward open | `0x3` (output) | `drivers/hal/inlet_vent.cpp` |
| PC9 | Inlet vent: drive toward closed | `0x3` (output) | `drivers/hal/inlet_vent.cpp` |
| PC10 | Vent bridge enable | `0x3` (output) | `drivers/hal/vent_bridge.cpp` |
| PC11 | Vent bridge status | `0x8` (input) | `drivers/hal/vent_bridge.cpp` |
| PD6 | LCD reset | `0x3` (output) | `drivers/hal/display.cpp` |
| PD13 | LCD backlight on/off | `0x3` (output) | `drivers/hal/display.cpp` |
| PD0, PD1, PD4, PD5, PD7, PD8–PD11, PD14, PD15 | LCD bus (EXMC) | `0xB` (alternate-function output) | `drivers/hal/display.cpp` |
| PE7–PE15 | LCD bus (EXMC) | `0xB` (alternate-function output) | `drivers/hal/display.cpp` |

EXMC pin functions **[Inferred]** from the standard GD32F30x pinout: data D0–D15 on PD14, PD15, PD0, PD1, PE7–PE15 and PD8–PD10; read strobe `NOE` on PD4; write strobe `NWE` on PD5; chip select `NE1` on PD7; address A16 on PD11.

## 12. Mechanical notes for opening the unit **[ELEGOO]**

- **Bottom cover.** Four screws, 2.5 mm Allen key. The H01 error page says 2.0 mm.
- **Air duct protection assembly.** Four screws, 1.5 mm Allen key.
- **Mainboard.** Four Phillips screws. Unplug the power before touching cables.
- **Power supply board.** Four Phillips screws, plus five terminal screws for the cables. It has a protective cover over the wiring area.
- **Fan assembly.** Two Phillips screws.
- **Temperature and humidity sensor board.** One screw.
- **microSD slot.** On the mainboard, behind the top of the touchscreen.

## 13. Not identified or unverified

- The `AT8833` package/suffix, its supply voltage, and whether it is connected to the firmware's vent signals and the vent motors.
- The `U2` IC and pad functions on the `SPA001_wet_V1.1` vent board.
- Which of `VALVEA` / `VALVEB` is the exhaust vent and which is the inlet vent.
- The touch controller part number.
- The humidity sensor part marking (expected to be an AHT20 or compatible).
- The spool motor's full part number, type and coil wiring, and where its driver sits.
- The exact text of the power supply board label, including its date.
- The exact Winbond flash part number, and whether the stock firmware uses it.
- The crystal frequency (8 MHz is inferred).
- Whether code-area instruction fetch stalls during a data-area page erase on the GD32F303, and the IRC40K tolerance that sets the watchdog timeout.
- The heater's power rating and switching device. The stock product is rated 150 W at 220 V and 130 W at 110 V **[ELEGOO]**.
