# Beta 0.18 release notes

Beta 0.18 adds continuous spool rotation, hardware I²C for the touchscreen and chamber sensor, and optional UART telemetry. Humidity programs can now use the time the **chamber air** actually spends at the selected temperature. The Home screen shows the measured chamber temperature and accumulated minutes at temperature. At the end of the cycle, the dryer shows the total and the reason it stopped. [Download and installation instructions](../README.md#install)

## Spool rotation

Before starting a cycle, open **Drying options → Spool rotation**. Tap the row to select a mode.

| Mode | What the spool does during drying |
| --- | --- |
| **Off** | Stays still. |
| **Interval** | Turns for one minute every five minutes. This is the default for an existing profile with rotation enabled. |
| **Continuous** | Turns throughout the drying phase once the fan provides feedback. |

The dryer saves your selection. The motor stops when the cycle pauses, encounters a fault or ends.

## Set up a humidity program

Open **Home → Set time → Humidity drying**. Set the temperature, maximum active runtime and relative humidity (RH) target. Under **Min. time at temp**, choose a minimum in 30-minute increments. The highest allowed minimum is 30 minutes below the maximum runtime. With a 30-minute maximum, early stopping is disabled. Shortening the runtime below an existing minimum resets the field to **No early stop**. Choose **Save current profile** to save the settings under a name.

**No early stop** is the default for new programs and imported 0.17 humidity profiles. You can run a full timed program and read the time at temperature before choosing a minimum for a particular spool. The maximum runtime includes warm-up and excludes pauses. The cycle ends at that limit even if the humidity target or minimum time has yet to be reached. Follow the temperature and exposure limits for the specific filament and spool.

### How time at temperature is counted

- During active drying, the lid must be closed, the chamber and heater readings must be fresh and valid, the fan must report feedback, and both vents must have reached their requested open position. The closed-position switches must remain consistent with that state.
- Both the current and filtered chamber temperatures must stay within ±2 °C of the target for five consecutive minutes before the timer starts accumulating. A sensor failure, an open lid or a gap longer than 300 ms between observations restarts qualification. Time already earned stays with that session.
- For early completion, the profile minimum must be met and humidity must remain at or below target for 20 consecutive minutes while the chamber qualifies. The firmware checks both the measured RH and RH adjusted to the target temperature. This prevents a brief temperature rise from triggering completion. The humidity window can overlap the minimum time.
- After a pause or restart, the chamber must qualify again and a new humidity window begins. For ordinary profiles, the flash journal saves whole seconds at temperature with the existing checkpoints. Older records start with zero known exposure. Historical extended timed sessions retain their total and remaining runtime, but their exposure counter restarts after power loss.
- Start a new session when you change spools. Resuming credits the previous exposure to the spool still in the dryer.

## Vents, heating and telemetry

Both vents open after warm-up and stay open during normal drying. If a closed-position switch contradicts the accepted position for a full second, the dryer reports a vent fault. The P01 warm-up check now credits a warm heater reading for up to one hour. If both heater and chamber subsequently stay below their warm-up bands for an hour, the dryer pauses. A chamber already at temperature can legitimately keep the heater off. The watchdog, overtemperature cutoff and heater interlocks remain active. [Drying research and test plan](drying-research/README.md)

Enable **Settings → Experimental → UART** to log the cycle phase, setpoint, qualified seconds, heater output time and other measurements. [Connection guide and field definitions](uart-experiment.md)

## Hardware and verification

Supported board: **SPA001-MB V1.2**, **GD32F303VET6**. I2C0 drives the touchscreen on PB6/PB7. I2C1 drives the chamber sensor on PB10/PB11. Both use 100 kHz standard mode. After installation, **Settings → About** shows **Beta 0.18**.

The application is 226,860 bytes. The ZIP contains one padded microSD update file of 262,692 bytes.

| File | SHA-256 |
| --- | --- |
| `ELEGOO_H1_HT_Beta_0.18.zip` | `dd2c3058ce4a9f6822964316934690f532278995815cd0cce7c4b02a783a2754` |
| `ELEGOO_DryerBox.bin` inside the ZIP | `4e17472da169e9573284589fb478ab80b6210d812f26a3cdfd3ed311829fbb5f` |

The build and software tests passed with ARM GCC 14.2.1, host GCC 15.2.0, LVGL 8.3.11 and Unicorn 2.1.4. Coverage includes cycle timing, journal recovery, touchscreen controls, ARM outputs, UART, rotation and both I²C controllers. Bus tests exercise writes, reads of one to seven bytes, NACKs, timeouts and subsequent successful transfers. Cycle tests cover low RH in a cold chamber, a fault at the time limit, lost vent position, warm air with a cooler heater, pause, recovery and sensor interruptions.

I²C signals, continuous operation with a loaded spool, thermal response and moisture remaining in the inner windings still need measurements on a physical dryer. [Device test plan](drying-research/03-test-plan.md)
