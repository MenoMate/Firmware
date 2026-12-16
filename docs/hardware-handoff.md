# MenoMate hardware and enclosure handoff

This is the December 2026 prototype record. It covers the physical build, wiring, component choices, measured problems and the remaining work for an enclosed battery-powered wearable. The [firmware handoff](firmware-handoff.md) covers control, BLE and the test sequence. The [mobile and Core handoff](https://github.com/MenoMate/menomate-mobile/blob/new/docs/software-handoff.md) covers app behavior and session history.

## Evolution and design decisions

| Stage | What was tried | Decision |
| --- | --- | --- |
| Actuator proof | An early relay setup switched a flexible heating pad and a brushed ERM motor. Both were observed together in preliminary off-body checks. A later motor run sometimes resisted stopping until power was cut. | Keep the relay sketch as historical bench work. The motor fault was a reason to check switching, grounding and supply integrity. Its exact cause was unresolved. |
| Vibration selection | A small coin ERM felt too weak in the reported comparison. The stronger rectangular donor ERM was excessive at full power. | Retain the donor ERM for the tested build and tune its intensity and patterns with PWM. A replacement needs its voltage and startup current characterized. |
| Switching options | Discrete IRFZ44N, IRLZ44N, low-voltage AO3400A-class parts and LR7843 modules were considered. Gate enhancement at 3.3 V, sourcing and hand assembly complicated those paths. A DRV8825 carrier was identified during shopping. | Use one DRV8833 carrier for two independently controlled outputs. The selected motor driver path avoids a discrete gate-drive stage. The DRV8825 is a different driver and remains outside this build. [TI DRV8833 datasheet](https://www.ti.com/lit/ds/symlink/drv8833.pdf) |
| Physical materials | The team retained a commercial heating film, stronger ERM and original cell for early work. The foam and cloth/housing photographed during teardown provided packaging context. | The replacement controller, harness, firmware and application are the project work. Existing actuators served as components. The final custom chassis was a design direction without an archived dimensioned or validated assembly in this handoff. |

## Point-to-point harness

| From | To |
| --- | --- |
| One compatible 3.7 V Li-ion cell or holder leads | Protected TP4056 `B+` and `B−`, observing polarity |
| TP4056 protected `OUT+` | Latching master switch, then boost `IN+` |
| TP4056 protected `OUT−` | Boost `IN−` |
| Boost `OUT+`, adjusted to 5.0 V with the load disconnected | ESP32-C3 SuperMini `5V` and DRV8833 `VCC/VM`, via separate branches |
| Boost `OUT−` | Common return with separate branches to ESP32 GND and DRV8833 GND |
| ESP32 `GPIO4` | DRV8833 `IN1`, with `IN2` tied to common ground |
| ESP32 `GPIO5` | DRV8833 `IN3`, with `IN4` tied to common ground |
| DRV8833 `OUT1` and `OUT2` | Heater and normally closed thermal cutoff in one series loop |
| DRV8833 `OUT3` and `OUT4` | The two motor wires |
| ESP32 `3.3V` through measured 1.92 kΩ resistor | Sensor junction at `GPIO0` |
| Sensor junction | 222 NTC to ESP32 GND and a 100 nF ceramic capacitor to ESP32 GND in parallel |

On the pictured carrier, identify `EEP` and its jumper before wiring. A confirmed `nSLEEP` input can be held at 3.3 V if the carrier leaves it open. A carrier that already enables the input can leave that pad unwired. The pictured `ULT` pad is unused if it is the carrier's fault output. Keep each actuator across its H-bridge output pair. Verify the carrier and actuator ratings for the actual modules. [Firmware wiring guide](../menomate_drv8833_standalone/README.md#bench-wiring) · [DRV8833 datasheet](https://www.ti.com/lit/ds/symlink/drv8833.pdf)

The DRV8833 provides the motor current recirculation path. The loose 1N5819 and 1N4007 were kept as spares for this H-bridge arrangement. A 100 nF motor-terminal capacitor and 1000 µF bulk capacitor at the driver were considered for interference and transients. Confirm capacitor polarity where applicable, power-up inrush and the actual resulting rail behavior before adopting those additions.

The TP4056 USB input charges the single cell. Switch the wearable load off while charging with this arrangement and match the programmed current to the exact cell's charge rating. Unplug ESP32 USB before applying the booster to its `5V` pin. For USB programming or logging with an external bench actuator supply, disconnect the rail tie and share ground. [Protected TP4056 wiring guide](https://www.nznelectronics.co.nz/apps/nzn/doc/tp4056-usb-c-lithium-battery-charging-module-5v-1a-18650-protection/28575571542112) · [Firmware bench setup](../menomate_drv8833_standalone/README.md)

## Chassis and routing

The custom belt enclosure concept separates a secured battery bay, board mounts, a motor pocket and the heater interface. Put the antenna near a plastic edge away from the cell and dense wiring. Keep the master disconnect accessible after assembly and provide a cutout for TP4056 charging. The pairing PIN can be supplied with the unit, so routine connecting and heating require no access to BOOT or USB.

Use insulated flexible point-to-point harnesses with heat-shrink, strain relief and mechanical retention. Keep the driver and motor return current away from the sensor ground lead. Fix the thermistor and independent cutoff against the intended sensing areas, and keep wiring, sharp edges and the battery out of the heated contact area. Use the real parts to establish dimensions and bends before modeling the shell. The proposed chassis uses carrier boards and a soldered harness.

## Measurements and findings

- **Cell and booster.** The original label read **3.7 V, 600 mAh, 2.22 Wh**. That old cell was later reported at **0.18 V** and was taken out of consideration. The purple Hongli replacement was **3.7 V, 1200 mAh, 4.44 Wh**, with a published **600 mA continuous discharge limit** for the identified model. Capacity describes energy storage. The donor's earlier operation does not establish its voltage, duty cycle or original cell discharge rating. [Hongli datasheet](https://images.thdstatic.com/catalog/pdfImages/65/65fed0ca-cc0d-42c8-9178-dd92d9df122c.pdf#page=4)
- **Power drop.** The later idle readings were about **4.2 V at the cell** and **4.95 V at the booster output**. One heat-only run measured **4.1–4.2 V at the cell**, **3.8–4.1 V at TP4056 B pads**, **3.2–3.9 V at booster input** and **4.7–5.1 V at booster output**. Another heat-only run showed **4.3–4.7 V** at the driver supply. Combined battery runs showed rail fluctuation, weak heat and a changing motor speed even in Steady. A later pass reported **4.3–5.2 V** at the booster and the module felt hot. These are separate hand measurements, without synchronized scope traces. They implicate the battery-to-boost path or converter under load. The exact faulty stage remains open. [TI boost-converter application note](https://www.ti.com/lit/an/snva731/snva731.pdf)
- **Load estimate.** An earlier meter display of about 45 Ω with a 6 Ω probe reading gave a rough **39 Ω** pad estimate. At 5 V that is **0.128 A and 0.64 W** during a fully powered pulse, before driver and wiring losses. At 4.3 V the same resistance would receive about **26% less power**. The earlier proposal to choose any heater above 14 Ω would leave little headroom on a small cell. Treat the pad resistance, motor inrush and simultaneous current as measurements to establish on the actual build.
- **Temperature measurement.** The team reported slow warm-up, a faster perceived pad cooldown than the sensor indicated, and occasional differences of roughly 3–4 °C between loaded ADC and settled readings. A fault log showed **204 mV**, converted to **106.86 °C** by the sensor model, followed by plausible readings. Earlier peak comparisons using a slow thermometer sometimes agreed within about 0.5 °C. These observations do not establish sensor accuracy through cooldown or the hottest skin-facing point. The divider uses the measured **1.92 kΩ** resistor and an NTC model of **2.2 kΩ at 25 °C** with assumed **B = 3950 K**.

## Physical verification and future work

For off-body bench work use a regulated, current-limited supply at the verified actuator voltage. Check that the driver outputs stay off through power-up and reset. Use a known-good supply for comparison while the battery power path is being diagnosed. Check voltage across each stage under the same load, then measure the motor startup and combined current before selecting any replacement battery or converter. An input or output voltage drop accompanied by a hot booster warrants stopping the test and inspecting the power stage before reusing it.

Measure sensor and contact-surface temperatures together with an independent fast probe. Check warm-up, hold, cool-down, surface hotspots, the installed NC cutoff trip and reset behavior, and the worst-case combined load in the enclosure. A nominal **45 °C** KSD9700 setting is a component specification. Its tolerance, thermal contact and installed behavior require verification. Simulations and reported bench runs do not establish a body-worn temperature or a battery runtime. [KSD9700 manufacturer specifications](https://www.lgswitch.com/Bimetal-Switch-Thermal-Protector-KSD9700.html) · [Heating-pad burn guidance](https://www.cms.gov/files/document/r225soma.pdf#page=93)

The next build priorities are a stable and documented power stage, mechanically repeatable sensor attachment, measured thermal response, strain-relieved routing, and qualification of the closed enclosure. A future iteration can add a protected battery pack sized for peak load, dedicated decoupling and ground layout, driver fault monitoring and a verified default-off enable circuit.
