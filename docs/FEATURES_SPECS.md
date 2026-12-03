# ELEGOO H1 HT features and specifications

**Scope.** Stock **H1 HT filament dryer** features and specifications published by ELEGOO, collected on 2026-12-03. Repository findings are identified separately; for custom firmware see [README.md](../README.md), and for internals see [HARDWARE.md](HARDWARE.md). Wording is condensed; figures are as published.

## Sources

| Source | URL | Notes |
| --- | --- | --- |
| Product page | <https://us.elegoo.com/products/h1ht-filament-dryer-box> | Variant 44479762038887 ("H1 HT"). Listed at $80.00 USD, with a two-pack "H1 HT × 2" at $140.00 USD (at time of retrieval). |
| FAQ | <https://wiki.elegoo.com/en/faq/h1-ht> | "H1 HT FAQ", ELEGOO Wiki. Created 2026-08-19, last updated 2026-11-17. Labels such as A6 or C5 below are its question IDs. |
| Firmware update guide | <https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide> | ELEGOO's stock update procedure and microSD requirements. |
| Repository comparison | [docs/drying-research/01-firmware-comparison.md](drying-research/01-firmware-comparison.md) | Analysis of factory firmware v1.2.5, distinguished below from ELEGOO's published claims. |

## Summary

- **Purpose.** A standalone FDM filament dryer that removes moisture by heating and circulating air (A1). It needs only a power source and does not depend on a printer (A5).
- **Headline claims (product page).** 85 °C high-temperature drying, rotating spool for even drying, automatic moisture venting, control through 11 presets.
- **Claimed benefit (product page).** Before drying: brittle filament, rough surface, stringing, poor layer adhesion. After drying: stronger parts, smooth surface, clean details, reliable prints.

## Features on the product page

| Feature | What ELEGOO states |
| --- | --- |
| 85 °C high-temperature drying | Up to 85 °C, covering everyday materials such as PLA and PETG and high-temperature filaments such as PA and PC. |
| Even drying across the entire spool | The spool rotates automatically during drying for consistent heat exposure. |
| Active dehumidification | Dual automatic vents release humid air during drying, then seal to keep moisture out. |
| Bypass outlet | A dedicated filament outlet for TPU and fibre-reinforced materials. |
| Drying control | Drying status at a glance, 11 preset filament modes, or custom settings, on a 3.5-inch touchscreen. |
| Safeguards | Overheat protection, flame-resistant inner shell, lid-open detection, fan-malfunction detection, audible fault alerts. |
| No brand lock-ins | Works with virtually all FDM printers; no proprietary ecosystem. |

## Features and behaviour described in the FAQ

### Drying

- **Method.** Heating plus circulating airflow (A1).
- **First use (B3–B4).** Place desiccant in its compartment and the spool on the two support rollers. Check that the spool turns freely, is not tilted or tangled, and has its filament end secured; select a program and close the lid. Completion is indicated on screen and by a buzzer.
- **Spool rotation (C4).** Recommended. Different sections of the spool pass through the heated airflow. Disable it when filament is fed continuously to a printer through the outlet.
- **Air valves (C8).** They close automatically when drying is complete. With the desiccant in the chamber this slows re-absorption of moisture for short-term storage.
- **Lid detection (C7).** With detection enabled, opening the lid pauses heating and closing it resumes. Frequent opening lengthens the effective drying time.
- **Drying records (C11).** None are saved, and there is no drying history.
- **Assessing dryness (C5–C6, D4).** Consider the material's recommended duration, the trend and stabilization of chamber humidity, and whether moisture-related printing symptoms improve. Chamber RH is only a reference, not a direct measurement of filament moisture; severely degraded filament may not recover its original properties.
- **New filament (D5).** Drying is not necessarily needed if vacuum packaging is intact and there are no moisture symptoms. ELEGOO recommends it for damaged packaging, humid transport or storage, moisture symptoms, highly moisture-sensitive materials such as PA and PVA, or demanding engineering applications.

### Control and display

- **Screen.** 3.5-inch colour touch screen (A1). ELEGOO says the main screen shows chamber temperature and relative humidity (C5).
- **Stock temperature indicator colours (C5).** Green below 47 °C, yellow from 48 to 62 °C, red from 63 °C. The FAQ does not specify 47 to below 48 °C or above 62 to below 63 °C.
- **Stock humidity indicator (C5).** Low 0–30 % RH, medium 31–50 % RH, high above 50 % RH. The FAQ does not specify values above 30 and below 31 % RH.
- **Custom Mode (C2).** Temperature 45–85 °C, duration 0.5–12 h.
- **Choosing parameters (C3).** Priority order: the filament maker's recommendation, then the matching preset, then Custom Mode within the material's limits.

### Filament and spool support

- **Filament diameter.** 1.75 mm only. 2.85 mm and 3.0 mm are not supported (A3).
- **Spools (A3).** Width 50–68 mm, diameter ≤ 200 mm. Common 1 kg spools are supported.
- **Not supported (A4).** 2 kg and 3 kg spools, and loose filament without a spool. The chamber and rolling mechanism are designed for standard spools.
- **Temperature reach (A2).** 85 °C meets common consumer filaments and some engineering filaments.

### Filament outlets and printer connection

- **Two rear outlets (B6).**

  | Outlet | Recommended for | Reason |
  | --- | --- | --- |
  | Upper | TPU and other flexible filaments; PA-CF and other fibre-reinforced rigid filaments | Less bending |
  | Lower | PLA, PETG, ABS and other common filaments | |

- **Printing while drying (C10).** The standard workflow is "dry first, then print". For feeding straight from the dryer: disable spool rotation, keep the spool free to turn, avoid tight PTFE bends, and stay within the material's temperature limit.
- **Printer connection (F1).** Outlet → PTFE tube → printer inlet, using the pneumatic fitting.
- **Multi-material systems (F2).** AMS, CFS and similar systems may work if they accept external filament through a PTFE tube. Compatibility depends on the feeding structure.
- **Runout sensor (F3).** H1 HT → PTFE tube → runout sensor → printer feeding system.
- **Older printers (F4).** Usable as an external spool: H1 HT → PTFE tube → runout sensor → print head.

### After drying and storage

- **Print-ready storage (product page).** Up to 10 days at 25 °C and 60 % RH.
- **Short-term only (E2).** ELEGOO does not recommend the H1 HT as a long-term storage box. Use a vacuum bag or airtight container for long storage.
- **Desiccant (B7, E3).** Silica gel, in the chamber's desiccant compartment. Do not use water-soluble salt-based desiccants such as calcium chloride.
- **Use promptly (E4).** Print as soon as possible after drying; for PA and PVA, reseal immediately after use.

### Power and noise (A6)

- **Rated power.** 150 W at 220 V, 130 W at 110 V.
- **Energy.** About 0.386 kWh for 8 h at 85 °C, 25 °C ambient, 220 V. This is 48.25 W averaged over that test, not the instantaneous or rated power.
- **Noise.** About 36 dB maximum in laboratory tests, with about 27 dB ambient.

## Presets (FAQ C1)

| Filament | Temperature | Duration |
| --- | --- | --- |
| PLA | 55 °C | 8 h |
| PETG | 65 °C | 8 h |
| TPU | 70 °C | 8 h |
| ABS | 70 °C | 8 h |
| ASA | 80 °C | 8 h |
| PET | 80 °C | 8 h |
| PP | 80 °C | 8 h |
| PC | 80 °C | 8 h |
| PA | 80 °C | 8 h |
| PAHT-CF | 80 °C | 8 h |
| PVA | 80 °C | 8 h |

Selecting the filament applies the preset automatically.

ELEGOO lists 11 presets, while the repository's [factory v1.2.5 analysis](drying-research/01-firmware-comparison.md) reports 12. That analysis does not identify the additional stock preset, so its identity remains unverified.

## What's in the box (FAQ B1, product page)

| Item | Quantity |
| --- | --- |
| H1 HT filament dryer | 1 |
| Power cord | 1 |
| PTFE tube | 1 |
| Pneumatic fitting | 1 |
| Desiccant | 2 |
| User manual | 1 |

## Specifications (product page)

### Drying parameters

| Item | Value |
| --- | --- |
| Preset filaments | 11 types: PLA, PETG, TPU, ABS, ASA, PET, PP, PC, PA, PAHT-CF, PVA |
| Drying temperature | 45–85 °C (113–185 °F) |
| Drying time | 0.5–12 hours |

### Product

| Item | Value |
| --- | --- |
| Dimensions | 280 × 256 × 126 mm |
| Net weight | 1.55 kg |
| Gross weight | 2.26 kg |
| Casing material | PC, PA |
| Display | 3.5-inch full-colour touchscreen (English/Chinese) |
| Inner shell flame rating | UL 94 V-0 |
| Ambient temperature | 5–40 °C (41–104 °F) |
| Filament diameter | 1.75 mm |
| Spool compatibility | Width 50–68 mm; diameter 197–202 mm |
| Noise level | ≤ 38 dB (measured in a 27 dB environment) |
| Reference power consumption | 0.386 kWh (220 V, 25 °C ambient, 85 °C drying for 8 h) |
| Printer compatibility | Universal, works with all brands |

### Electrical

| Item | Value |
| --- | --- |
| Power input | 100–240 VAC, 50/60 Hz |
| Rated power | 150 W at 220 V; 130 W at 110 V |

### Advanced features

| Feature | Value |
| --- | --- |
| Rotating drying | Supported |
| Lid-open detection | Supported |
| Active dehumidification | Supported |
| Print-ready storage | Up to 10 days (25 °C, 60 % RH) |

## Stock firmware updates

- ELEGOO's update guide specifies a FAT32 microSD card smaller than 32 GB. It directs users to copy the official `.bin` file and `pic` folder to the card root without renaming them.
- With the prepared card inserted, the update starts automatically when the device detects the files at startup. Do not disconnect power or remove the card during the update. After completion, power off, remove the card and check the version in Settings; follow the guide's disassembly and reassembly instructions.
- The device may modify the update files. ELEGOO recommends copying a fresh set for another update.

## Placement and operating conditions (FAQ B2)

- Indoor use only, on a stable and level surface.
- At least 10 cm of clearance behind the device for moisture exhaust and heat dissipation.
- Do not block the air inlet or outlet.
- Keep away from moisture and flammable materials. Keep children and pets away during operation.

## Where the product page and FAQ differ

| Item | Product page | FAQ |
| --- | --- | --- |
| Spool diameter | 197–202 mm | ≤ 200 mm |
| Noise | ≤ 38 dB | About 36 dB maximum |

## FAQ and factory firmware analysis

The FAQ describes the main-interface temperature as chamber temperature. The repository's [factory v1.2.5 analysis](drying-research/01-firmware-comparison.md) identifies the Home **Heater** tile as a filtered heater-thermistor reading; the two measurements should not be assumed interchangeable.
