# ELEGOO H1 HT drying test plan

Measure water remaining in the inner windings of a full spool. Compare cycle time and energy only after checking that the filament meets the agreed moisture limit. This protocol proposes tests and acceptance criteria. It does not report physical results.

## Experimental design

Use one dryer and board revision. Record the source and SHA-256 of each firmware image. Select one filament product, one lot and one spool type. For the fixed-time comparison, run factory v1.2.5, beta 0.17 and the candidate at the same temperature and sample at the same elapsed time from Start, including warm-up. Prusament PETG at 55 °C for six hours is one example for a compatible spool. Confirm the product and spool limits before testing. [Prusa drying guidance](https://help.prusa3d.com/article/drying-filament_332086)

Run the automatic endpoint separately. Compare beta 0.17 humidity mode with the candidate at the same setpoint and maximum runtime. Specify the RH target, qualified exposure minimum and timing rules in advance. Use a pilot to budget for warm-up and stabilization. Six effective hours cannot fit into six elapsed hours from a cold start. Extend the maximum only where the product and spool limits allow it. If a program times out, sample it and report the timeout.

Start with a pilot block of matched, independently conditioned spools. Use at least three independent blocks for the initial comparison and rotate the test order. Keep load, lid detection and rotation consistent. Start with a cooled chamber and record settings after each firmware change.

## Instruments and procedure

1. Match filament mass, spool geometry, winding density and initial conditioning. Weigh at 24-hour intervals until two successive changes fall within measurement uncertainty. Use a separately conditioned reference spool to estimate initial outer and inner moisture.
2. Verify balance repeatability at the working mass using ten remove-and-replace readings. Record resolution and drift. A 0.01 g readability is a starting point for a 1 kg spool. Include a conditioned empty spool and label of the same type as a blank for each exposure condition.
3. Log chamber air and air near the hub every five seconds at fixed, photographed positions. Record chamber RH and inlet temperature and RH. Check logger agreement before and after testing. A hub probe measures local air. Measuring the winding itself requires a suitable independent logger. Keep probes clear of moving parts and vents, and keep the lid and interlocks operational.
4. Record wall energy using an external meter. Synchronize it with the start event and logger timestamps. Save UART validity flags if using telemetry. An inactive closed-position switch reports only that the vent is not confirmed closed. [UART fields](../uart-experiment.md)
5. Weigh the loaded spool before starting. Use a clean, preweighed, heat-resistant sealed transfer container without desiccant. At the endpoint record the exact stop reason and Wh. Transfer consistently, cool to weighing temperature and weigh sealed. Repeat for blanks.
6. Compute corrected mass loss as loaded loss minus blank loss. Divide by initial net filament mass in kg for g/kg. Report combined uncertainty. Volatile compounds, blank variation and transfer moisture can affect the result.
7. Use a separate matched run to sample outer and predefined inner windings immediately at the endpoint. Seal them separately, record exposure time and ask the lab for water mass fraction and uncertainty. Choose a water-specific method suitable for the polymer with the lab. A follow-up drying run within the product limit can estimate additional removable mass, while absolute residual water requires a water-specific measurement. [ISO 15512](https://www.iso.org/standard/73834.html)

## Analysis and acceptance

Report peak temperatures, time in band, time until the coldest sensor holds the band for five minutes, temperature difference between positions, residual water by layer, actual stop reason and Wh. Report Wh per gram of corrected mass loss only when the denominator clearly exceeds uncertainty. Record raw readings, positions, calibration, firmware hash, spool lot and ambient conditions.

Agree on the residual-water limit and comparison margin before confirmation. Compare candidate and reference within each block and show paired differences and confidence intervals. Thousands of samples from one run still represent one replicate. Include faults and timeouts.

Require every inner-layer result, including uncertainty, to meet the product limit. Require the upper one-sided 95% confidence bound for excess residual water over the reference to fall below the prespecified margin. Then compare time and measured energy. Confirm a positive result on a second load or product before generalizing.
