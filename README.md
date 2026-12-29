<p align="center">
  <img src="docs/banner.png" alt="HealthVest OS — Elderly Chest-Vest Health & Fall-Detection Monitor" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Release-v4.3.0-0EA5E9?style=for-the-badge" alt="Release v4.3.0">
  <img src="https://img.shields.io/badge/MCU-ESP32--D0WD--V3-3B82F6?style=for-the-badge&logo=espressif&logoColor=white" alt="ESP32">
  <img src="https://img.shields.io/badge/Telegram-Direct_SIM800L_TLS_1.2-10B981?style=for-the-badge&logo=telegram&logoColor=white" alt="Direct SIM800L TLS 1.2">
  <img src="https://img.shields.io/badge/Cardiac_Monitor-50_Hz_R→L_Scroll-FF1E2E?style=for-the-badge" alt="50 Hz Cardiac Monitor">
  <img src="https://img.shields.io/badge/GPS-UBX_+_NVS_Last--Fix-2DD4BF?style=for-the-badge" alt="u-blox UBX GPS">
  <img src="https://img.shields.io/badge/License-MIT-F59E0B?style=for-the-badge" alt="MIT License">
</p>

---

**HealthVest OS v4.2** is a dual-core **ESP32** firmware, **AP-only offline web dashboard**, and **direct cellular Telegram bot** built for an **elderly chest-worn health monitoring and fall-detection vest**. It continuously tracks **SpO2, heart rate (with a live right-to-left scrolling crimson cardiac monitor), and temperature**, detects human slow falls at **100 Hz**, persists **last-known u-blox UBX GPS coordinates** across indoor drops and reboots, places/receives reliable **SIM800L emergency voice calls** (with verified `ATH` hang-up), and sends rich **Telegram alerts + interactive 2×4 bot menus directly over SIM800L 2G GPRS via ESP32 native `mbedTLS` TLS 1.2** — zero Wi-Fi uplink and zero relay server required.

> [!IMPORTANT]
> Blocking cellular AT commands, TLS 1.2 sockets, and HTTP serving run exclusively on **Core 0**, keeping **Core 1** dedicated to real-time 100 Hz IMU sampling, continuous MAX30102 FIFO draining, GPS parsing, buzzer alerts, and zero-flicker display rendering.

---

## Live System Photos

<p align="center">
  <img src="docs/photos/hardware_overview.jpg" alt="HealthVest OS Breadboard Prototype" width="32%">
  <img src="docs/photos/tft_vitals_live.jpg" alt="ST7735 Live Vitals Display" width="32%">
  <img src="docs/photos/dashboard_live.jpg" alt="Offline Wi-Fi AP Web Dashboard" width="32%">
</p>

<p align="center">
  <em>Left: Full breadboard build (ESP32, ST7735, MAX30102, MPU-6050, NEO-6M, DS18B20, SIM800L) · Middle: Live 1.8" ST7735 Vitals UI (100% SpO2, 76 BPM, LAYING BED) · Right: Offline Wi-Fi AP Web Dashboard on mobile (192.168.4.1)</em>
</p>

---

## Key Features (`v4.2.0`)

- **Direct SIM800L Telegram (`TLSv1.2`, No Wi-Fi Uplink, No Relay):** Runs **ESP32 native `mbedTLS`** over a raw SIM800L TCP socket (`AT+CIPSTART` / `AT+CIPSEND` / `AT+CIPRXGET=1`) with keep-alive sessions (`~1.9–6.3 s`), boot stale-update sync (`offset=-1`), and instant call/hang-up preemption (`AT+CIPCLOSE=1`).
- **Live Scrolling Medical Cardiac Monitor (TFT & Web):** Continuous **right-to-left scrolling** crimson **Lead-II P-QRS-T trace** on dotted charcoal medical paper with glowing right-edge lead dot, pulsing heart, balanced peak-to-baseline stroke weight, organic micro-ripple baseline, **`ECG STYLE / RAW PPG`** toggle, and forward-only beat events so zero beats are ever dropped.
- **Anti-Ramp-Up SpO2 & Fast Heart Rate:** MAX30102 hardware oversampling (`SMP_AVE=2`, `8192 nA`, `9.6 mA` LEDs), `1.1 s` finger-settle warm-up, perfusion-index / `R` gating, **2-window agreement + median-of-3** (locks straight at true SpO2 with zero low ramp-up), exact **100 Hz sample-clock HR timing**, adaptive peak envelope, outlier guard, and 6-beat trimmed mean.
- **Persistent Last-Known GPS (NVS Flash):** Tracks native **u-blox UBX** binary navigation frames (`NAV-POSLLH`, `NAV-SOL`, `NAV-VELNED`, `NAV-TIMEUTC`, `NAV-PVT`) with automatic NMEA fallback, and saves the last valid fix to **NVS** so indoor drops and reboots still display `LAST` / `LAST FIX` coordinates, age, Google Maps links, and Telegram map pins.
- **Chest-Vest Human Fall Detection (`cfgVer = 5`):** Combines soft free-fall/impact cues with a **2.5 s rolling human slow-fall kinematics detector** (`LURCH`, `BRACE`, `UNLOAD`), instant **stand-up re-arm** (`≤ 28°` for `0.6 s`), and explicit `UPRIGHT` / `LEANING` / `LAYING BED` / `FALL DET!` posture pills.
- **Verified Call Hang-Up & Zero SMS Collision:** Signed `int32_t` countdown math prevents `uint32_t` underflow, `AT+CMGS` SMS sending waits until `CALL_IDLE` so it never locks SIM800L UART2 mid-call, and `ATH`-first hang-up is backed by `AT+CPAS`/`AT+CLCC` verification plus a `15 s` background call-kill guard.
- **AP-Only Offline Web Dashboard:** Self-contained SPA served from `PROGMEM` at `http://192.168.4.1` (zero external CDNs). Wi-Fi runs strictly in `WIFI_AP` mode capped at **18.0 dBm** (`esp_wifi_set_max_tx_power(72)`).
- **Zero-Flicker 6-Page ST7735 UI:** Offscreen RAM framebuffer (`drawRGBBitmap`) for the scrolling cardiac monitor, dirty-diffed text everywhere else, and a dedicated **Pinout Reference** on page 6.
- **Breadboard Brownout Auto-Recovery:** 9-clock I2C bus clear + `Wire.setTimeOut(25)`, `MAX30102`/`MPU-6050` watchdog re-init, invisible TFT keep-alive (`2.5 s`) + register restore, DS18B20 `2 s` retry, GPS UBX re-config, and SIM800L auto re-init.

---

## Real-Time Cardiac Monitor & SpO2 Graph

<p align="center">
  <img src="docs/cardiac_monitor_graph.png" alt="Real-Time Right-to-Left Cardiac Monitor and SpO2 Anti-Ramp-Up Graph" width="100%">
</p>

> Vector source available at [`docs/cardiac_monitor_graph.svg`](docs/cardiac_monitor_graph.svg).

| Improvement | Previous (`v4.0`) | Latest (`v4.2.0`) |
| :--- | :--- | :--- |
| **SpO2 Lock** | Ramped slowly from ~75% over 15–20 s | `SMP_AVE=2` + `1.1 s` settle + 2-window agreement → locks straight at true value |
| **HR Timing** | Batched `millis()` timestamps | Exact **100 Hz sample clock** (`maxSampleIdx`) + 6-beat trimmed mean |
| **HR Lock Speed** | Blocked behind SpO2 warm-up | Starts after **`0.2 s`**, locks on **1st valid beat**, refines continuously |
| **Waveform Scroll** | Left-to-right erase-gap sweep (`12.5 Hz`) | **Continuous right-to-left scroll** (`25 Hz` `drawRGBBitmap` TFT / `60 FPS` Web) |
| **Beat Triggers** | Retroactive slot stamp (missed peaks) | **Forward-only events** (`tftBeatPending`, `webBeatPending`, `bs` sequence) |
| **Visual Style** | Thin cyan line | **Crimson P-QRS-T** on dotted charcoal grid + organic baseline micro-ripple + `ECG STYLE / RAW PPG` toggle |

---

## Direct SIM800L TLS 1.2 & Telegram Bot

<p align="center">
  <img src="docs/telegram_tls_architecture.png" alt="Direct SIM800L TLS 1.2 Telegram Bot Architecture" width="100%">
</p>

> Vector source available at [`docs/telegram_tls_architecture.svg`](docs/telegram_tls_architecture.svg).

Older SIM800L firmware (`1418B05SIM800L24`) only supports TLS 1.0, so direct `AT+HTTPSSL=1` calls to `api.telegram.org` fail with **`HTTP 606`**. HealthVest OS `v4.2.0` bypasses the modem's internal SSL stack entirely by running **ESP32 native `mbedTLS` TLS 1.2** over a raw SIM800L TCP socket:

- **Flash saved:** `97% → 94%` (removed `WiFiClientSecure` & `HTTPClient`)
- **Free heap during active TLS 1.2:** `~137.5 KB`
- **Live verified speed (2G GPRS):** Handshake `~10.6 s`, keep-alive requests **`~1.9–6.3 s`**
- **Voice-call safe:** `RING`, `ATD`, and `ATH` immediately preempt TLS (`AT+CIPCLOSE=1`) and reclaim UART2

### Interactive Bot Commands & 2×4 Inline Menu

| Command / Button | Action |
| :--- | :--- |
| `/start` / `/menu` / `/help` | Shows welcome message & interactive 2×4 control menu |
| `/status` (`📊 Full Stats`) | Full wearer summary (posture, tilt, SpO2, HR, temp, LIVE/LAST GPS, SIM/CSQ/V) |
| `/vitals` (`❤️ Vitals`) | SpO2, heart rate, finger status, temperature (°C / °F) |
| `/location` (`📍 Location`) | Live or last-known GPS coordinates + Google Maps link + Telegram map pin |
| `/fall` (`🧍 Fall/Bed`) | Current posture state, tilt angle, `\|A\|`, peak G, fall count, slow-fall config |
| `/network` (`📶 Network`) | SIM, carrier, signal CSQ, GPRS IP, supply voltage, AP clients, uptime, free heap |
| `/sos` (`📞 SOS Call`) | Places immediate emergency voice call to saved SOS number |
| `/cancel` (`🛑 Cancel/End`) | Cancels active fall alert / hangs up ongoing voice call |

*(Legacy optional Cloudflare Worker template kept at [`docs/telegram_relay_worker.js`](docs/telegram_relay_worker.js) if ever needed.)*

---

## Hardware Wiring Diagram

<p align="center">
  <img src="docs/wiring_diagram.png" alt="HealthVest OS Complete Wiring Diagram" width="100%">
</p>

> Vector source available at [`docs/wiring_diagram.svg`](docs/wiring_diagram.svg).

### Verified Pinout Table (ESP32 DevKit V1 — 30-Pin)

| Component | Module Pin | ESP32 Pin | Bus / Voltage / Notes |
| :--- | :--- | :--- | :--- |
| **1.8" ST7735 TFT (MSP1803)** | `CS` / `RESET` / `DC (A0)` | `GPIO 32` / `33` / `25` | HSPI control (`10 MHz`) |
| **1.8" ST7735 TFT (MSP1803)** | `SDA (MOSI)` / `SCK` / `LED (BL)` | `GPIO 26` / `27` / `14` | HSPI data / clock / backlight (`3.3V` logic) |
| **MAX30102 SpO2 / HR** | `SDA` / `SCL` | `GPIO 23` / `22` | Shared I2C (`0x57`), `3.3V` |
| **MPU-6050 IMU** | `SDA` / `SCL` | `GPIO 23` / `22` | Shared I2C (`0x68` / `0x69`), `±8g @ 100 Hz`, `3.3V` |
| **DS18B20 Temp Sensor** | `DATA (DQ)` | `GPIO 21 (D21)` | 1-Wire (`3.3V`; `4.7 kΩ` pull-up recommended for long cables) |
| **NEO-6M GPS** | `TX` / `RX` | `GPIO 19 (RX1)` / `18 (TX1)` | `UART1 @ 9600`, u-blox UBX (`5V` if onboard LDO, `3.3V` logic) |
| **SIM800L GSM / GPRS** | `TXD` / `RXD` / `RING (RI)` | `GPIO 16 (RX2)` / `17 (TX2)` / `5 (D5)` | `UART2 @ 9600`, `2 KB` RX buffer, `RI` active LOW |
| **SIM800L Audio** | `SPKP/SPKN`, `MICP/MICN` | Direct to `8 Ω` speaker & mic | Differential speaker (**never tie `SPKN` to `GND`**) |
| **Push Button (NO)** | Pin A / Pin B | `GPIO 13 (D13)` ↔ `GND` | `INPUT_PULLUP` (keep `D1/TX0`, `D3/RX0` free) |
| **Piezo Buzzer** | `+` / `−` | `GPIO 4 (D4)` ↔ `GND` | Direct LEDC PWM (`2.0–2.5 kHz`) |

> [!WARNING]
> **SIM800L Power & Audio Safety:** Bare red SIM800L boards require **3.7–4.2 V @ 2 A** (not 5 V). V2 boards with an onboard regulator accept **5 V @ 2 A**. Always tie power **GND** to ESP32 **GND**, and **never connect `SPKN` to `GND`**.

---

## Dual-Core System Architecture

<p align="center">
  <img src="docs/system_architecture.png" alt="Dual-Core FreeRTOS System Architecture" width="100%">
</p>

- **Core 1 (`loop()`):** Deterministic sensor polling (`100 Hz` IMU, oversampled MAX30102 FIFO drain, direct-register DS18B20, UBX GPS parser + last-fix recorder), fall state machine, debounced button, LEDC buzzer, `drawRGBBitmap` ST7735 UI, and brownout recovery.
- **Core 0 (`commsTask`, `14 KB` stack):** `WIFI_AP`-only SoftAP (`HealthVest-OS` / `192.168.4.1`, `18 dBm` cap), HTTP WebServer (`PROGMEM` SPA), `ArduinoJson 7` REST API, NVS config & GPS persistence, blocking SIM800L AT/call/SMS commands, and the native `mbedTLS` TLS 1.2 Telegram engine.
- **Cross-Core Sync:** `portMUX_TYPE stateMux` spinlock protects shared telemetry, 60-sample history ring, 160-sample `50 Hz` PPG ring, forward beat flags (`tftBeatPending`, `webBeatPending`, `beatSeq`), event log, and call flags.

---

## Chest-Vest Fall Detection

<p align="center">
  <img src="docs/fall_detection_flow.png" alt="Chest-Vest Low-Jerk Fall Detection Pipeline" width="100%">
</p>

Default thresholds (`cfgVer = 5`, live-tunable from the Web Dashboard and saved in NVS):

| Parameter | Default | Purpose |
| :--- | :--- | :--- |
| `humanSlowEn` | `true` (ON) | **Human Slow-Fall Guard (Path D):** upright (`≤30°`) → `>40°` in `≤2.8 s` + torso kinematics (`LURCH`, `BRACE`, or `UNLOAD`) |
| `slowGyroDps` | `55 °/s` | Base angular-rate threshold for human slow chest falls |
| `ffThreshG` | `0.82 g` | Soft chest unload / free-fall dip threshold (Path A) |
| `impactThreshG` | `1.38 g` | Cushioned bump after unload (`+0.30 g` direct impact in Path B) |
| `tiltThreshDeg` | `40°` | Strict upright/fallen posture check after `0.85–0.90 s` settle |
| `sustTiltEn` | `false` (OFF) | Optional tilt-only trigger (`2.5 s` held); OFF by default so calm bed lie-downs never alarm |
| `fallAlertSec` | `3 s` | Signed `int32_t` pre-call countdown (top warning + bottom calling dock) |
| `fallCooldownSec` | `15 s` | Post-cancel lockout — clears automatically after `0.6 s` upright (`≤ 28°`) |

---

## Controls & On-Device Screens

### Single-Button Controls (`D13` → `GND`)

| State | Action | Result |
| :--- | :--- | :--- |
| **Idle** | Short tap (`< 650 ms`) | Next TFT page |
| **Idle** | **Double tap** (`320 ms` window) | **Instant gyro & upright reset** (saves reference vector, snaps tilt to `0°`) |
| **Idle** | Hold `0.65 – 1.99 s` | Page-specific action (probe GPS, sync GPRS, rescan, beep test) |
| **Idle** | Hold `2.0 s` | Manual SOS voice call (+ optional SMS when `CALL_IDLE`) |
| **Fall Alert (3 s)** | Any press | **Instant cancel** (`500 ms` bounce lockout, auto re-arm on stand-up) |
| **Incoming Call** | Tap / Hold | Tap to **answer** · Hold to **reject** |
| **Outgoing / Active Call** | Tap / Hold | **Hang up** (`ATH`-first + `AT+CPAS` verify + `15 s` kill guard) |

### 6-Page ST7735 Display UI

| # | Screen | Contents |
| :---: | :--- | :--- |
| 1 | **Vitals** | SpO2 %, Heart Rate, Temp (°C/°F), Posture pill, **scrolling crimson P-QRS-T monitor** (`25 Hz`) |
| 2 | **Chest / IMU** | Tilt angle, AX / AY / AZ bars, posture state, live gyro & tilt fall graph |
| 3 | **GPS Track** | Satellites, PDOP, `LIVE` / `LAST` LAT / LON / ALT / UTC, age & UBX link stats |
| 4 | **Cell & Data** | Signal CSQ, GPRS IP, SIM, carrier, supply voltage, Web AP |
| 5 | **System Status** | Component health summary, uptime, recovery diagnostics |
| 6 | **Pinout** | Complete hardware pinout reference (no pin numbers on pages 1–5) |

---

## Offline Web Dashboard & REST API

1. Connect to the ESP32 Wi-Fi access point: **`HealthVest-OS`** (default password: `12345678` — change in `secrets.h` or dashboard).
2. Open **`http://192.168.4.1`** in any phone or laptop browser (100% offline — zero external CDNs).

| Endpoint | Method | Description |
| :--- | :---: | :--- |
| `/` | `GET` | Serves the self-contained dashboard SPA from `PROGMEM` |
| `/api/status` | `GET` | Live JSON snapshot (vitals, IMU, `LIVE`/`LAST` GPS, GSM, Telegram status, call, config, logs) |
| `/api/ppg?since=<seq>` | `GET` | Incremental **50 Hz PPG waveform**, beat sequence (`bs`), live `bpm`, `spo2`, rhythm regularity & jitter |
| `/api/history` | `GET` | 60-sample rolling telemetry ring buffer |
| `/api/config` | `POST` | Saves settings to RAM + NVS (`hvest`) and applies live |
| `/api/action` | `POST` | Remote commands (`call`, `answer`, `hangup`, `cancel_fall`, `test_fall`, `buzzer`, `calibrate_upright`, `zero_imu`, `temp_read`, `gsm_sync`, `gps_probe`, `tft_reset`, `rescan`, `audio`, `tg_test`, `tg_stats`, `page`, `clear_log`, `factory_reset`, `reboot`) |

---

## Getting Started (Build & Flash)

### 1. Required Arduino Libraries
Install via Arduino Library Manager or `arduino-cli lib install`:
- `Adafruit GFX Library` (`1.12.6+`)
- `Adafruit ST7735 and ST7789 Library` (`1.11.0+`)
- `Adafruit BusIO` (`1.17.4+`)
- `ArduinoJson` (`7.4.3+`)
- `TinyGPSPlus` (`1.0.3+`) *(NMEA fallback)*

Built-in ESP32 core (`esp32:esp32` `3.x`, tested on `3.3.11`): `SPI`, `Wire`, `WiFi`, `WebServer`, `Preferences`, **`mbedtls`** (native TLS 1.2 — no extra SSL libraries needed!).

### 2. Configure Private Credentials
Copy [`secrets.example.h`](secrets.example.h) to **`secrets.h`** (gitignored — never committed):

```cpp
#pragma once
#define DEFAULT_SOS_NUMBER "+8801XXXXXXXXX"
#define DEFAULT_AP_SSID    "HealthVest-OS"
#define DEFAULT_AP_PASS    "your-strong-pass"
#define DEFAULT_TG_TOKEN   "123456789:ABCdef..." // from @BotFather
#define DEFAULT_TG_CHAT_ID "-1001234567890"      // DM or private channel ID
```

### 3. Compile & Upload (`arduino-cli`)

```powershell
arduino-cli compile --fqbn esp32:esp32:esp32 --upload -p COM3 .
```

### 4. Serial Monitor Debug Keys (`115200` baud)

| Key | Action | Key | Action |
| :---: | :--- | :---: | :--- |
| `n` | Next display page | `c` | Answer incoming call |
| `l` | Trigger page hold action | `h` | Hang up active call |
| `f` | Trigger test 3 s fall alert | `s` | Rescan all sensors |
| `x` | Cancel active fall alert | `a` | Re-apply max audio boost |
| `z` | Instant gyro upright reset | `r` | Hard-reset ST7735 TFT |
| `d` | Dial SOS number | `t` | Play boot/test beep |
| `g` | Sync GPRS data PDP | `k` | Send live Telegram test alert |
| `m` | Dump SIM800L AT diagnostics | `p` | Dump 24-entry call/hang-up trace |

---

## Changelog

### `v4.3.0` — Balanced Fall Detection, Spike-Filtered Vitals Alerts, Dhaka Clock & Faster Telegram
- Tuned chest-vest fall detection (**`cfgVer = 6`**) to stop false warnings on normal movement (`tilt=50°`, `ff=0.62g`, `imp=1.75g`, `slowG=90°/s`, `1.3 s` settle, stricter `LURCH`/`BRACE`/`UNLOAD` cues).
- Added **spike-filtered Temp / SpO2 / Heart Rate alerts** (**`cfgVer = 7`**, default **`6 s`** delay, adjustable `2–30 s` on Web Dashboard) with buzzer, TFT toast, live dashboard banner + **`Silence 60s`**, and Telegram `⚠️ VITALS ALERT`.
- Added **12-hour `AM`/`PM` Dhaka local time (`UTC+6` BST)** from GPS in the upper-left status bar (replacing the 5 sensor dots) with indoor software holdover, compact signal bars, and shrunk page dots.
- Upgraded MAX30102 HR signal processing with a **2-stage cascaded `0.4–3.8 Hz` bandpass**, **parabolic sub-sample peak interpolation**, **dynamic dicrotic refractory (`52%`)**, `120 ms` bump lockout, and missed-beat harmonic guard.
- Sped up **Telegram button latency** (`3.5 s` warm keep-alive polling, `5 min` TLS lifetime, `1024 B` TCP chunks, `20 ms` RX wait, reply-first before `answerCallbackQuery`).

### `v4.2.0` — Direct SIM800L TLS 1.2 Telegram, Medical Cardiac Monitor & Persistent GPS
- Added **direct SIM800L `mbedTLS` TLS 1.2** Telegram bot integration (zero Wi-Fi uplink, zero relay, boot stale-update flush, instant call preemption, 2×4 interactive inline menu, rich HTML fall alerts + map pins).
- Fixed **SpO2 low ramp-up** (`SMP_AVE=2`, `8192 nA`, `9.6 mA` LEDs, `1.1 s` settle, 2-window agreement + median-of-3).
- Upgraded **Heart Rate** to exact **100 Hz sample-clock timing**, adaptive peak envelope, outlier guard, 6-beat trimmed mean, and `0.2 s` fast lock.
- Added **continuous right-to-left scrolling crimson Lead-II P-QRS-T cardiac monitor** (`drawRGBBitmap` on TFT at `25 Hz`, `60 FPS` Canvas + `/api/ppg` at `95 ms` on Web, balanced stroke weight, organic micro-ripple, forward-only beat events, `ECG STYLE / RAW PPG` toggle).
- Added **NVS-persisted Last-Known GPS Fix** (`LIVE` green / `LAST` amber with age + Google Maps link across TFT, Web Dashboard, Telegram, and SMS).
- Fixed **SMS vs voice-call UART2 collision** (`reqSmsSos` waits for `CALL_IDLE`, strict `>` wait + `ESC` abort, `ATH`-first hang-up, `AT+IPR=9600` lock).
- Switched Wi-Fi back to **AP-only (`WIFI_AP`)**, reducing flash usage from `97%` to **`94%`**.

### `v4.0.0` — Initial Dual-Core Release
- Dual-core FreeRTOS architecture, human slow-fall kinematics (`cfgVer = 5`), stand-up re-arm, split fall warning UI, u-blox UBX GPS, 6-page ST7735 display, offline Wi-Fi AP dashboard, brownout auto-recovery, and signed `int32_t` countdown fix.

---

## Repository Structure

```text
HealthVest-OS/
├── HealthWatch_OS.ino                 # Main dual-core ESP32 firmware (v4.2.0)
├── web_ui.h                           # Offline Web Dashboard SPA (PROGMEM)
├── secrets.example.h                  # Template credentials (committed)
├── secrets.h                          # Local SOS, AP & Telegram secrets (gitignored)
├── docs/
│   ├── banner.png / .svg                      # Hero banner
│   ├── telegram_tls_architecture.png / .svg   # Direct SIM800L TLS 1.2 + Bot diagram
│   ├── cardiac_monitor_graph.png / .svg       # Scrolling ECG/PPG & SpO2 fix graphic
│   ├── wiring_diagram.png / .svg              # Verified hardware wiring diagram
│   ├── system_architecture.png / .svg         # Dual-core FreeRTOS architecture diagram
│   ├── fall_detection_flow.png / .svg         # Chest-vest fall-detection flowchart
│   ├── telegram_relay_worker.js               # Optional legacy Cloudflare Worker relay
│   └── photos/
│       ├── hardware_overview.jpg              # Breadboard prototype photo
│       ├── tft_vitals_live.jpg                # Live ST7735 UI photo
│       └── dashboard_live.jpg                 # Mobile Web Dashboard screenshot
├── .gitignore
├── LICENSE                                    # MIT License
└── README.md
```

---
.
