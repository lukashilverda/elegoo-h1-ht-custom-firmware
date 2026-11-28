# Experimental UART

On the ELEGOO H1 HT with the **SPA001-MB V1.2** board, UART is off by default. Open **Settings → Experimental → UART** and confirm the restart. The dryer saves the setting. To restore the SWD pins to debugging duty, disable UART in the same menu and restart.

## Connect a serial adapter

Use a galvanically isolated USB-to-UART adapter with **3.3 V TTL logic levels** on the dryer side. Unplug the dryer before opening the enclosure. Connect the wiring with power disconnected and close the enclosure before operating the dryer.

| Dryer header | Isolated side of the adapter |
| --- | --- |
| **CLK** (PA14, dryer TX) | **RX** to receive telemetry |
| **DIO** (PA13, dryer RX) | **TX** to send messages |
| **GND** | **GND** |

Leave **RST** disconnected. Power the dryer from its own supply. Follow the adapter specifications for powering its isolated side. Disconnect the UART wiring before using SWD.

## Telemetry and messages

Open the adapter's port in a serial terminal at **9600 baud, 8 data bits, no parity, 1 stop bit (8N1)** with flow control off. The dryer sends one line approximately every second, including during drying and while you navigate the touchscreen.

```text
chamber_C:24.5,heater_C:26.1,rh_pct:48.0,lid_open:0,fan_rpm_est:1800,fan_fg_Hz:60.0,fan_pwm_pct:42,heat_on:0,exhaust_closed:1,exhaust_drive:0,exhaust_fault:0,inlet_closed:1,inlet_drive:0,inlet_fault:0,chamber_valid:1,heater_valid:1,rh_valid:1,ms:360000,target_C:55,phase:2,at_temp_s:0,heat_ticks:215400
```

| Field | Meaning |
| --- | --- |
| `chamber_C`, `heater_C`, `rh_pct` | Chamber air and heater temperature in °C, and relative humidity in percent. An invalid reading is sent as zero with the matching `*_valid` flag cleared. |
| `ms`, `target_C`, `at_temp_s` | Milliseconds since boot, setpoint in °C, and qualified seconds at chamber temperature. Added in beta 0.18. |
| `phase` | 0 idle, 1 warm start, 2 drying, 3 paused, 4 awaiting recovery, 5 finished. |
| `heat_ticks` | Cumulative SysTick samples with the heater output on since boot, nominally one sample per millisecond. Differences between readings estimate heater on-time. Both this counter and `ms` wrap at 2³². Use a power meter to measure energy. |
| `lid_open`, `heat_on` | A value of 1 indicates an open lid or an active heater output, respectively. |
| `fan_rpm_est`, `fan_fg_Hz`, `fan_pwm_pct` | Estimated RPM assuming two feedback pulses per revolution, measured feedback frequency in Hz and commanded fan duty in percent. |
| `exhaust_closed`, `inlet_closed` | 1 when the corresponding closed-position switch is active. A value of 0 means the switch does not report closed. |
| `exhaust_drive`, `inlet_drive` | Commanded direction. −1 closes, 0 disables the drive and 1 opens. |
| `exhaust_fault`, `inlet_fault` | 1 when the firmware reports a fault for that vent. |

To send a message to the display, type a line and end it with LF or CRLF. **Settings → Experimental → UART messages** shows the last eight nonempty lines in arrival order. Each line holds up to 96 printable ASCII characters. Restarting clears the history.

## Build and test

From `firmware/`, with ARM GCC, newlib-nano and LVGL 8.3.11 installed, run:

```sh
make package test preview
python3 hardware_test.py build/h1ht-beta-0.18.bin
```

The ZIP contains the microSD update file `ELEGOO_DryerBox.bin`. [Build requirements and installation guide](../README.md#install)
