# ESP32-S3 BLE USB Wake (DIY Wake-on-LAN)

A simple, reliable alternative to Wake-on-LAN (WoL) for PCs where traditional WoL does not work (for example, Windows laptops or desktops using **Modern Standby / S0 Low Power Idle**).

It uses an **ESP32-S3** (or another native-USB Arduino/ESP board) plugged into the PC via USB to act as a wake-capable HID mouse, controlled over **Bluetooth Low Energy (BLE)** by an always-on low-power server (such as a **Banana Pi M2 Ultra**, Raspberry Pi, or similar Linux SBC). Running `wake.sh` remotely on the server sends a BLE command to the ESP32-S3, which sends a USB **Remote Wakeup** signal and moves the mouse to wake the screen so you can connect via **Chrome Remote Desktop**.

---

## How It Works

```text
[Remote Device (Phone / Laptop)]
            │  SSH / VPN (e.g. Tailscale)
            ▼
[Always-on Linux Server (e.g. Banana Pi M2 Ultra)]
            │  runs ./wake.sh
            │  sends "WAKE" over BLE
            ▼
[ESP32-S3 (plugged into PC USB port)]
            │  1. tud_remote_wakeup()  (if USB bus is suspended)
            │  2. tiny mouse movement  (wakes display stack)
            ▼
[Target Windows PC]  ──► Screen wakes up ──► Ready for Chrome Remote Desktop
```

---

## Requirements

### Hardware
- **Target PC** (Windows 10/11) with a USB port that remains powered during sleep/standby.
- **ESP32-S3** board (or any native-USB Arduino/ESP board that supports TinyUSB HID and BLE).
  - Plug it into the **native USB** port of the ESP32-S3 (not the UART-only port) and directly into a motherboard USB port on the PC (avoid unpowered USB hubs).
- **Always-on Bluetooth server** within BLE range of the PC — e.g., **Banana Pi M2 Ultra** (or Raspberry Pi) running Linux with Bluetooth enabled.

### Software
- **Arduino IDE** (or PlatformIO) with the **ESP32** board package installed (ESP32-S3 native USB enabled).
- On the Linux server (e.g. Banana Pi M2 Ultra):
  - **BlueZ** (`bluetoothctl` / `gatttool`), **or**
  - **Python 3** with `bleak` (recommended — more reliable across modern Linux distros).
- **Chrome Remote Desktop** (or any remote desktop client) configured on the target PC.
- Optional: **SSH** / **Tailscale** / **WireGuard** to reach the Linux server remotely from outside your home network.

---

## 1. Flash the ESP32-S3 Firmware (`wakeup.ino`)

> **Important:** By default, Arduino-ESP32 does **not** advertise the USB **Remote Wakeup** bit (`0x20` / `TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP`). Without it, Windows will not allow the device to wake the PC from sleep and will hide it from `powercfg /devicequery wake_programmable`.

### Arduino IDE Settings (ESP32-S3)
- **Board:** ESP32S3 Dev Module (or your specific S3 board)
- **USB Mode:** `USB-OTG (TinyUSB)`
- **USB CDC On Boot:** Enabled (optional)

### `wakeup.ino`

```cpp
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
  // 0x80 (mandatory USB config bit) | 0x20 (TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP)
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
      delay(1000); // wait for Windows to resume the USB bus
    }

    Mouse.move(10, 0, 0);
    delay(150);
    Mouse.move(-10, 0, 0);
  }
  delay(50);
}
```

After flashing, **unplug and replug** the ESP32-S3 so Windows re-enumerates its USB descriptor.

---

## 2. Configure Windows to Allow Wake

Open **PowerShell or Command Prompt as Administrator** and check which devices Windows recognizes as wake-capable:

```powershell
powercfg /devicequery wake_programmable
powercfg /devicequery wake_armed
```

Then enable wake on the ESP32-S3 mouse device:

### Option A — Device Manager
1. Press `Win + X` → **Device Manager**.
2. Expand **Mice and other pointing devices** (and check **Human Interface Devices**).
3. Right-click the ESP32-S3 HID mouse → **Properties** → **Power Management**.
4. Check **"Allow this device to wake the computer"** and click **OK**.

### Option B — Command Line (`powercfg`)
```powershell
powercfg /deviceenablewake "HID-compliant mouse"
```
*(Replace `"HID-compliant mouse"` with the exact name shown by `powercfg /devicequery wake_programmable` on your system — localized on non-English Windows, e.g. `"Mouse compatibile HID (002)"`.)*

### Verify Wake Capabilities (Optional)
You can confirm that the ESP32-S3 USB descriptor is exposing Remote Wakeup (`WakeD1`/`WakeD2 = True`) in PowerShell:

```powershell
Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_303A' } |
  Select-Object Class, FriendlyName, InstanceId
```

---

## 3. Set Up the Always-On Bluetooth Server (e.g. Banana Pi M2 Ultra)

1. Make sure Bluetooth is enabled and running on the server:
   ```bash
   sudo systemctl enable --now bluetooth
   sudo hciconfig hci0 up
   ```
2. Find the ESP32-S3 BLE device (`ESP32S3_WAKE`):
   ```bash
   bluetoothctl
   # inside bluetoothctl:
   scan on
   # wait until you see ESP32S3_WAKE and note its MAC address
   scan off
   quit
   ```
3. Install `bleak` (recommended) so `wake.sh` works reliably without deprecated `gatttool` issues:
   ```bash
   sudo apt update
   sudo apt install -y python3-pip bluez
   pip3 install --user bleak
   ```

---

## 4. Create `wake.sh`

Save the following script on your Banana Pi M2 Ultra (for example, `~/wake.sh`):

```bash
#!/usr/bin/env bash
set -euo pipefail

DEVICE_NAME="ESP32S3_WAKE"
CHAR_UUID="6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
PAYLOAD="WAKE"

python3 - <<EOF
import asyncio
from bleak import BleakClient, BleakScanner

async def main():
    print("Scanning for $DEVICE_NAME...")
    device = await BleakScanner.find_device_by_name("$DEVICE_NAME", timeout=10.0)
    if device is None:
        raise RuntimeError("$DEVICE_NAME not found. Make sure the ESP32-S3 is powered and advertising.")

    print(f"Found {device.name} ({device.address}), sending wake command...")
    async with BleakClient(device) as client:
        await client.write_gatt_char("$CHAR_UUID", b"$PAYLOAD", response=False)
    print("Wake signal sent!")

asyncio.run(main())
EOF
```

Make it executable:

```bash
chmod +x ~/wake.sh
```

> **Tip:** If scanning by name is slow, you can replace `find_device_by_name(...)` with the ESP32-S3's fixed MAC address from `bluetoothctl`.

---

## 5. Wake the PC Remotely

1. Connect to your Banana Pi M2 Ultra remotely (via SSH, VPN, or Tailscale):
   ```bash
   ssh user@your-banana-pi
   ```
2. Run the wake script:
   ```bash
   bash wake.sh
   ```
3. Wait a few seconds for Windows to resume and turn on the display stack.
4. Open **Chrome Remote Desktop** and connect to your PC.

---

## Troubleshooting

| Issue | Likely Cause & Fix |
| --- | --- |
| Works when screen is on, **does nothing from sleep** | Missing `USB.usbAttributes(0xA0)` (Remote Wakeup bit) or missing `tud_remote_wakeup()` before `Mouse.move(...)`. Re-flash `wakeup.ino` and replug the ESP32-S3. |
| **Power Management** tab missing or checkbox greyed out | Windows does not see `WakeD1/WakeD2` capability in the USB descriptor. Verify `USB.usbAttributes(0xA0)` is called **before** `USB.begin()`. |
| ESP32-S3 **powers off** when PC sleeps | BIOS/UEFI cuts USB power in sleep. Disable **ErP Ready** and enable **USB Power in S3/Sleep** or **Resume by USB Device** in BIOS. |
| `ESP32S3_WAKE` **not found** by `wake.sh` | Check that the ESP32-S3 is powered during sleep, within BLE range of the Banana Pi M2 Ultra, and not currently connected to another BLE central (e.g., your phone). |
| PC uses **Modern Standby (S0)** and mouse wiggle alone does not wake the screen | In addition to `Mouse.move(...)`, include `USBHIDKeyboard` in `wakeup.ino` and tap a harmless key (such as `Shift` or `Ctrl`) right after `tud_remote_wakeup()`. |
| Chrome Remote Desktop still shows offline briefly | Wait 5–10 seconds after running `./wake.sh` so the network and display stack finish resuming. |

---

## Summary of Files

- **`wakeup.ino`** — ESP32-S3 firmware advertising `ESP32S3_WAKE` over BLE with USB Remote Wakeup enabled.
- **`wake.sh`** — Script executed on the always-on Bluetooth server (e.g. Banana Pi M2 Ultra) to send `"WAKE"` to the ESP32-S3.
