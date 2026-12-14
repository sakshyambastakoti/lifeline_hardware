# NEPOLO AI V1.1 — Arduino IDE Setup & Wiring Guide

This folder contains the updated `nepolo_ai_v1_1.ino` sketch configured to use the **Adafruit ST7789** display driver (`Adafruit_GFX` + `Adafruit_ST7789`), replacing `TFT_eSPI` so no manual `User_Setup.h` configuration is needed.

---

## Folder Contents

- `nepolo_ai_v1_1.ino` — Main ESP32 Arduino sketch
- `README.md` — Arduino IDE setup steps and pin wiring guide

> **Note:** Keep `nepolo_ai_v1_1.ino` inside this `nepolo_ai_v1_1` folder. Arduino IDE requires the `.ino` filename and its parent folder name to match.

---

## Step-by-Step Arduino IDE Setup

### 1. Install ESP32 Board Support (`2.0.17`)
1. Open **File → Preferences**.
2. In **Additional boards manager URLs**, add:
   ```text
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
3. Open **Tools → Board → Boards Manager...**.
4. Search for **`esp32`** by **Espressif Systems** and install version **`2.0.17`**.

### 2. Install Required Libraries
Open **Sketch → Include Library → Manage Libraries...** (`Ctrl+Shift+I`) and install:
1. **`Adafruit GFX Library`** (by Adafruit)
2. **`Adafruit ST7735 and ST7789 Library`** (by Adafruit)
   - If prompted to install missing dependencies (such as `Adafruit BusIO`), click **Install all**.
3. **`ArduinoJson`** (by Benoit Blanchon, version **`7.x`**)

*(You do not need `TFT_eSPI`.)*

### 3. Open and Edit User Credentials
1. Open `nepolo_ai_v1_1.ino` in Arduino IDE.
2. Fill in your Wi-Fi and OpenAI API key near the top of the file:
   ```cpp
   const char* WIFI_SSID      = "YOUR_WIFI_NAME";
   const char* WIFI_PASSWORD  = "YOUR_WIFI_PASSWORD";
   const char* OPENAI_API_KEY = "YOUR_OPENAI_API_KEY";
   ```

### 4. Select Board & Partition Settings (**Tools** menu)
- **Board:** `ESP32 Dev Module`
- **Partition Scheme:** `Minimal SPIFFS (1.9MB APP with OTA/190KB SPIFFS)` *(or `Huge APP (3MB No OTA/1MB SPIFFS)`)*
  - Required so the compiled binary fits with Wi-Fi, TLS, JSON, and display libraries.
- **PSRAM:** `Disabled`
- **Upload Speed:** `921600` *(set to `115200` if flashing fails)*
- **Port:** Select your ESP32 COM port

### 5. Upload and Test
1. Click **Upload** (`Ctrl+U`).
   - *If upload stalls at `Connecting........`*: `TFT_RST` uses `GPIO 2` (an ESP32 strapping pin). Hold the **BOOT** button on the ESP32 until flashing starts, or temporarily unplug `GPIO 2` while uploading.
2. Open **Tools → Serial Monitor** at **`115200`** baud.
3. On boot, the ST7789 display should show `BOOTING` → `CONNECTING` → `NEPOLO ONLINE`.

---

## Hardware Wiring Reference

### ST7789 240×320 TFT Display (SPI)
| ST7789 Pin | ESP32 GPIO | Notes |
|---|---|---|
| `SCK` / `SCL` | `5` | `SPI_SCK` |
| `MOSI` / `SDA` | `27` | `SPI_MOSI` |
| `CS` | `16` | `TFT_CS` |
| `DC` | `4` | `TFT_DC` |
| `RST` / `RES` | `2` | `TFT_RST` |
| `VCC` | `3.3V` | Power |
| `BLK` / `LED` | `3.3V` | Backlight (screen stays dark if unconnected) |
| `GND` | `GND` | Ground |

> If your display is already wired to different GPIOs (for example default VSPI `SCK=18`, `MOSI=23`), update the `#define` values in `nepolo_ai_v1_1.ino` under `TFT DISPLAY PINS`.

### INMP441 Microphone (I2S0)
| INMP441 Pin | ESP32 GPIO | Notes |
|---|---|---|
| `SCK` / `BCLK` | `26` | `MIC_BCLK` |
| `WS` | `25` | `MIC_WS` |
| `SD` | `34` | `MIC_DATA` (input-only pin) |
| `L/R` | `GND` | Left channel |
| `VDD` | `3.3V` | Power |
| `GND` | `GND` | Ground |

### MAX98357A Speaker Amplifier (I2S1)
| MAX98357A Pin | ESP32 GPIO | Notes |
|---|---|---|
| `BCLK` | `14` | `AMP_BCLK` |
| `LRC` | **`21`** | `AMP_LRC` *(moved from `27` to avoid conflict with `SPI_MOSI`)* |
| `DIN` | `22` | `AMP_DIN` |
| `VIN` | `5V` or `3.3V` | Power |
| `GND` | `GND` | Ground |

### Talk Button
- Connect a push button between **`GPIO 33`** (`TALK_BUTTON`) and **`GND`** (uses internal `INPUT_PULLUP`).
