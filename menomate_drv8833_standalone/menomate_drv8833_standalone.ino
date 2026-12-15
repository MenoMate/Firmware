// Arduino-ESP32 3.x, ESP32-C3, USB CDC On Boot enabled.
// Off-body bench use with a current-limited actuator supply.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <math.h>
#include <stdarg.h>
#include "motor_bench_ble.h"

#if __has_include("wearable_pairing_pin.local.h")
#include "wearable_pairing_pin.local.h"
static_assert(MENOMATE_PAIRING_PIN >= 0 && MENOMATE_PAIRING_PIN <= 999999,
              "The pairing PIN must fit six digits.");
#endif

#if !ARDUINO_USB_CDC_ON_BOOT || ARDUINO_USB_MODE != 1
#error "Use ESP32C3 Dev Module with USB CDC On Boot enabled."
#endif

constexpr int heaterPin = 4;  // IN1. IN2 is grounded.
constexpr int motorPin = 5;   // IN3. IN4 is grounded.
constexpr int ntcPin = 0;
constexpr int controlButtonPin = 9;  // SuperMini BOOT, read only after startup.
constexpr uint32_t controlPressMs = 30;

// Update these from the reference measurements before enabling powered heat.
constexpr float dividerMv = 3300.0f;
constexpr float fixedOhms = 1920.0f;
constexpr float ntcOhmsAt25C = 2200.0f;
constexpr float betaKelvin = 3950.0f;
constexpr bool ntcCalibrated = false;
constexpr bool cutoffVerified = true;

// Off-body commissioning values. Temperatures are at the NTC on the pad.
constexpr float heatSetpointsC[] = {MotorBenchBle::minHeatTarget, 38.0f, MotorBenchBle::maxHeatTarget};
constexpr float calibrationTargetC = 37.0f;
constexpr float heatTripC = 43.0f;
constexpr float diagnosticTripC = 41.0f;
constexpr float heatResetC = 38.0f;
constexpr float heatHoldBandBelowC = 0.5f;
constexpr float normalHoldBandBelowC = 0.25f;
constexpr float normalHoldTransitionStartC = 0.65f;
constexpr float heatHoldMarginAboveC = 0.2f;
constexpr float heatTrendDeadbandC = 0.04f;
constexpr float heatTrendFullC = 0.08f;
constexpr float heatTrendMaxTrimMs = 20.0f;
constexpr float maintenanceMsPerDegree = 21.0f;
constexpr float maintenanceAt35C = 110.0f;
constexpr float maintenanceAt38C = 170.0f;
constexpr float maintenanceAt42C = 280.0f;
constexpr float highHeatTargetMinC = 40.0f;
constexpr float warmupBoostStartErrorC = 1.0f;
constexpr float warmupBoostFullErrorC = 3.0f;
constexpr float maintenanceIncreaseMs = 2.0f;
constexpr float maintenanceDecreaseMs = 4.0f;
constexpr uint32_t heatCycleMs = 600;
constexpr uint32_t heatPulseSlotMs = 30;
constexpr uint32_t heatPulseSlots = 15;
constexpr uint32_t boostPulseSlots = 16;
constexpr uint32_t heatHoldMaxOnMs = 300;
constexpr uint32_t heatWarmupMaxOnMs = 360;
constexpr uint32_t standardColdMaxOnMs = 420;
constexpr uint32_t highHeatWarmupMaxOnMs = 480;
constexpr uint32_t probeCycleMs = 2000;
constexpr uint32_t probeMaxOnMs = 1000;
constexpr uint32_t ntcQuietMs = 100;
constexpr uint32_t quietSampleStaleMs = 700;
constexpr uint32_t wearableSessionMs = 30 * 60 * 1000;
constexpr uint32_t comparisonWarmupMs = 90000;
constexpr uint32_t bleHeatLeaseMs = 1500;
constexpr uint32_t calibrationHoldMs = 60000;
constexpr uint32_t heatProbeMs = 5000;
constexpr uint32_t motorSessionMs = 5000;
constexpr uint32_t motorKickMs = 250;
constexpr uint32_t motorRampMs = 150;
constexpr uint32_t combinedHeaterDelayMs = 500;
constexpr uint8_t combinedMotorDuty = 204;  // Preserve the 80% combined-load check.
constexpr uint32_t pulsePeriodMs = 800;
constexpr uint32_t pulseOnMs = 400;
constexpr uint32_t waveFadeMs = 500;
constexpr uint32_t waveCycleMs = motorKickMs + 2 * waveFadeMs;
constexpr uint32_t sampleIntervalMs = 100;
constexpr uint8_t recoverySamplesRequired = 3;
constexpr float recoverySpanC = 0.5f;
static_assert(standardColdMaxOnMs <= heatPulseSlotMs * heatPulseSlots &&
                  highHeatWarmupMaxOnMs <= heatPulseSlotMs * boostPulseSlots,
              "The maximum on-time must fit in the pulse phase.");
static_assert(heatCycleMs - heatPulseSlotMs * boostPulseSlots > ntcQuietMs,
              "Warm-up needs an off window long enough for a settled ADC sample.");
constexpr uint32_t sensorStaleMs = 350;
constexpr uint8_t motorLevels[] = {191, 217, 242};  // 75%, 85%, 95%.
constexpr uint8_t waveFloorPercent = 90;  // Relative to the selected duty.
// Short duty steps give the grain pattern a repeating uneven texture.
constexpr uint8_t grainEnvelope[] = {100, 60, 90, 65, 100, 80, 55, 90};

enum class Mode { Off, Heat, HeatCalibration, HeatProbe, CombinedProbe, Steady, Wave, Pulse, Grain, MotorTest };

Mode mode = Mode::Off;
Mode bleMotorMode = Mode::Off;
uint32_t bleMotorStarted = 0;

bool hasActiveOutputs() {
  return mode != Mode::Off || bleMotorMode != Mode::Off;
}
MotorBenchBle motorBle;
bool bleOwnsSession = false;
uint8_t bleHeatSelection = 0;

bool isHeatingMode() {
  return mode == Mode::Heat || mode == Mode::HeatCalibration ||
      mode == Mode::HeatProbe || mode == Mode::CombinedProbe;
}

bool usesQuietTemperature() {
  return mode == Mode::Heat || mode == Mode::HeatCalibration;
}

const char* heatFault = nullptr;
bool recoverableNtcFault = false;
uint8_t recoverySamples = 0;
float recoveryMinC = 0;
float recoveryMaxC = 0;
bool motorReady = false;
bool heaterOn = false;
bool heaterOffSampleReady = false;
bool controlButtonDown = false;
bool controlButtonHandled = false;
uint32_t controlButtonPressedAt = 0;
uint32_t pairingPin = UINT32_MAX;
bool sampledHeaterOn = false;
bool traceNtc = false;
bool calibrationHolding = false;
uint8_t motorDuty = 0;
uint8_t motorLevel = 0;  // Start at the lowest selected intensity.
uint32_t sessionStarted = 0;
uint32_t calibrationHoldStarted = 0;
uint32_t windowStarted = 0;
uint32_t heatPulseMs = 0;
uint32_t heaterChangedAt = 0;
uint32_t sampledHeaterAgeMs = 0;
uint32_t lastSample = 0;
uint32_t lastQuietSample = 0;
uint32_t lastReport = 0;
float targetC = 0.0f;
float sensorMv = NAN;
float resistanceOhms = NAN;
float temperatureC = NAN;
float quietTemperatureC = NAN;
float previousHoldQuietC = NAN;
float maintenancePulseMs = 0.0f;
bool sensorValid = false;

// Send whole, short messages only when the USB buffer has room.
void report(const char* format, ...) {
  if (!Serial) return;
  char line[240];
  va_list args;
  va_start(args, format);
  int length = vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  if (length > 0 && length < static_cast<int>(sizeof(line)) &&
      Serial.availableForWrite() >= length) {
    Serial.write(reinterpret_cast<const uint8_t*>(line), length);
  }
}

bool setMotorDuty(uint8_t duty) {
  if (!motorReady) return duty == 0;
  if (motorDuty == duty) return true;
  if (!ledcWrite(motorPin, duty)) {
    ledcDetach(motorPin);
    pinMode(motorPin, OUTPUT);
    digitalWrite(motorPin, LOW);
    motorReady = false;
    motorDuty = 0;
    return false;
  }
  motorDuty = duty;
  return true;
}

void setHeaterOutput(bool on, uint32_t now) {
  digitalWrite(heaterPin, on ? HIGH : LOW);
  if (on != heaterOn) {
    heaterChangedAt = now;
    heaterOffSampleReady = false;
  }
  heaterOn = on;
}

void clearHeatOutput() {
  setHeaterOutput(false, millis());
  heatPulseMs = 0;
  calibrationHolding = false;
  bleHeatSelection = 0;
  targetC = 0.0f;
}

void stopOutputs(const char* reason) {
  clearHeatOutput();
  const bool motorStopped = setMotorDuty(0);
  mode = Mode::Off;
  bleMotorMode = Mode::Off;
  bleOwnsSession = false;
  report("OFF | %s%s\n", reason, motorStopped ? "" : " | PWM fault");
}

void stopBleHeat(const char* reason) {
  clearHeatOutput();
  mode = Mode::Off;
  bleOwnsSession = bleMotorMode != Mode::Off;
  report("Heat off | %s\n", reason);
}

void stopBleMotor(const char* reason) {
  if (!setMotorDuty(0)) {
    stopOutputs("Motor PWM fault");
    return;
  }
  bleMotorMode = Mode::Off;
  bleOwnsSession = isHeatingMode();
  report("Vibration off | %s\n", reason);
}

void tripHeat(const char* reason, bool recoverable = false) {
  heatFault = reason;
  recoverableNtcFault = recoverable;
  recoverySamples = 0;
  stopOutputs(reason);
  report("Heat trip sample | %lu ms | %.0f mV | raw %.2f C | off-sample %.2f C | sampled heater %s +%lu ms\n",
         static_cast<unsigned long>(lastSample), sensorMv, temperatureC, quietTemperatureC,
         sampledHeaterOn ? "on" : "off", static_cast<unsigned long>(sampledHeaterAgeMs));
}

void sampleNtc() {
  sampledHeaterOn = heaterOn;
  sampledHeaterAgeMs = millis() - heaterChangedAt;
  // Check individual samples so averaging cannot hide a rail reading.
  uint32_t sum = 0;
  bool valid = true;
  for (int i = 0; i < 8; ++i) {
    uint32_t mv = analogReadMilliVolts(ntcPin);
    sum += mv;
    if (mv < 100 || mv >= 2450 || mv >= dividerMv) valid = false;
  }

  sensorMv = sum / 8.0f;
  resistanceOhms = valid ? fixedOhms * sensorMv / (dividerMv - sensorMv) : NAN;
  temperatureC = valid
      ? 1.0f / (1.0f / 298.15f + logf(resistanceOhms / ntcOhmsAt25C) / betaKelvin) - 273.15f
      : NAN;
  sensorValid = valid && isfinite(temperatureC) &&
      temperatureC >= 5.0f && temperatureC <= 80.0f;
  lastSample = millis();
  if (!sampledHeaterOn && sampledHeaterAgeMs >= ntcQuietMs) {
    quietTemperatureC = sensorValid ? temperatureC : NAN;
    lastQuietSample = lastSample;
    heaterOffSampleReady = sensorValid;
  }
  if (recoverableNtcFault) {
    if (heaterOffSampleReady && sensorValid && temperatureC < heatTripC) {
      if (recoverySamples == 0 ||
          fmaxf(recoveryMaxC, temperatureC) - fminf(recoveryMinC, temperatureC) > recoverySpanC) {
        recoverySamples = 0;
        recoveryMinC = recoveryMaxC = temperatureC;
      } else {
        recoveryMinC = fminf(recoveryMinC, temperatureC);
        recoveryMaxC = fmaxf(recoveryMaxC, temperatureC);
      }
      if (++recoverySamples >= recoverySamplesRequired) {
        heatFault = nullptr;
        recoverableNtcFault = false;
        report("NTC recovered | Heat available for a new session\n");
      }
    } else {
      recoverySamples = 0;
    }
  }
}

bool freshQuietTemperature(uint32_t now) {
  return isfinite(quietTemperatureC) && now - lastQuietSample <= quietSampleStaleMs;
}

uint32_t normalHeatMaxOnMs() {
  return targetC >= highHeatTargetMinC ? highHeatWarmupMaxOnMs : heatWarmupMaxOnMs;
}

float initialMaintenancePulseMs() {
  // A restart with a warm pad still needs power to replace ongoing heat loss.
  const float nominalMs = targetC <= 38.0f
      ? maintenanceAt35C + (targetC - 35.0f) * (maintenanceAt38C - maintenanceAt35C) / 3.0f
      : maintenanceAt38C + (targetC - 38.0f) * (maintenanceAt42C - maintenanceAt38C) / 4.0f;
  const float startGapMs = maintenanceMsPerDegree * (targetC - quietTemperatureC);
  return fminf(heatHoldMaxOnMs, fmaxf(nominalMs, startGapMs));
}

uint32_t controlledHeatPulseMs(float trendC) {
  if (mode == Mode::HeatCalibration && !calibrationHolding) return heatHoldMaxOnMs;
  if (quietTemperatureC >= targetC + heatHoldMarginAboveC) return 0;

  const bool comparison = mode == Mode::HeatCalibration;
  const float errorC = targetC - quietTemperatureC;
  const float headroomC = errorC + heatHoldMarginAboveC;
  if (comparison) {
    const float fraction = fminf(1.0f, headroomC / (heatHoldBandBelowC + heatHoldMarginAboveC));
    return lroundf(heatHoldMaxOnMs * fraction);
  }

  if (errorC >= normalHoldBandBelowC) {
    const uint32_t maxOnMs = normalHeatMaxOnMs();
    const float boost = fmaxf(0.0f, fminf(1.0f, (errorC - warmupBoostStartErrorC) /
        (warmupBoostFullErrorC - warmupBoostStartErrorC)));
    const uint32_t coldMaxOnMs = maxOnMs > standardColdMaxOnMs ? maxOnMs : standardColdMaxOnMs;
    const float warmupPulseMs = maxOnMs + (coldMaxOnMs - maxOnMs) * boost;
    const float transition = fminf(1.0f, (errorC - normalHoldBandBelowC) /
        (normalHoldTransitionStartC - normalHoldBandBelowC));
    return lroundf(heatHoldMaxOnMs + (warmupPulseMs - heatHoldMaxOnMs) * transition);
  }

  const float belowTarget = fmaxf(0.0f, errorC / normalHoldBandBelowC);
  const float aboveTarget = fmaxf(0.0f, -errorC / heatHoldMarginAboveC);
  // Feed more of the allowed hold power near target while preserving both endpoints.
  const float holdFraction = belowTarget * (2.0f - belowTarget);
  const float aboveTargetScale = 1.0f - aboveTarget * aboveTarget;
  float pulseMs = (maintenancePulseMs + (heatHoldMaxOnMs - maintenancePulseMs) *
      holdFraction) * aboveTargetScale;
  if (fabsf(trendC) > heatTrendDeadbandC) {
    const float trendFraction = fminf(1.0f, (fabsf(trendC) - heatTrendDeadbandC) /
        (heatTrendFullC - heatTrendDeadbandC));
    // Fade out the trim at both edges so it cannot change either endpoint.
    const float bandScale = fminf(aboveTargetScale,
        (normalHoldBandBelowC - errorC) / normalHoldBandBelowC);
    pulseMs -= copysignf(heatTrendMaxTrimMs * trendFraction * bandScale, trendC);
  }
  return lroundf(fmaxf(0.0f, fminf(static_cast<float>(heatHoldMaxOnMs), pulseMs)));
}

bool isDistributedHeatOn(uint32_t elapsedMs, uint32_t onTimeMs) {
  const uint32_t slots = onTimeMs > standardColdMaxOnMs ? boostPulseSlots : heatPulseSlots;
  if (elapsedMs >= heatPulseSlotMs * slots) return false;
  const uint32_t slot = elapsedMs / heatPulseSlotMs;
  // Allocate whole milliseconds without rounding away any of the on-time budget.
  const uint32_t slotOnMs = (slot + 1) * onTimeMs / slots - slot * onTimeMs / slots;
  return elapsedMs % heatPulseSlotMs < slotOnMs;
}

const char* modeName() {
  switch (mode == Mode::Off ? bleMotorMode : mode) {
    case Mode::Off: return "off";
    case Mode::Heat: return bleMotorMode == Mode::Off ? "heat" : "heat + vibration";
    case Mode::HeatCalibration: return calibrationHolding ? "calibration hold" : "calibration warm-up";
    case Mode::HeatProbe: return "heat probe";
    case Mode::CombinedProbe: return "combined probe";
    case Mode::Steady: return "steady";
    case Mode::Wave: return "wave";
    case Mode::Pulse: return "pulse";
    case Mode::Grain: return "grain";
    case Mode::MotorTest: return "motor test";
  }
  return "unknown";
}

void reportStatus() {
  report("%lu ms sample | %s | %.0f mV | %.0f ohm | %s %.2f C | off-sample %.2f C | target %.1f C | "
         "sampled heater %s +%lu ms | heater now %s | top-up %lu ms | motor %u/255 | closed-loop %s | fault %s\n",
         static_cast<unsigned long>(lastSample), modeName(), sensorMv, resistanceOhms,
         ntcCalibrated ? "calibrated" : "estimated", temperatureC,
         freshQuietTemperature(millis()) ? quietTemperatureC : NAN, targetC,
         sampledHeaterOn ? "on" : "off", static_cast<unsigned long>(sampledHeaterAgeMs),
         heaterOn ? "on" : "off", static_cast<unsigned long>(heatPulseMs),
         static_cast<unsigned>(motorDuty),
         ntcCalibrated && cutoffVerified ? "clear" : "locked",
         heatFault ? heatFault : sensorValid ? "none" : "invalid NTC");
}

bool canStartHeat(uint32_t now, bool closedLoop) {
  if (!cutoffVerified) {
    report("Heat locked. Verify the installed independent cutoff.\n");
    return false;
  }
  if (closedLoop && !ntcCalibrated) {
    report("Closed-loop heat locked. Calibrate the NTC first.\n");
    return false;
  }
  if (heatFault) {
    report("Heat fault latched. Inspect, let the pad cool, then send r.\n");
    return false;
  }
  const float tripC = closedLoop ? heatTripC : diagnosticTripC;
  if (!sensorValid || now - lastSample > sensorStaleMs) {
    tripHeat("Heat start blocked: NTC invalid or stale", true);
    return false;
  }
  if (temperatureC >= tripC) {
    tripHeat("Heat start blocked by temperature");
    return false;
  }
  return true;
}

void startControlledHeat(float setpointC, uint32_t now, bool calibration) {
  if (!(setpointC >= MotorBenchBle::minHeatTarget && setpointC <= MotorBenchBle::maxHeatTarget)) {
    report("Heat target outside the bench range.\n");
    return;
  }
  if (!canStartHeat(now, !calibration)) return;
  if (!heaterOffSampleReady || !freshQuietTemperature(now)) {
    report("Heat start blocked: wait for a valid heater-off NTC sample.\n");
    return;
  }
  if (quietTemperatureC >= (calibration ? diagnosticTripC : heatTripC)) {
    tripHeat("Heat start blocked by heater-off temperature");
    return;
  }
  targetC = setpointC;
  sessionStarted = windowStarted = now;
  calibrationHolding = false;
  mode = calibration ? Mode::HeatCalibration : Mode::Heat;
  previousHoldQuietC = quietTemperatureC;
  maintenancePulseMs = calibration ? 0.0f : initialMaintenancePulseMs();
  heatPulseMs = controlledHeatPulseMs(0.0f);
  report(calibration ? "Calibration target %.1f C on NTC | Stop if contact probe reaches 40 C\n"
                     : "Heat target %.1f C for up to 30 minutes\n", targetC);
}

void startHeatProbe(uint32_t now, bool combined) {
  if (combined && !motorReady) {
    report("Combined check unavailable: motor PWM fault.\n");
    return;
  }
  if (!canStartHeat(now, false)) return;
  sessionStarted = now;
  windowStarted = now + (combined ? combinedHeaterDelayMs : 0);
  mode = combined ? Mode::CombinedProbe : Mode::HeatProbe;
  report(combined ? "Combined check: 5 seconds. Heater starts after 500 ms.\n"
                  : "Off-body heat probe: 5 seconds, up to 3 seconds powered.\n");
}

void updateHeat(uint32_t now) {
  if (!sensorValid || now - lastSample > sensorStaleMs) {
    tripHeat("NTC invalid or stale", true);
    return;
  }
  const bool regulated = usesQuietTemperature();
  if (regulated && !freshQuietTemperature(now)) {
    tripHeat("Heater-off NTC reading invalid or stale", true);
    return;
  }
  const float tripC = mode == Mode::Heat ? heatTripC : diagnosticTripC;
  if (temperatureC >= tripC || (regulated && quietTemperatureC >= tripC)) {
    tripHeat("Overtemperature");
    return;
  }
  const bool combined = mode == Mode::CombinedProbe;
  const bool isProbe = mode == Mode::HeatProbe || combined;
  const uint32_t elapsed = now - sessionStarted;
  if (mode == Mode::HeatCalibration) {
    if (calibrationHolding) {
      if (now - calibrationHoldStarted >= calibrationHoldMs) {
        stopOutputs("Calibration hold complete");
        return;
      }
    } else if (elapsed >= comparisonWarmupMs) {
      stopOutputs("Calibration warm-up timed out");
      return;
    } else if (quietTemperatureC >= targetC) {
      calibrationHolding = true;
      calibrationHoldStarted = now;
      heatPulseMs = 0;
      report("Calibration hold started | Record paired readings for 60 seconds\n");
    }
  } else if (elapsed >= (isProbe ? heatProbeMs : wearableSessionMs)) {
    if (!isProbe && bleOwnsSession) {
      stopBleHeat("Heat session ended");
    } else {
      stopOutputs(combined ? "Combined check ended" : isProbe ? "Heat probe ended" : "Heat session ended");
    }
    return;
  }
  if (combined) {
    // Start and settle the motor before adding the heater load.
    const uint8_t duty = elapsed < motorKickMs ? 255 : combinedMotorDuty;
    if (!setMotorDuty(duty)) {
      stopOutputs("Combined check stopped: motor PWM fault");
      return;
    }
    if (elapsed < combinedHeaterDelayMs) return;
  }

  const uint32_t cycleMs = regulated ? heatCycleMs : probeCycleMs;
  const uint32_t overdue = now - windowStarted;
  if (overdue >= cycleMs) {
    windowStarted += overdue / cycleMs * cycleMs;
    if (regulated) {
      // A new pulse requires a settled reading taken after the previous pulse.
      const float trendC = overdue - cycleMs < cycleMs && isfinite(previousHoldQuietC) ?
          quietTemperatureC - previousHoldQuietC : 0.0f;
      if (mode == Mode::Heat && heaterOffSampleReady) {
        const float errorC = targetC - quietTemperatureC;
        if (errorC > heatTrendDeadbandC && errorC < heatHoldBandBelowC) {
          maintenancePulseMs = fminf(heatHoldMaxOnMs, maintenancePulseMs + maintenanceIncreaseMs);
        } else if (errorC < -heatTrendDeadbandC) {
          maintenancePulseMs = fmaxf(0.0f, maintenancePulseMs - maintenanceDecreaseMs);
        }
      }
      heatPulseMs = heaterOffSampleReady ? controlledHeatPulseMs(trendC) : 0;
      previousHoldQuietC = heaterOffSampleReady ? quietTemperatureC : NAN;
    }
  }
  const uint32_t maxOnMs = regulated ? heatPulseMs : probeMaxOnMs;
  const uint32_t elapsedInWindow = now - windowStarted;
  const bool shouldHeat = mode == Mode::Heat ? isDistributedHeatOn(elapsedInWindow, maxOnMs) :
      elapsedInWindow < maxOnMs;
  if (shouldHeat != heaterOn) {
    setHeaterOutput(shouldHeat, now);
  }
}

void updateMotor(uint32_t now) {
  const bool viaBle = bleMotorMode != Mode::Off;
  const Mode pattern = viaBle ? bleMotorMode : mode;
  const uint32_t elapsed = now - (viaBle ? bleMotorStarted : sessionStarted);
  if (pattern == Mode::MotorTest) {
    if (elapsed >= motorKickMs) {
      stopOutputs("Motor diagnostic ended");
    } else if (!setMotorDuty(255)) {
      stopOutputs("Motor PWM fault");
    }
    return;
  }
  if (elapsed >= (viaBle ? wearableSessionMs : motorSessionMs)) {
    if (viaBle) stopBleMotor("Vibration session ended");
    else stopOutputs("Motor session ended");
    return;
  }

  uint8_t duty = motorLevels[motorLevel];
  if (elapsed < motorKickMs) {
    // Ramp the first burst. Keep some startup headroom at the lowest level.
    const uint8_t startDuty = motorLevels[0];
    const uint8_t rampPeak = motorLevels[motorLevel == 0 ? 1 : motorLevel];
    const uint32_t rampElapsed = elapsed < motorRampMs ? elapsed : motorRampMs;
    duty = startDuty + (rampPeak - startDuty) * rampElapsed / motorRampMs;
  } else if (pattern == Mode::Pulse) {
    if (elapsed % pulsePeriodMs >= pulseOnMs) duty = 0;
  } else if (pattern == Mode::Wave) {
    // The selected level sets the crest. The wave only reduces duty from there.
    const uint32_t waveAge = elapsed % waveCycleMs;
    if (waveAge >= motorKickMs) {
      const uint32_t sinceCrest = waveAge - motorKickMs;
      const uint32_t fall = sinceCrest < waveFadeMs ? sinceCrest : 2 * waveFadeMs - sinceCrest;
      const uint8_t floor = (duty * waveFloorPercent + 50) / 100;
      duty -= (duty - floor) * fall / waveFadeMs;
    }
  } else if (pattern == Mode::Grain) {
    duty = duty * grainEnvelope[(elapsed / 70) % sizeof(grainEnvelope)] / 100;
  }
  if (!setMotorDuty(duty)) stopOutputs("Motor PWM fault");
}

void startVibration(Mode pattern, uint32_t now, bool viaBle = false) {
  if (viaBle) {
    if (bleMotorMode != Mode::Off ||
        (mode != Mode::Off && !(mode == Mode::Heat && bleOwnsSession))) return;
  } else if (hasActiveOutputs()) {
    return;
  }
  if (!motorReady) {
    report("Motor PWM unavailable.\n");
    return;
  }
  if (viaBle) {
    bleMotorStarted = now;
    bleMotorMode = pattern;
    bleOwnsSession = true;
  } else {
    sessionStarted = now;
    mode = pattern;
  }
  const uint32_t durationMs = viaBle ? wearableSessionMs : motorSessionMs;
  report("Vibration for up to %lu seconds\n",
         static_cast<unsigned long>(durationMs / 1000));
}

bool updateControlButton(uint32_t now) {
  const bool down = digitalRead(controlButtonPin) == LOW;
  if (!down) {
    controlButtonDown = false;
    controlButtonHandled = false;
    return false;
  }
  if (!controlButtonDown) {
    controlButtonDown = true;
    controlButtonPressedAt = now;
  }
  if (!controlButtonHandled && hasActiveOutputs() &&
      now - controlButtonPressedAt >= controlPressMs) {
    controlButtonHandled = true;
    stopOutputs("Wearable button stop");
  }
  return true;
}

void startBle() {
  Preferences settings;
  if (!settings.begin("wearable-ble")) return;
  BLEDevice::init("MenoMate-Wearable");
#if defined(MENOMATE_PAIRING_PIN)
  pairingPin = MENOMATE_PAIRING_PIN;
#else
  pairingPin = settings.getUInt("pin", UINT32_MAX);
  if (pairingPin > 999999) {
    const uint32_t pin = esp_random() % 1000000;
    if (settings.putUInt("pin", pin) == sizeof(pin)) pairingPin = pin;
  }
#endif
  settings.end();
  if (pairingPin <= 999999) motorBle.begin(pairingPin);
}

void handleCommand(int command, uint32_t now, bool bleOwnsControls) {
  if (command == 's') {
    stopOutputs("Manual stop");
  } else if (command == '?') {
    report("m steady | w wave | p pulse | g grain | t motor test | +/- level | "
           "a calibrate %.0f C | b heat probe | c combined | h/j/k heat | s stop | n status | v trace | r clear fault | i pairing PIN\n",
           calibrationTargetC);
  } else if (command == 'n') {
    reportStatus();
  } else if (command == 'i') {
    if (pairingPin <= 999999) {
      report("Bluetooth pairing PIN: %06lu\n", static_cast<unsigned long>(pairingPin));
    } else {
      report("Bluetooth pairing unavailable. Could not save a device PIN.\n");
    }
  } else if (command == 'v') {
    traceNtc = !traceNtc;
    report("NTC trace %s\n", traceNtc ? "on (100 ms)" : "off (1 second)");
  } else if (bleOwnsControls) {
    if (command != '\r' && command != '\n') {
      report("Actuator commands are locked to the BLE bench. s stops outputs.\n");
    }
  } else if (command == '+' || command == '-') {
    if (command == '+' && motorLevel < 2) ++motorLevel;
    if (command == '-' && motorLevel > 0) --motorLevel;
    report("Motor level %u/3 | steady duty %u%%\n", static_cast<unsigned>(motorLevel + 1),
           static_cast<unsigned>((motorLevels[motorLevel] * 100 + 127) / 255));
  } else if (command == 'r' && mode == Mode::Off) {
    if (sensorValid && temperatureC <= heatResetC &&
        now - lastSample <= sensorStaleMs) {
      heatFault = nullptr;
      recoverableNtcFault = false;
      report("Heat fault cleared. Outputs remain off.\n");
    } else {
      report("Heat fault cannot be cleared. Check sensor and let pad cool.\n");
    }
  } else if (mode == Mode::Off && (command == 'b' || command == 'c')) {
    startHeatProbe(now, command == 'c');
  } else if (mode == Mode::Off && command == 'a') {
    startControlledHeat(calibrationTargetC, now, true);
  } else if (mode == Mode::Off && (command == 'h' || command == 'j' || command == 'k')) {
    const uint8_t level = command == 'h' ? 0 : command == 'j' ? 1 : 2;
    startControlledHeat(heatSetpointsC[level], now, false);
  } else if (mode == Mode::Off && command == 't') {
    if (!motorReady) {
      report("Motor PWM unavailable.\n");
      return;
    }
    sessionStarted = now;
    mode = Mode::MotorTest;
    report("Motor diagnostic: 100%% duty for 250 ms\n");
  } else if (mode == Mode::Off &&
      (command == 'm' || command == 'w' || command == 'p' || command == 'g')) {
    const Mode pattern = command == 'm' ? Mode::Steady : command == 'w' ? Mode::Wave :
                         command == 'p' ? Mode::Pulse : Mode::Grain;
    startVibration(pattern, now);
  }
}

void setup() {
  pinMode(heaterPin, OUTPUT);
  digitalWrite(heaterPin, LOW);
  pinMode(motorPin, OUTPUT);
  digitalWrite(motorPin, LOW);
  pinMode(controlButtonPin, INPUT_PULLUP);

  motorReady = ledcAttach(motorPin, 20000, 8);
  if (motorReady && !ledcWrite(motorPin, 0)) {
    ledcDetach(motorPin);
    pinMode(motorPin, OUTPUT);
    digitalWrite(motorPin, LOW);
    motorReady = false;
  }
  analogSetPinAttenuation(ntcPin, ADC_11db);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  heaterChangedAt = millis();
  sampleNtc();
  startBle();
}

void loop() {
  const auto bleEvents = motorBle.poll();
  uint32_t now = millis();
  const bool wasActive = hasActiveOutputs();
  const bool buttonDown = updateControlButton(now);
  if (bleEvents.stop || (bleOwnsSession && !bleEvents.ownsControls)) {
    stopOutputs("BLE stop or disconnect");
  }
  if (bleOwnsSession && now - bleEvents.lastHeatContact >= bleHeatLeaseMs) {
    stopOutputs("BLE session keepalive expired");
  }
  if (bleOwnsSession && bleEvents.stopHeat && isHeatingMode()) stopBleHeat("BLE stop");
  if (bleOwnsSession && bleEvents.stopMotor && bleMotorMode != Mode::Off) stopBleMotor("BLE stop");
  if (!Serial && mode != Mode::Off && !bleOwnsSession) stopOutputs("USB serial disconnected");
  if (isHeatingMode() && now - lastSample > sensorStaleMs) {
    tripHeat("NTC sample expired", true);
  }
  const bool settledSampleDue = usesQuietTemperature() && !heaterOn && !heaterOffSampleReady &&
      now - heaterChangedAt >= ntcQuietMs;
  if (settledSampleDue || now - lastSample >= sampleIntervalMs) sampleNtc();

  now = millis();
  if (isHeatingMode()) updateHeat(now);
  if (bleMotorMode != Mode::Off || (!isHeatingMode() && mode != Mode::Off)) updateMotor(now);

  constexpr Mode patterns[] = {Mode::Steady, Mode::Wave, Mode::Pulse, Mode::Grain};
  if (!buttonDown && !bleEvents.stop && (!wasActive || hasActiveOutputs()) &&
      now - bleEvents.lastHeatContact < bleHeatLeaseMs) {
    if (bleEvents.pattern > 0 && bleMotorMode == Mode::Off &&
        (mode == Mode::Off || (mode == Mode::Heat && bleOwnsSession))) {
      motorLevel = bleEvents.level - 1;
      startVibration(patterns[bleEvents.pattern - 1], now, true);
    } else if (mode == Mode::Off && cutoffVerified && ntcCalibrated && bleEvents.heatArmed &&
               bleEvents.heatSelection > 0 &&
               (bleMotorMode == Mode::Off || bleEvents.heatSelection != 4)) {
      const bool comparison = bleEvents.heatSelection == 4;
      const float setpoint = comparison ? calibrationTargetC :
          bleEvents.heatSelection == 5 ? bleEvents.customHeatTarget :
          heatSetpointsC[bleEvents.heatSelection - 1];
      startControlledHeat(setpoint, now, comparison);
      if (isHeatingMode()) {
        bleOwnsSession = true;
        bleHeatSelection = bleEvents.heatSelection;
      }
    }
  }
  if (Serial && Serial.available()) {
    const char command = Serial.read();
    if (!buttonDown || command == 's') {
      handleCommand(command, millis(), bleEvents.ownsControls);
    }
  }
  uint8_t activePattern = 0;
  if (bleOwnsSession) {
    for (uint8_t i = 0; i < 4; ++i) {
      if (patterns[i] == bleMotorMode) activePattern = i + 1;
    }
  }
  const bool regulated = usesQuietTemperature();
  const bool validBleTemperature = sensorValid && (!regulated || freshQuietTemperature(now));
  const float bleTemperature = regulated ? quietTemperatureC : temperatureC;
  const uint8_t faults = (!motorReady ? 1 : 0) | (!validBleTemperature ? 2 : 0) | (heatFault ? 4 : 0);
  motorBle.publish(now, activePattern, motorLevel + 1, motorDuty, motorReady, validBleTemperature,
                   validBleTemperature ? static_cast<int16_t>(lroundf(bleTemperature * 100.0f)) : 0, faults,
                   cutoffVerified, ntcCalibrated, heaterOn && bleHeatSelection != 0,
                   bleHeatSelection, bleHeatSelection != 0 ? static_cast<uint8_t>(targetC) : 0);
  if (now - lastReport >= (traceNtc ? sampleIntervalMs : 1000)) {
    lastReport = now;
    reportStatus();
  }
  delay(1);
}
