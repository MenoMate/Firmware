// ESP32-C3 SuperMini, Arduino-ESP32 3.x. Off-body bench diagnostic only.
// Disconnect heater and battery. IN2 and IN4 tied low. Use an independently
// current-limited motor supply at the motor's verified voltage, common GND.
// 3V3 -> 2200 ohms -> GPIO0 -> NTC -> GND. 100 nF from GPIO0 to GND.
#include <Arduino.h>

constexpr int HEAT = 4, MOTOR = 5, SENSOR = 0;
constexpr float dividerMv = 3300.0f, fixedOhms = 2200.0f;
constexpr uint32_t burstMs = 500, lockoutMs = 5000;
bool pwmReady = false, running = false, used = false;
uint32_t started = 0, lastSample = 0;

void stopMotor() {
  if (pwmReady && !ledcWrite(MOTOR, 0)) {
    ledcDetach(MOTOR);
    pinMode(MOTOR, OUTPUT);
    digitalWrite(MOTOR, LOW);
    pwmReady = false;
  }
  running = false;
}

void setup() {
  pinMode(HEAT, OUTPUT);
  digitalWrite(HEAT, LOW);
  pinMode(MOTOR, OUTPUT);
  digitalWrite(MOTOR, LOW);
  pwmReady = ledcAttach(MOTOR, 20000, 8);
  stopMotor();
  analogSetPinAttenuation(SENSOR, ADC_11db);
  Serial.begin(115200);
}

void loop() {
  const uint32_t now = millis();
  if (running && (now - started >= burstMs || !Serial)) stopMotor();
  if (Serial.available()) {
    int key = Serial.read();
    if (key == 'm' && pwmReady && !running && Serial &&
        (!used || now - started >= lockoutMs)) {
      started = now;
      used = true;
      running = ledcWrite(MOTOR, 102); // 40% duty, no automatic retries
      if (!running) stopMotor();
    } else if (key != '\r' && key != '\n') {
      stopMotor();
    }
  }
  // Avoid blocking serial writes or ADC sampling during a pulse.
  if (!running && now - lastSample >= 1000 && Serial) {
    lastSample = now;
    uint32_t total = 0;
    for (int i = 0; i < 16; ++i) total += analogReadMilliVolts(SENSOR);
    float mv = total / 16.0f;
    Serial.printf("Heat locked OFF | PWM %s | GPIO0 %.0f mV | ",
                  pwmReady ? "ready" : "FAULT", mv);
    if (mv < 100 || mv >= 2450) {
      Serial.println("Outside measurement range. Check divider.");
    } else {
      Serial.printf("NTC approx %.0f ohms\n", fixedOhms * mv / (dividerMv - mv));
    }
  }
  delay(1);
}
