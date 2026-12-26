# MenoMate standalone bench firmware

> **Warning — unit-specific flags enabled in this checkout:** `menomate_drv8833_standalone.ino` currently has both `ntcCalibrated = true` and `cutoffVerified = true` for the commissioned bench unit. Before flashing a new, uncalibrated, or unverified board, set both flags to `false` and follow the off-body checks below.

Open `menomate_drv8833_standalone.ino` in Arduino IDE. Use **ESP32C3 Dev Module**, Arduino-ESP32 **3.x**, **USB CDC On Boot enabled**, and **115200 baud**. Serial Monitor accepts one lowercase command at a time. Any line-ending setting works. No wireless connection is needed.

## Bench wiring

| ESP32-C3 | Connection |
|---|---|
| GPIO 0 | Junction between the measured 1.92 kΩ upper divider resistor and the 222 NTC lower leg. The 104 capacitor stays across GPIO 0 and GND. |
| GPIO 4 | DRV8833 IN1. IN2 to GND. |
| GPIO 5 | DRV8833 IN3. IN4 to GND. |
| GND | Driver GND and actuator supply return. |

Motor goes across OUT3 and OUT4. The heater and independent NC cutoff go in series across OUT1 and OUT2. Keep the pad disconnected for wiring checks and passive sensor calibration. Use USB for the controller and a separate current-limited supply for the actuators at their verified voltage. The two driver channels share the same driver supply. Verify the supply and load current limits before assembly. Check that both outputs stay off through power-up and reset before attaching the heater. Software configures the GPIOs only after boot.

## Commands

| Key | Behavior |
|---|---|
| `?` | List commands |
| `n` | Show sensor voltage, resistance, temperature, output state and fault |
| `v` | Toggle the 100 ms NTC trace. Send again to return to one line per second. |
| `m` / `w` / `p` / `g` | Five seconds of steady, wave, pulse or grain vibration |
| `t` | Diagnostic motor pulse at 100% duty for 250 ms. Use it with a current-limited supply at the motor's verified voltage. |
| `+` / `-` | Raise or lower vibration level. After startup, the selected duty sets the peak for every pattern at 75%, 85%, or 95%. |
| `b` | Off-body heater check for five seconds after the independent cutoff is verified. Powers the pad for up to three one-second bursts. |
| `a` | Off-body thermometer comparison at a 37 °C NTC target. Allows up to 90 seconds to warm up, then holds near the target for 60 seconds. Requires a verified installed cutoff. Keep `ntcCalibrated = false` until the reference measurements have been fitted and checked. |
| `c` | Off-body combined-load check after the independent cutoff is verified. Motor runs for five seconds. The heater starts 500 ms later and pulses while the motor runs. |
| `h` / `j` / `k` | Heat at a 35 / 38 / 42 °C pad setpoint for up to 30 minutes, once unlocked |
| `s` | Stop both outputs |
| `r` | Clear a latched heat fault after inspection, with a valid reading at or below 38 °C. Outputs stay off until a fresh start command. |

The driver receives 20 kHz motor PWM. All normal patterns share the same startup at a given level. The ramp starts at 75%, reaches 85% for levels 1 and 2 or 95% for level 3 over 150 ms, and holds through 250 ms. After startup, Steady holds the selected duty. Pulse switches between that duty and off, with no extra restart boost. Wave cycles between the selected duty and about 90% of that duty four times in five seconds. Grain uses its existing short duty steps, scaled to the same peak. Equal peak duty does not guarantee identical perceived strength across patterns with different timing.

Recheck whether Pulse resumes after each pause at level 1. Only the combined-load diagnostic runs both actuators. Commands received during an active session do not queue another session. If normal startup will not move the motor, use the full-duty diagnostic `t` with the heater disconnected. If `t` runs but the motor remains still, check VCC under load, the J1/EEP enable, and the connections from GPIO 5 to IN3 and from OUT3/OUT4 to the motor. If the motor stalls or buzzes, stop it and check supply voltage, current limit and duty.

## Off-body check before calibration

Verify the heater's rated voltage, current-limited supply and installed independent cutoff first. Set `cutoffVerified = true`, leave `ntcCalibrated = false`, and upload the sketch. Place the pad unfolded on a heat-resistant bench surface and keep the motor disconnected. Secure the NTC and a separate contact probe to the pad. Keep the physical power disconnect accessible.

Record the starting temperature and NTC voltage, then send `b` once. The heater turns off automatically after the five-second check. Send `s` to stop early. Watch for the raw NTC voltage to fall and the reference probe to show a rise during or just after the check. A small pad may show only a small change in this time. A measurement from this check does not establish calibration, temperature regulation or suitability for body contact.

## Combined-load check

Complete the individual motor and heater checks first. Verify both loads are rated for the shared driver voltage and that the current-limited bench supply, wiring and carrier can support their combined current. Disconnect the ESP32-to-driver 5 V jumper. Use USB for the ESP32, bench power for the driver, and join their grounds. Do not use battery power for this initial check.

Send `c` once. The motor runs for five seconds, with a 250 ms startup pulse followed by 80% duty. Heat starts after 500 ms and is powered for up to 2.5 seconds total during the overlapping test. Both stop on timeout, `s`, serial disconnect when detected, or an NTC fault. Watch the driver rail and supply current, motor behavior, pad temperature and ESP32 resets. If the motor stalls, the rail sags substantially or the controller resets, use the physical disconnect. This command checks overlap after motor startup and does not test simultaneous startup, continuous operation or portability.

**Bench observation.** The operator reported that the heater and motor ran together during the short check. The vibration felt slightly uneven while both were active. Driver voltage and current were not logged, so the cause of the variation, battery performance, and longer combined operation remain unverified.

## Calibrate before enabling closed-loop heat

For an on-pad comparison, secure the NTC bead and the thermometer's contact tip next to each other on the same face of the unfolded pad. Use the same off-body setup as the heater check, with the motor disconnected. Record both readings at room temperature if the reference covers it, then send `a`. The 60-second comparison starts when the estimated NTC temperature first reaches 37 °C. The heater continues to cycle around the target during the hold and stops automatically when the time expires. Watch the independent thermometer throughout. Send `s` or cut bench power if the thermometer reaches 40 °C. This is a limit for this comparison, not a skin-use temperature specification.

Record the contact thermometer's °C, the NTC estimate in °C, and the NTC mV from the same line of the serial log when the readings have stabilized. Take a few paired readings during the hold. One pair estimates a local offset. Use two stable pairs at different temperatures for the two-point fit below, then verify it independently.

Each line shows the raw ADC reading, the heater state when it was sampled, and how long it had been in that state. `off-sample` is the most recent temperature taken at least 100 ms after heater power was switched off. Regulation and the app use this value during controlled heat. The raw ADC readings are still checked for faults. Use `v` to inspect changes around a switch, and compare the off-sample temperature against a contact thermometer beside the NTC on the same face of the pad.

1. Measure actual divider supply voltage and enter it as `dividerMv`. Enter the measured fixed resistance as `fixedOhms`.
2. Put the original NTC and a calibrated contact reference next to each other on a stable surface. Record reference temperature and the NTC's printed resistance at two temperatures spanning the intended range. Use a third point to check the result. Compare after the readings have settled. The initial temperature estimate uses a provisional beta of 3950 K.
3. With absolute temperatures T1 and T2 in kelvin and corresponding resistances R1 and R2, calculate `betaKelvin = ln(R1/R2) / (1/T1 - 1/T2)`. Calculate `ntcOhmsAt25C = R1 * exp(-betaKelvin * (1/T1 - 1/298.15))`. Enter both calibrated values and verify the displayed temperature against the independent third reading.
4. After verifying the calibration and independently checking that the installed cutoff opens the heater circuit, set `ntcCalibrated` and `cutoffVerified` to `true` and upload again. Inspect the pad with a separate temperature probe off-body. Check idle output, stopping, sensor unplug behavior, overshoot and residual heating. Use an accessible physical power disconnect. The firmware cannot verify the cutoff or detect every thermistor contact failure.

Calibrated heat uses 600 ms windows. At least 3 °C below target, settings below 40 °C can use a 420 ms pulse. Settings from 40 to 42 °C use up to 480 ms per window (80% duty) until about 0.65 °C below target. Below 40 °C the boost tapers toward 360 ms once it is within 1 °C of target. Across all normal settings the transition from warm-up to hold tapers between 0.65 °C and 0.25 °C below target, then holds at up to 300 ms per window (50% duty). The next pulse requires a valid sample taken at least 100 ms after heater power switched off. At target, the base pulse follows the adaptive maintenance estimate. The hold curve supplies more of the available power just below target. Just above target it backs off gradually, then requests zero at 0.2 °C above the selected target. After a 0.04 °C deadband, successive settled samples can trim the pulse by up to 20 ms, adding heat when cooling and reducing it when warming. The trim fades to zero at both ends of the taper, and the usual maximum pulse still applies. The 37 °C thermometer comparison retains its 300 ms maximum and existing hold taper, with no trend adjustment. These are controller settings based on the thermistor, and the pad surface can respond differently. `top-up` shows the planned on-time for the current window in either mode. Both stop if the heater-off sample is older than 700 ms. The `b` and `c` bench checks retain their two-second windows. Calibrated heat trips at 43 °C on the NTC and times out after 30 minutes. The comparison and timed checks retain the 41 °C trip. The firmware records the sensor readings at a thermal fault after turning off the outputs. These are off-body bench settings. The independent NC switch remains a hardware backup.

Serial disconnect stops a USB-controlled session when detected by USB CDC. Reconnection does not restart outputs. The short USB combined diagnostic is available separately from the phone controls.

Normal heat seeds a bounded maintenance estimate from the start-to-target gap or a target-specific minimum, whichever is higher. The minimum interpolates between 110 ms at 35 °C, 170 ms at 38 °C, and 280 ms at 42 °C so a warm restart retains holding power. The estimate rises slowly if the settled temperature stays just below target and decreases faster above target. It fades to zero at the existing upper hold limit and stays within the pulse cap for that target. Normal heat spreads the requested on-time across fifteen 30 ms slots, then keeps power off for the final 150 ms of each 600 ms window. Warm-up requests above 420 ms use a sixteenth slot and reserve the final 120 ms off. Holding power remains capped at 300 ms and uses the longer quiet interval. The thermometer comparison and timed checks retain their original pulse timing.

## Phone controls

1. Before flashing an enclosed unit, provide a private six-digit PIN in `wearable_pairing_pin.local.h` using `#define MENOMATE_PAIRING_PIN 123456` with a unique value for that unit. Give the PIN to the owner on a setup card. The local header is ignored by Git. Use the updated app with protocol version 7. The USB `i` command remains available for development units.
2. In **Device**, scan for **MenoMate-Wearable** and connect. Enter the PIN at the Android Bluetooth pairing prompt on first setup. The ESP32 and phone remember that Bluetooth bond. On later power-ups, connect normally and start heat or vibration in the app.
3. Tap **Stop** or press BOOT on the wearable to stop the active session. Keep the physical power switch accessible. The firmware stops on disconnect or after 1.5 seconds without a keepalive. A new session requires an explicit start.
4. On Android, allow notifications to use the ongoing wearable notification and its **Stop** action during screen-off operation. The app reports an error if the Android service cannot start. USB diagnostics remain available for commissioning. The device advertises when powered and disconnected. Controls become available after Bluetooth authentication. Heat and vibration can run together. Start either output, then start the other from the same Device screen. Stop heat, Stop vibration, and each normal 30-minute timeout affect only that output. Stop both, a fault, or BLE link loss stops both. Verify the combined load off-body with the intended supply. Heat also requires verified cutoff and sensor calibration.

If the NTC becomes invalid or stale, the heater stops. Once three consecutive settled readings are valid, below the 43 °C firmware trip, and span no more than 0.5 °C, a new heat session can be started. Overtemperature faults still require manual clearing.

Heat settings are thermistor targets. Validate the hottest skin-facing point and independent cutoff with the assembled enclosure and intended power supply before body contact.

## BLE protocol

The service and characteristic UUIDs are unchanged. Version 7 uses the same 13-byte frame as version 6, with the header `4d 4d 07`. The active vibration pattern and heat selection may both be present. Fields carry connection and PWM flags, pattern, level, duty, signed little-endian centi-Celsius, faults, heat flags, heat selection, and target. Heat flags bits 0–3 indicate cutoff verified, calibrated, armed, and output on. Selection 0 is idle, 4 is the service thermometer comparison, and 5 is a requested target.

Commands are `00` stop, `01 pattern level` vibration start, `02 selection` heat comparison, `03` session keepalive, `04 target` normal heat start, `05` stop heat, and `06` stop vibration. The target is an integer from 35 through 42. Patterns 1–4 are Steady, Wave, Pulse, and Grain. Levels are 1–3. Use the updated app with version 7 firmware so vibration receives the same keepalive protection as heat. USB commands retain their diagnostic durations.
