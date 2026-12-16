# MenoMate firmware handoff

Use the [DRV8833 standalone sketch](../menomate_drv8833_standalone/menomate_drv8833_standalone.ino) for the current ESP32-C3 SuperMini. The [bench guide](../menomate_drv8833_standalone/README.md) contains the complete protocol and serial commands. The [hardware handoff](hardware-handoff.md) records the pinout, power findings and physical validation limits.

## How control changed

| Stage | Decision and reason |
| --- | --- |
| Relay checkout | Separate relay commands proved the pad and donor motor could operate. The relay path was retired for the wearable because it could only switch on or off and was unsuitable for motor PWM. |
| DRV8833 bench | Two independent H-bridge channels enabled heat regulation and patterned vibration. USB commands, timed tests and arming gates supported off-body bring-up. |
| Vibration tuning | Early low duty stalled the donor motor. A hard startup kick felt too strong and repeated bursts made patterns feel uneven. The current version uses a shared soft start and pattern envelopes referenced to the selected level. |
| Heat regulation | A long on/off band felt uneven and heater-on ADC readings shifted substantially. The controller moved to settled readings, distributed pulses and bounded maintenance power through the approach to target and hold. |
| Phone-operated wearable | Normal operation advertises at boot, connects from the app, and supports both outputs together. USB arming and short bench time limits were retired from normal use. Diagnostic modes retain their own limits. |
| Fault recovery and stops | Transient NTC recovery uses three consistent readings across the usable range. Heat and motor can be stopped independently. Stop Both remains available and safety shutdowns still disable both outputs. |

## Current control and safety

- GPIO4 drives the heater channel with software pulse timing in **600 ms** windows. GPIO5 drives the vibration channel with **20 kHz 8-bit LEDC PWM**. GPIO0 reads the **1.92 kΩ** pull-up and **2.2 kΩ, B = 3950 K** NTC model using eight-sample averaging and the beta conversion. The B value is the configured model.
- The app’s **Low 36 °C**, **Mid 38 °C** and **High 41 °C** presets use the same command as the whole-degree **35–42 °C** custom range. The **37 °C comparison** is a separate diagnostic mode. Legacy preset indices are defined in the protocol guide.
- Below 40 °C, requests can reach **420 ms** when cold and taper toward **360 ms** during the approach. Targets from 40 to 42 °C can request **480 ms** during warm-up. Hold is capped at **300 ms**, with a bounded, target-dependent maintenance estimate and a small settled-temperature trend correction. Normal heat distributes on-time across 30 ms slots and reserves a **150 ms** quiet tail, or **120 ms** during higher-duty warm-up. The next window requires a settled reading after at least **100 ms** without heat. The taper goes to zero at **target +0.2 °C**.
- The normal NTC trip is **43 °C**. The **41 °C** comparison and probe trip, ADC validity checks, raw and settled sample freshness checks, and independent NC cutoff are separate controls. A transient NTC fault stops the outputs and can clear after **three** valid heater-off readings below trip within a **0.5 °C** span. Start again from the app after recovery. A latched over-temperature fault still requires an explicit clear under its reset conditions.
- Vibration offers **Steady, Wave, Pulse and Grain** at three levels with nominal peaks of **75%, 85%, and 95%**. Pattern envelopes, motor startup and the rail determine the vibration felt. A shared **250 ms** startup ramp limits the initial burst.
- Normal heat and motor sessions each have a **30-minute** limit from their own start. Loss of BLE or expiry of the **1.5-second** keepalive lease disables both outputs. The Android foreground service sends the heartbeat and exposes a Stop action from its notification.

## BLE and bench commissioning

The firmware advertises as **MenoMate-Wearable**. The app uses authenticated bonding, stores the paired device for reconnect, and supports Forget followed by pairing again. Provision the **six-digit pairing passkey** through the ignored local header described in the bench guide. Keep deployed passkeys private. Normal startup and pairing require battery power and the app. BOOT and USB are available for service and diagnostics.

The BLE service is `00000001-e099-4d24-a5e9-1152a2818987`, with `00000002` write and `00000003` status on the same base UUID. The current firmware identifies as **v7** and uses binary commands and status. Start vibration (`0x01`), set heat target (`0x04`), keepalive (`0x03`), Stop Heat (`0x05`), Stop Vibration (`0x06`), and Stop Both (`0x00`) are defined in the [protocol guide](../menomate_drv8833_standalone/README.md#ble-protocol). Match app and firmware versions when checking individual stops.

Use the Arduino ESP32-C3 target with USB CDC enabled and a **115200-baud** monitor for off-body commissioning. In verbose logs, `off-sample` is the settled temperature used in regulation, `calibrated` is the latest ADC conversion, and `top-up` is the scheduled pulse duration in the current window. The sketch contains 37 °C comparison, heater probe, and combined-load commands for diagnosis. The checked-in calibration and cutoff flags show the selected build configuration. Use the physical test record to establish how those protections perform on the assembled unit.

## Findings and remaining work

- Heater-on readings sometimes appeared roughly **3–4 °C cooler** than settled samples. Keep this evidence with the wiring and supply observations. Ground or rail coupling is plausible. The measured cause remains open.
- The earlier fixed-duty runs showed the NTC could take most of the original 90-second window to approach 42 °C. The team also observed the pad feeling cooler before the NTC caught up. Temperature logs and brief peak comparisons cannot resolve that transient. The current duty law is a bounded response to those findings and still needs validation against a fast contact-surface trace.
- Hardware and app paths were tested in parts across revisions. The physical release acceptance check should cover a battery cold start, pair and reconnect, screen lock, simultaneous outputs, both individual stops, Stop Both, loss of BLE, transient versus latched faults, and temperature at the hottest contact point. The [hardware handoff](hardware-handoff.md#measurements-and-findings) records the battery power issue that can affect those checks.
- Future work includes recorded power and surface traces to tune maintenance, a reproducible board-specific build and provisioning process, firmware identification in support logs, and end-to-end device tests for registration, session completion and review persistence.
