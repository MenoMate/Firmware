#pragma once

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>

// BLE callbacks only move data across the mailbox. The sketch loop owns all GPIOs.
class MotorBenchBle {
 public:
  static constexpr uint8_t minHeatTarget = 35;
  static constexpr uint8_t maxHeatTarget = 42;

  struct Events {
    bool ownsControls;
    bool stop;
    uint8_t pattern;
    uint8_t level;
    bool heatArmed;
    uint8_t heatSelection;
    uint8_t customHeatTarget;
    uint32_t lastHeatContact;
  };

  bool arm(bool allowHeat = false) {
    if (server_ == nullptr) setupService();
    portENTER_CRITICAL(&lock_);
    const bool idle = connection_ == noConnection && !armed_;
    if (idle) {
      armedAt_ = millis();
      armed_ = true;
      heatArmed_ = allowHeat;
    }
    portEXIT_CRITICAL(&lock_);
    if (idle) server_->startAdvertising();
    return idle;
  }

  Events poll(uint32_t now) {
    uint16_t rejected;
    bool expired;
    portENTER_CRITICAL(&lock_);
    expired = armed_ && now - armedAt_ >= discoveryMs;
    if (expired) {
      armed_ = false;
      heatArmed_ = false;
    }
    Events result{armed_ || connection_ != noConnection, stopPending_,
                  pendingPattern_, pendingLevel_, heatArmed_, pendingHeat_,
                  pendingCustomTarget_, lastHeatContact_};
    stopPending_ = false;
    pendingPattern_ = 0;
    pendingHeat_ = 0;
    rejected = rejected_;
    rejected_ = noConnection;
    portEXIT_CRITICAL(&lock_);
    if (expired) BLEDevice::getAdvertising()->stop();
    if (rejected != noConnection) server_->disconnect(rejected);
    return result;
  }

  // One 13-byte notification fits the default ATT MTU. Temperature is in 0.01 C.
  void publish(uint32_t now, uint8_t pattern, uint8_t level, uint8_t duty,
               bool motorReady, bool validNtc, int16_t temperature, uint8_t faults,
               bool cutoffVerified, bool calibrated, bool heaterOn,
               uint8_t heatSelection, uint8_t heatTarget) {
    if (status_ == nullptr || now - lastStatus_ < 200) return;
    portENTER_CRITICAL(&lock_);
    const bool connected = connection_ != noConnection;
    const bool heatArmed = heatArmed_ && connected;
    portEXIT_CRITICAL(&lock_);
    const uint16_t temp = static_cast<uint16_t>(temperature);
    const uint8_t flags = (connected ? 1 : 0) | (motorReady ? 2 : 0) |
                          (duty > 0 ? 4 : 0) | (validNtc ? 8 : 0);
    const uint8_t heatFlags = (cutoffVerified ? 1 : 0) | (calibrated ? 2 : 0) |
                              (heatArmed ? 4 : 0) | (heaterOn ? 8 : 0);
    const uint8_t frame[] = {magic, magic, version, flags, pattern, level, duty,
                             static_cast<uint8_t>(temp), static_cast<uint8_t>(temp >> 8), faults,
                             heatFlags, heatSelection, heatTarget};
    status_->setValue(frame, sizeof(frame));
    if (connected) status_->notify();
    lastStatus_ = now;
  }

 private:
  static constexpr uint8_t magic = 0x4d;
  static constexpr uint8_t version = 4;
  static constexpr uint32_t discoveryMs = 60000;
  static constexpr uint16_t noConnection = UINT16_MAX;
  static constexpr const char* serviceUuid = "00000001-e099-4d24-a5e9-1152a2818987";
  static constexpr const char* commandUuid = "00000002-e099-4d24-a5e9-1152a2818987";
  static constexpr const char* statusUuid = "00000003-e099-4d24-a5e9-1152a2818987";

  class Connections : public BLEServerCallbacks {
   public:
    explicit Connections(MotorBenchBle& owner) : owner_(owner) {}
#if defined(CONFIG_NIMBLE_ENABLED)
    void onConnect(BLEServer*, ble_gap_conn_desc* connection) override {
      owner_.connected(connection->conn_handle);
    }
    void onDisconnect(BLEServer*, ble_gap_conn_desc* connection) override {
      owner_.disconnected(connection->conn_handle);
    }
#else
    void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
      owner_.connected(param->connect.conn_id);
    }
    void onDisconnect(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
      owner_.disconnected(param->disconnect.conn_id);
    }
#endif
   private:
    MotorBenchBle& owner_;
  };

  class Commands : public BLECharacteristicCallbacks {
   public:
    explicit Commands(MotorBenchBle& owner) : owner_(owner) {}
#if defined(CONFIG_NIMBLE_ENABLED)
    void onWrite(BLECharacteristic* characteristic, ble_gap_conn_desc* connection) override {
      owner_.receive(connection->conn_handle, characteristic->getData(), characteristic->getLength());
    }
#else
    void onWrite(BLECharacteristic*, esp_ble_gatts_cb_param_t* param) override {
      const auto& write = param->write;
      if (!write.is_prep && write.offset == 0) {
        owner_.receive(write.conn_id, write.value, write.len);
      }
    }
#endif
   private:
    MotorBenchBle& owner_;
  };

  void setupService() {
    BLEDevice::init("MenoMate-Wearable");
    server_ = BLEDevice::createServer();
    server_->advertiseOnDisconnect(false);
    server_->setCallbacks(&connections_);
    BLEService* service = server_->createService(serviceUuid);
    BLECharacteristic* command = service->createCharacteristic(commandUuid, BLECharacteristic::PROPERTY_WRITE);
    command->setCallbacks(&commands_);
    status_ = service->createCharacteristic(statusUuid,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
#if defined(CONFIG_BLUEDROID_ENABLED)
    status_->addDescriptor(new BLE2902());
#endif
    const uint8_t initial[] = {magic, magic, version, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    status_->setValue(initial, sizeof(initial));
    service->start();
    BLEAdvertising* advertising = BLEDevice::getAdvertising();
    advertising->addServiceUUID(serviceUuid);
    advertising->setScanResponse(true);
  }

  void connected(uint16_t id) {
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock_);
    if (armed_ && now - armedAt_ < discoveryMs && connection_ == noConnection) {
      connection_ = id;
      armed_ = false;
    } else {
      rejected_ = id;
    }
    portEXIT_CRITICAL(&lock_);
  }

  void disconnected(uint16_t id) {
    portENTER_CRITICAL(&lock_);
    if (connection_ == id) {
      connection_ = noConnection;
      pendingPattern_ = 0;
      pendingHeat_ = 0;
      heatArmed_ = false;
      stopPending_ = true;
    }
    portEXIT_CRITICAL(&lock_);
  }

  void receive(uint16_t id, const uint8_t* bytes, size_t size) {
    if (size < 4 || bytes[0] != magic || bytes[1] != magic ||
        bytes[2] < 1 || bytes[2] > version) return;
    const bool stop = size == 4 && bytes[3] == 0;
    const bool startMotor = size == 6 && bytes[3] == 1 &&
                            bytes[4] >= 1 && bytes[4] <= 4 && bytes[5] >= 1 && bytes[5] <= 3;
    const bool supportsHeat = bytes[2] >= 3;
    const bool startHeat = supportsHeat && size == 5 && bytes[3] == 2 &&
                           bytes[4] >= 1 && bytes[4] <= 4;
    const bool keepHeat = supportsHeat && size == 4 && bytes[3] == 3;
    const bool startCustom = supportsHeat && size == 5 && bytes[3] == 4 &&
                             bytes[4] >= minHeatTarget && bytes[4] <= maxHeatTarget;
    if (!startMotor && !stop && !startHeat && !keepHeat && !startCustom) return;
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock_);
    if (connection_ == id) {
      if (stop) {
        stopPending_ = true;
        pendingPattern_ = 0;
        pendingHeat_ = 0;
      } else if (!stopPending_) {
        if (keepHeat) {
          lastHeatContact_ = now;
        } else if (pendingPattern_ == 0 && pendingHeat_ == 0) {
          if (startMotor) {
            pendingPattern_ = bytes[4];
            pendingLevel_ = bytes[5];
            lastHeatContact_ = now;
          } else if ((startHeat || startCustom) && heatArmed_) {
            pendingHeat_ = startCustom ? 5 : bytes[4];
            pendingCustomTarget_ = startCustom ? bytes[4] : 0;
            lastHeatContact_ = now;
          }
        }
      }
    }
    portEXIT_CRITICAL(&lock_);
  }

  BLEServer* server_ = nullptr;
  BLECharacteristic* status_ = nullptr;
  Connections connections_{*this};
  Commands commands_{*this};
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  uint16_t connection_ = noConnection;
  uint16_t rejected_ = noConnection;
  bool armed_ = false;
  bool heatArmed_ = false;
  bool stopPending_ = false;
  uint32_t armedAt_ = 0;
  uint32_t lastStatus_ = 0;
  uint8_t pendingPattern_ = 0;
  uint8_t pendingLevel_ = 1;
  uint8_t pendingHeat_ = 0;
  uint8_t pendingCustomTarget_ = 0;
  uint32_t lastHeatContact_ = 0;
};
