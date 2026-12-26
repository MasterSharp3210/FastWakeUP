#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <USB.h>
#include <USBHIDMouse.h>
#include <tusb.h>

#define SERVICE_UUID        "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"

USBHIDMouse Mouse;
volatile bool wakeRequested = false;

class WakeCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    String val = pCharacteristic->getValue();
    val.trim();
    if (val == "WAKE") {
      wakeRequested = true;
    }
  }
};

void setup() {
  USB.usbAttributes(0xA0);
  Mouse.begin();
  USB.begin();
  delay(1500);

  BLEDevice::init("ESP32S3_WAKE");
  BLEServer* pServer = BLEDevice::createServer();
  BLEService* pService = pServer->createService(SERVICE_UUID);

  BLECharacteristic* pCharacteristic = pService->createCharacteristic(
      CHARACTERISTIC_UUID,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pCharacteristic->setCallbacks(new WakeCallbacks());

  pService->start();
  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();
}

void loop() {
  if (wakeRequested) {
    wakeRequested = false;

    if (tud_suspended()) {
      tud_remote_wakeup();
      delay(1000);
    }

    Mouse.move(10, 0, 0);
    delay(150);
    Mouse.move(-10, 0, 0);
  }
  delay(50);
}