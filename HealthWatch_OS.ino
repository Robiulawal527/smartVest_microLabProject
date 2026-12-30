// HealthVest firmware - start with setup() and loop() near the end of this file.
// Core 1 reads sensors, checks alerts and updates the screen and buzzer.
// Core 0 runs commsTask() for the dashboard, modem and Telegram.
// The cores share readings through publishSnapshot() and request work with req... flags.
//
// To follow a fall from sensor to phone call, search for these functions in order:
// pollMPU() -> runFallDetector() -> triggerFallAlert() -> loop() countdown
// -> startSosDial() -> commsTask() -> gsmExecDial().
#include <SPI.h>
#include <Wire.h>
#include <WiFi.h>
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/error.h"
#include <esp_wifi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <TinyGPSPlus.h>
#include <math.h>
#include "soc/gpio_struct.h"
#include "web_ui.h"
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #include "secrets.example.h"
#endif

// ===================== PINOUT (unchanged & verified) =====================
static const int PIN_I2C_SDA  = 23;
static const int PIN_I2C_SCL  = 22;
static const int GPS_RX_PIN   = 19; // GPS TX -> ESP32 GPIO 19
static const int GPS_TX_PIN   = 18; // GPS RX -> ESP32 GPIO 18
static const int GSM_RX_PIN   = 16; // SIM800L TXD -> ESP32 GPIO 16 (RX2)
static const int GSM_TX_PIN   = 17; // SIM800L RXD -> ESP32 GPIO 17 (TX2)
static const int GSM_RING_PIN = 5;  // SIM800L RING -> ESP32 GPIO 5 (D5, active LOW)
static const int TFT_CS       = 32;
static const int TFT_RST      = 33;
static const int TFT_DC       = 25;
static const int TFT_MOSI     = 26;
static const int TFT_SCLK     = 27;
static const int TFT_BL       = 14;
static const int DS18B20_PIN  = 21; // D21 (1-Wire, 3.3V)
static const int BUZZER_PIN   = 4;  // D4
static const int BUTTON_PIN   = 13; // D13 (normally-open D13 -> GND)

// ===================== DISPLAY & PALETTE =====================
SPIClass hspi(HSPI);
Adafruit_ST7735 tft(&hspi, TFT_CS, TFT_DC, TFT_RST);
static const uint32_t TFT_SPI_HZ = 10000000;

static const uint16_t C_BG     = 0x0022;
static const uint16_t C_BAR    = 0x0864;
static const uint16_t C_CARD   = 0x10C6;
static const uint16_t C_CARD2  = 0x1949;
static const uint16_t C_LINE   = 0x29CB;
static const uint16_t C_TEXT   = 0xFFFF;
static const uint16_t C_MUTED  = 0xA557;
static const uint16_t C_CYAN   = 0x07FF;
static const uint16_t C_RED    = 0xFA0A;
static const uint16_t C_GREEN  = 0x27F0;
static const uint16_t C_AMBER  = 0xFE40;
static const uint16_t C_BLUE   = 0x3DDF;
static const uint16_t C_PURPLE = 0xC33F;
static const uint16_t C_LIME   = 0x97E0;
static const uint16_t C_ORANGE = 0xFCA0;
static const uint16_t C_PINK   = 0xF99F;
static const uint16_t C_CALL_R = 0x8003;
static const uint16_t C_CALL_G = 0x0264;
static const uint16_t C_CALL_O = 0x012B;
static const uint16_t C_FALL_R = 0xA002;

// ===================== CONFIG (persisted in NVS) =====================
struct WatchConfig {
  char wearer[24];
  char sos[24];
  char ssid[28];
  char pass[28];
  char apn[28];
  bool fallEn;
  bool fallTiltReq;
  bool fallTestNoCall;
  bool humanSlowEn;
  float slowGyroDps;
  bool sustTiltEn;
  float sustTiltSec;
  float ffThreshG;
  float impactThreshG;
  int tiltThreshDeg;
  int fallAlertSec;
  int fallCooldownSec;
  int callHoldMs;
  bool autoSms;
  bool buzEn;
  bool navSnd;
  int spkVol;
  int micGain;
  int chfa;
  bool vitAlert;
  int vitDelaySec; // Spike-filter hold time (2-30s) before temp/SpO2/HR triggers alarm!
  int spLo;
  int hrLo;
  int hrHi;
  float tHi;
  bool refCal;
  float refX;
  float refY;
  float refZ;
  bool tgEn;
  bool tgPoll;
  char tgToken[56];
  char tgChatId[24];
  char tgRelay[84];
  char staSsid[28];
  char staPass[32];
};

static WatchConfig cfg;
static Preferences prefs;
static portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;

static void loadDefaultConfig(WatchConfig &c) {
  strlcpy(c.wearer, "Wearer", sizeof(c.wearer));
  strlcpy(c.sos, DEFAULT_SOS_NUMBER, sizeof(c.sos));
  strlcpy(c.ssid, DEFAULT_AP_SSID, sizeof(c.ssid));
  strlcpy(c.pass, DEFAULT_AP_PASS, sizeof(c.pass));
  strlcpy(c.apn, "auto", sizeof(c.apn));
  c.fallEn = true;
  c.fallTiltReq = true;
  c.fallTestNoCall = false;
  c.humanSlowEn = true;      // ON: human slow chest-fall kinematics (slump/slip/faint w/o hard spike)
  c.slowGyroDps = 90.0f;     // Torso angular rate cue for slow chest falls (deg/s; rejects normal bending)
  c.sustTiltEn = false;      // OFF by default so calmly lying down in bed won't call SOS!
  c.sustTiltSec = 2.5f;
  c.ffThreshG = 0.62f;       // Real chest unload dip (ignores walking/desk wiggles ~0.75-0.88g)
  c.impactThreshG = 1.75f;   // Real cushioned impact (ignores brisk steps/pats ~1.3-1.6g)
  c.tiltThreshDeg = 50;      // Rejects leaning/sitting (35-48 deg); catches real falls (>50 deg)
  c.fallAlertSec = 3;
  c.fallCooldownSec = 15;
  c.callHoldMs = 2000;
  c.autoSms = false;
  c.buzEn = true;
  c.navSnd = true;
  c.spkVol = 100;
  c.micGain = 15;
  c.chfa = 0;
  c.vitAlert = true;
  c.vitDelaySec = 6; // Must stay abnormal for 6s straight to reject sudden spikes!
  c.spLo = 92;
  c.hrLo = 50;
  c.hrHi = 120;
  c.tHi = 37.8f;
  c.refCal = false;
  c.refX = 0.0f; c.refY = 1.0f; c.refZ = 0.0f;
  strlcpy(c.tgToken,  DEFAULT_TG_TOKEN,   sizeof(c.tgToken));
  strlcpy(c.tgChatId, DEFAULT_TG_CHAT_ID, sizeof(c.tgChatId));
  strlcpy(c.tgRelay,  DEFAULT_TG_RELAY,   sizeof(c.tgRelay));
  strlcpy(c.staSsid,  DEFAULT_STA_SSID,   sizeof(c.staSsid));
  strlcpy(c.staPass,  DEFAULT_STA_PASS,   sizeof(c.staPass));
  c.tgEn   = (strlen(c.tgToken) > 10 && strlen(c.tgChatId) > 2);
  c.tgPoll = c.tgEn;
}

// Last-known GPS fix persistence (survives indoor signal drops & reboots!)
static bool     lastFixValid = false, lastFixFromBoot = false;
static double   lastFixLat = 0.0, lastFixLon = 0.0;
static float    lastFixAltM = 0.0f, lastFixHaccM = 0.0f;
static int      lastFixSats = 0;
static uint32_t lastFixMs = 0, lastGpsSaveMs = 0;
static char     lastFixUtcStr[12] = "";
static volatile bool reqSaveGps = false;

// Start with defaults so a new device or a missing preference still has a value.
// Saved settings override the defaults, including the fall thresholds and SOS number.
static void loadConfig() {
  loadDefaultConfig(cfg);
  if (!prefs.begin("hvest", true)) return;
  String s;
  s = prefs.getString("wearer", cfg.wearer); strlcpy(cfg.wearer, s.c_str(), sizeof(cfg.wearer));
  s = prefs.getString("sos", cfg.sos);       strlcpy(cfg.sos, s.c_str(), sizeof(cfg.sos));
  s = prefs.getString("ssid", cfg.ssid);     strlcpy(cfg.ssid, s.c_str(), sizeof(cfg.ssid));
  s = prefs.getString("pass", cfg.pass);     if (s.length() >= 8) strlcpy(cfg.pass, s.c_str(), sizeof(cfg.pass));
  s = prefs.getString("apn", cfg.apn);       strlcpy(cfg.apn, s.c_str(), sizeof(cfg.apn));
  cfg.fallEn         = prefs.getBool("fallEn", cfg.fallEn);
  cfg.fallTiltReq    = prefs.getBool("fallTilt", cfg.fallTiltReq);
  cfg.fallTestNoCall = prefs.getBool("fallTest", cfg.fallTestNoCall);
  cfg.humanSlowEn    = prefs.getBool("slowEn", cfg.humanSlowEn);
  cfg.slowGyroDps    = prefs.getFloat("slowG", cfg.slowGyroDps);
  cfg.sustTiltEn     = prefs.getBool("sustEn", cfg.sustTiltEn);
  cfg.sustTiltSec    = prefs.getFloat("sustSec", cfg.sustTiltSec);
  cfg.ffThreshG      = prefs.getFloat("ffG", cfg.ffThreshG);
  cfg.impactThreshG  = prefs.getFloat("impG", cfg.impactThreshG);
  cfg.tiltThreshDeg  = prefs.getInt("tiltD", cfg.tiltThreshDeg);
  cfg.fallAlertSec   = prefs.getInt("fallSec", cfg.fallAlertSec);
  cfg.fallCooldownSec= prefs.getInt("fallCd", cfg.fallCooldownSec);
  cfg.callHoldMs     = prefs.getInt("callH", cfg.callHoldMs);
  cfg.autoSms        = prefs.getBool("autoSms", cfg.autoSms);
  cfg.buzEn          = prefs.getBool("buzEn", cfg.buzEn);
  cfg.navSnd         = prefs.getBool("navSnd", cfg.navSnd);
  cfg.spkVol         = prefs.getInt("spk", cfg.spkVol);
  cfg.micGain        = prefs.getInt("mic", cfg.micGain);
  cfg.chfa           = prefs.getInt("chfa", cfg.chfa);
  cfg.vitAlert       = prefs.getBool("vitAl", cfg.vitAlert);
  cfg.vitDelaySec    = constrain(prefs.getInt("vitDel", cfg.vitDelaySec), 2, 30);
  cfg.spLo           = prefs.getInt("spLo", cfg.spLo);
  cfg.hrLo           = prefs.getInt("hrLo", cfg.hrLo);
  cfg.hrHi           = prefs.getInt("hrHi", cfg.hrHi);
  cfg.tHi            = prefs.getFloat("tHi", cfg.tHi);
  cfg.refCal         = prefs.getBool("refCal", cfg.refCal);
  cfg.refX           = prefs.getFloat("refX", cfg.refX);
  cfg.refY           = prefs.getFloat("refY", cfg.refY);
  cfg.refZ           = prefs.getFloat("refZ", cfg.refZ);
  s = prefs.getString("tgTok", cfg.tgToken);   if (s.length() > 0) strlcpy(cfg.tgToken, s.c_str(), sizeof(cfg.tgToken));
  s = prefs.getString("tgChat", cfg.tgChatId); if (s.length() > 0) strlcpy(cfg.tgChatId, s.c_str(), sizeof(cfg.tgChatId));
  s = prefs.getString("tgRel", cfg.tgRelay);   strlcpy(cfg.tgRelay, s.c_str(), sizeof(cfg.tgRelay));
  s = prefs.getString("staSsid", cfg.staSsid); if (s.length() > 0) strlcpy(cfg.staSsid, s.c_str(), sizeof(cfg.staSsid));
  s = prefs.getString("staPass", cfg.staPass); if (s.length() > 0) strlcpy(cfg.staPass, s.c_str(), sizeof(cfg.staPass));
  cfg.tgEn           = prefs.getBool("tgEn", cfg.tgEn);
  cfg.tgPoll         = prefs.getBool("tgPoll", cfg.tgPoll);
  if (prefs.getBool("gValid", false)) {
    lastFixValid = true;
    lastFixFromBoot = false;
    lastFixLat   = prefs.getDouble("gLat", 0.0);
    lastFixLon   = prefs.getDouble("gLon", 0.0);
    lastFixAltM  = prefs.getFloat("gAlt", 0.0f);
    lastFixHaccM = prefs.getFloat("gAcc", 0.0f);
    lastFixSats  = prefs.getInt("gSat", 0);
    strlcpy(lastFixUtcStr, prefs.getString("gUtc", "").c_str(), sizeof(lastFixUtcStr));
  }
  int ver            = prefs.getInt("cfgVer", 1);
  prefs.end();
  // Migrate older NVS to v6 (balanced chest-vest fall thresholds; stops false triggers on normal movement!)
  if (ver < 6) {
    cfg.fallAlertSec = 3;
    cfg.tiltThreshDeg = 50;
    cfg.fallTiltReq = true;
    cfg.fallEn = true;
    cfg.humanSlowEn = true;
    cfg.slowGyroDps = 90.0f;
    cfg.sustTiltEn = false;
    cfg.sustTiltSec = 2.5f;
    cfg.ffThreshG = 0.62f;
    cfg.impactThreshG = 1.75f;
    cfg.fallCooldownSec = 15;
    if (prefs.begin("hvest", false)) {
      prefs.putInt("fallSec", 3);
      prefs.putInt("tiltD", 50);
      prefs.putBool("fallTilt", true);
      prefs.putBool("fallEn", true);
      prefs.putBool("slowEn", true);
      prefs.putFloat("slowG", 90.0f);
      prefs.putBool("sustEn", false);
      prefs.putFloat("sustSec", 2.5f);
      prefs.putFloat("ffG", 0.62f);
      prefs.putFloat("impG", 1.75f);
      prefs.putInt("fallCd", 15);
      prefs.putInt("cfgVer", 6);
      prefs.end();
    }
  }
  // Migrate older NVS to v7: enable Temp/SpO2/HR alerts with 6s spike-filter delay
  if (ver < 7) {
    cfg.vitAlert = true;
    cfg.vitDelaySec = 6;
    if (prefs.begin("hvest", false)) {
      prefs.putBool("vitAl", true);
      prefs.putInt("vitDel", 6);
      prefs.putInt("cfgVer", 7);
      prefs.end();
    }
  }
}

static void saveConfig(const WatchConfig &c) {
  if (!prefs.begin("hvest", false)) return;
  prefs.putString("wearer", c.wearer);
  prefs.putString("sos", c.sos);
  prefs.putString("ssid", c.ssid);
  prefs.putString("pass", c.pass);
  prefs.putString("apn", c.apn);
  prefs.putBool("fallEn", c.fallEn);
  prefs.putBool("fallTilt", c.fallTiltReq);
  prefs.putBool("fallTest", c.fallTestNoCall);
  prefs.putBool("slowEn", c.humanSlowEn);
  prefs.putFloat("slowG", c.slowGyroDps);
  prefs.putBool("sustEn", c.sustTiltEn);
  prefs.putFloat("sustSec", c.sustTiltSec);
  prefs.putFloat("ffG", c.ffThreshG);
  prefs.putFloat("impG", c.impactThreshG);
  prefs.putInt("tiltD", c.tiltThreshDeg);
  prefs.putInt("fallSec", c.fallAlertSec);
  prefs.putInt("fallCd", c.fallCooldownSec);
  prefs.putInt("callH", c.callHoldMs);
  prefs.putBool("autoSms", c.autoSms);
  prefs.putBool("buzEn", c.buzEn);
  prefs.putBool("navSnd", c.navSnd);
  prefs.putInt("spk", c.spkVol);
  prefs.putInt("mic", c.micGain);
  prefs.putInt("chfa", c.chfa);
  prefs.putBool("vitAl", c.vitAlert);
  prefs.putInt("vitDel", c.vitDelaySec);
  prefs.putInt("spLo", c.spLo);
  prefs.putInt("hrLo", c.hrLo);
  prefs.putInt("hrHi", c.hrHi);
  prefs.putFloat("tHi", c.tHi);
  prefs.putBool("refCal", c.refCal);
  prefs.putFloat("refX", c.refX);
  prefs.putFloat("refY", c.refY);
  prefs.putFloat("refZ", c.refZ);
  prefs.putBool("tgEn", c.tgEn);
  prefs.putBool("tgPoll", c.tgPoll);
  prefs.putString("tgTok", c.tgToken);
  prefs.putString("tgChat", c.tgChatId);
  prefs.putString("tgRel", c.tgRelay);
  prefs.putString("staSsid", c.staSsid);
  prefs.putString("staPass", c.staPass);
  prefs.putInt("cfgVer", 5);
  prefs.end();
}

// ===================== EVENT LOG & HISTORY =====================
struct EventItem { uint32_t t; uint8_t sev; char msg[40]; };
static const int LOG_MAX = 20;
static EventItem evLog[LOG_MAX];
static int evHead = 0, evCount = 0;

static void addEvent(uint8_t sev, const char *msg) {
  portENTER_CRITICAL(&stateMux);
  evLog[evHead].t = millis() / 1000;
  evLog[evHead].sev = sev;
  strlcpy(evLog[evHead].msg, msg, sizeof(evLog[evHead].msg));
  evHead = (evHead + 1) % LOG_MAX;
  if (evCount < LOG_MAX) evCount++;
  portEXIT_CRITICAL(&stateMux);
  Serial.printf("[EVT] %s\n", msg);
}

static const int HIST_N = 60;
static float histSpo2[HIST_N], histHr[HIST_N], histTemp[HIST_N], histAmag[HIST_N], histTilt[HIST_N], histGyro[HIST_N];
static int histIdx = 0, histCnt = 0;
static uint32_t lastHistMs = 0;
static float winPeakG = 1.0f, winPeakGyro = 0.0f;

// ===================== SERIAL & WEB OBJECTS =====================
HardwareSerial gpsSerial(1);
HardwareSerial gsmSerial(2);
TinyGPSPlus gps;
WebServer server(80);
TaskHandle_t commsTaskHandle = nullptr;

// ===================== OS PAGES & CALL/FALL STATE =====================
enum Page {
  PAGE_VITALS = 0, PAGE_IMU = 1, PAGE_GPS = 2,
  PAGE_GSM = 3, PAGE_SYS = 4, PAGE_PINOUT = 5, PAGE_COUNT = 6
};
static const uint16_t PAGE_ACCENT[PAGE_COUNT] = {
  C_CYAN, C_BLUE, C_GREEN, C_PURPLE, C_AMBER, C_PINK
};
static volatile Page curPage = PAGE_VITALS;
static volatile bool pageNeedsFrame = true;

enum CallState {
  CALL_IDLE = 0, CALL_RINGING = 1, CALL_OUTGOING = 2, CALL_ACTIVE = 3, CALL_FALL_ALERT = 4
};
static volatile CallState callState = CALL_IDLE;
static CallState prevCallState = CALL_IDLE;

static String callerNum = "";
static String callStatusMsg = "";
static volatile uint32_t callStartMs = 0;
static volatile uint32_t fallAlertStartMs = 0;
static volatile uint32_t lastFallCancelMs = 0;
static volatile bool fallDialActive = false;
static uint32_t lastFallCooldownMs = 0;
static uint32_t fallCount = 0;
static String lastFallStr = "None";

// Button (tap=next page, double-tap=instant gyro reset, 0.65s=page action, 2s=SOS call)
static const uint32_t ACTION_HOLD_MS = 650;
static const uint32_t DEBOUNCE_MS    = 35;
static const uint32_t DBL_TAP_MS     = 320;
static int btnIdle = HIGH, btnRawLast = HIGH;
static bool btnDown = false, btnStage2Fired = false, btnCallFired = false, btnSwallowRel = false;
static bool pendingSingleTap = false;
static uint32_t btnDebounceMs = 0, btnDownMs = 0, firstTapRelMs = 0, btnLockUntil = 0;
static int prevHoldBarW = 0;
static uint8_t prevHoldStage = 0;
static volatile uint32_t btnPressCount = 0;

// RING pin ISR
static volatile bool ringIsrFlag = false;
static uint32_t ringLowStartMs = 0;
static volatile uint32_t lastRingEventMs = 0;
static uint32_t lastRingBeepMs = 0;
static uint8_t ringPhase = 0;
void IRAM_ATTR onRingISR() { ringIsrFlag = true; }

// ===================== SENSOR STATE (owned by Core 1) =====================
static const uint8_t MAX_ADDR = 0x57;
static const uint32_t FINGER_THRESH = 40000;
static bool maxOk = false, fingerOn = false, spo2Valid = false, bpmValid = false;
static uint8_t maxPartId = 0, maxFailStreak = 0;
static double dcRed = 0, dcIR = 0, acFiltIR = 0, acLp1 = 0, acLp2 = 0, acSqRed = 0, acSqIR = 0;
static float  prevRaw2 = 0, prevRaw1 = 0, lastBeatFrac = 0.0f;
static int    maxBumpSkip = 0;
static int spo2Win = 0, bpmIdx = 0, bpmCnt = 0;
static int maxSettleLeft = 0, maxWarmCnt = 0;
static float spo2Val = 0, bpmVal = 0, prevAc = 0, acPeak = 200.0f, acFloor = -100.0f;
static float bpmBuf[6] = {0}, spHist[3] = {0};
static int spHistCnt = 0, spHistIdx = 0;
static float spPending = 0, hrPending = 0;
static bool spHasPend = false, hrHasPend = false;
static uint32_t maxSampleIdx = 0, lastBeatIdx = 0, candBeatIdx = 0;
static float candBeatVal = 0;
static int fallStreak = 0;
static uint32_t lastBeatMs = 0, beatFlashUntil = 0;
static bool rising = false, inPeak = false;

static const int WX = 7, WY = 114, WW = 114, WH = 24;
static int waveCur = 0, wavePrevY = WY + WH / 2;
static float waveMin = -400, waveMax = 400, waveLatest = 0;
static bool waveDirty = false;

// Real-time 50 Hz medical PPG waveform ring buffer + rhythm regularity (for TFT & Web monitor)
static const int PPG_N = 160; // 3.2s @ 50 Hz
static int16_t   ppgRing[PPG_N] = {0};
static uint8_t   ppgBeat[PPG_N] = {0};
static volatile uint32_t ppgSeq = 0, beatSeq = 0;
static volatile bool tftBeatPending = false, webBeatPending = false;
static volatile int ppgHead = 0;
static uint32_t  tftPpgSeq = 0;
static float     ppgEnvMin = -250.0f, ppgEnvMax = 250.0f;
static uint8_t   ppgDecim = 0;
static uint16_t  ibiHist[8] = {0};
static int       ibiCnt = 0, ibiIdx = 0;
static volatile float ibiJitterMs = 0.0f;
static volatile bool  hrRegular = true;

static bool mpuOk = false;
static uint8_t mpuAddr = 0x68, mpuWho = 0, mpuFailStreak = 0;
static float ax = 0, ay = 0, az = 0, aMag = 0, gx = 0, gy = 0, gz = 0, mpuTemp = 0;
static float gxOff = 0, gyOff = 0, gzOff = 0;
static float tiltDeg = 0, peakGAll = 1.0f, gyroMag = 0.0f, peakGyroAll = 0.0f;
static uint8_t postureCode = 0; // 0=UPRIGHT, 1=LEAN, 2=LYING

// Live scrolling Gyro & Tilt fall graph on Motion page (PAGE_IMU)
static const int GWX = 7, GWY = 111, GWW = 114, GWH = 24;
static int gWaveCur = 0, gWavePrevY = GWY + GWH - 1, tWavePrevY = GWY + GWH - 1;
static bool gWaveDirty = false;
static float gWaveLatest = 0.0f;

// Fall detection state machine (100 Hz, human chest-vest fast + slow kinematics + sleep/lay detection)
enum FallPhase { FALL_IDLE = 0, FALL_FF_SEEN = 1, FALL_WAIT_POSTURE = 2 };
static FallPhase fallPhase = FALL_IDLE;
static uint32_t fallFfMs = 0, fallImpactMs = 0, tiltOverStartMs = 0, lastUprightMs = 0;
static uint32_t uprightSinceMs = 0, cancelBounceUntilMs = 0;
static float fallImpactG = 0, fallPeakGyro = 0, fallDeltaA = 0;
static bool sustTiltArmed = false, tiltInitialized = false, fallFromSlow = false;
static bool layingBedActive = false, fallLatched = false;
// Rolling 2.5 s window (25 bins x 100 ms) for human slow-fall kinematics
static const int FHIST_N = 25;
static float fhAMin[FHIST_N], fhAMax[FHIST_N], fhGPk[FHIST_N], fhTMin[FHIST_N];
static int fhIdx = 0;
static uint32_t fhBinStartMs = 0;
static float fhCurAMin = 1.0f, fhCurAMax = 1.0f, fhCurGPk = 0.0f, fhCurTMin = 90.0f;
static bool fhReady = false;

static void resetFallHistory(float curTilt) {
  for (int i = 0; i < FHIST_N; i++) {
    fhAMin[i] = 1.0f; fhAMax[i] = 1.0f; fhGPk[i] = 0.0f; fhTMin[i] = curTilt;
  }
  fhIdx = 0;
  fhBinStartMs = millis();
  fhCurAMin = 1.0f; fhCurAMax = 1.0f; fhCurGPk = 0.0f; fhCurTMin = curTilt;
  fhReady = true;
}

// DS18B20 (D21)
static bool dsOk = false, dsParasite = false, dsHasExtPull = false, dsConverting = false, dsLoggedFirst = false;
static uint8_t dsFam = 0, dsFailStreak = 0, dsReadWaitUs = 10;
static char dsRomStr[20] = "--";
static float dsTempC = NAN;
static uint32_t dsConvStart = 0, lastDsRetryMs = 0, lastDsDiagMs = 0;
static portMUX_TYPE owMux = portMUX_INITIALIZER_UNLOCKED;

// GPS (UART1 owned by Core 1) — u-blox UBX binary primary, NMEA fallback
static bool gpsOk = false, gpsSwapped = false;
static int gpsRxAct = GPS_RX_PIN, gpsTxAct = GPS_TX_PIN;
static uint32_t gpsBaud = 9600, gpsBytes = 0, gpsLastByteMs = 0;
static String gpsNote = "NO RX";

// UBX binary telemetry state
static bool ubxActive = false, ubxFixOk = false, ubxTimeValid = false;
static uint8_t ubxFixType = 0, ubxNumSV = 0;
static uint16_t ubxPdop100 = 0;
static uint32_t ubxFrames = 0, ubxAckCnt = 0, ubxNakCnt = 0, ubxBadCrc = 0, ubxLastFrameMs = 0;
static uint32_t ubxLastCfgMs = 0;
static double ubxLat = 0.0, ubxLon = 0.0;
static float ubxAltM = 0.0f, ubxSpeedKph = 0.0f, ubxHaccM = 0.0f;
static uint8_t ubxHour = 0, ubxMin = 0, ubxSec = 0;
// UBX parser state machine
static uint8_t ubxState = 0, ubxCls = 0, ubxId = 0, ubxCkA = 0, ubxCkB = 0, ubxRxCkA = 0;
static uint16_t ubxLen = 0, ubxIdx = 0;
static uint8_t ubxPay[100];

// ===================== GSM STATE (owned by Core 0) =====================
static volatile bool gsmOk = false, gsmSwapped = false, gsmRegOk = false, gsmSimReady = false;
static volatile bool gsmGprsAttach = false, gsmDataUp = false;
static int gsmRxAct = GSM_RX_PIN, gsmTxAct = GSM_TX_PIN;
static uint32_t gsmBaud = 9600;
static volatile int gsmRssi = -1, gsmBattMv = 0;
static String gsmSim = "--", gsmCreg = "--", gsmUrc = "";
static String gsmOperator = "", gsmApn = "internet", gsmIp = "", gsmDataNote = "OFF";
static uint8_t gsmFailStreak = 0;
static bool gsmNeedReinit = false;
static int gsmSpkMax = 100, gsmMicMax = 15, gsmRingerMax = 100;

// Recovery counters
static volatile uint32_t i2cRecCnt = 0, tftRecCnt = 0, gsmRecCnt = 0;
static int resetReasonCode = 0;

// Cross-core command flags (Web / Core 0 <-> Core 1)
static volatile bool reqDialSos = false, reqSmsSos = false, reqAnswer = false, reqHangup = false;
static volatile uint32_t hangupGuardUntilMs = 0; // Core 0 keeps killing stray background calls for 15s after cancel/hangup
static const int TRACE_MAX = 24;
struct TraceItem { uint32_t t; char msg[68]; };
static TraceItem traceBuf[TRACE_MAX];
static int traceHead = 0, traceCount = 0;
static void addTrace(const char *fmt, ...) {
  char tmp[68];
  va_list ap; va_start(ap, fmt); vsnprintf(tmp, sizeof(tmp), fmt, ap); va_end(ap);
  portENTER_CRITICAL(&stateMux);
  traceBuf[traceHead].t = millis();
  strlcpy(traceBuf[traceHead].msg, tmp, sizeof(traceBuf[traceHead].msg));
  traceHead = (traceHead + 1) % TRACE_MAX;
  if (traceCount < TRACE_MAX) traceCount++;
  portEXIT_CRITICAL(&stateMux);
  Serial.printf("[TR %lu] %s\n", (unsigned long)millis(), tmp);
}
static void dumpTrace() {
  Serial.println("=== TRACE DUMP (oldest -> newest) ===");
  int cnt, hd; TraceItem copy[TRACE_MAX];
  portENTER_CRITICAL(&stateMux);
  cnt = traceCount; hd = traceHead;
  for (int i = 0; i < cnt; i++) copy[i] = traceBuf[(hd - cnt + i + TRACE_MAX) % TRACE_MAX];
  portEXIT_CRITICAL(&stateMux);
  for (int i = 0; i < cnt; i++) Serial.printf("  [%lu ms] %s\n", (unsigned long)copy[i].t, copy[i].msg);
  Serial.printf("=== END TRACE (%d items) callState=%d fallDial=%d ===\n", cnt, (int)callState, (int)fallDialActive);
}
static volatile bool reqGsmScan = false, reqGprsSync = false, reqAudioBoost = false, reqClcc = false, reqGsmDump = false;
static volatile bool reqTgFall = false, reqTgCancel = false, reqTgTest = false, reqTgStats = false, reqTgVitAlert = false;
static volatile uint32_t tgLastUpdateId = 0;
static volatile uint32_t tgSentCnt = 0, tgFailCnt = 0;
static volatile uint32_t tgBackoffUntilMs = 0;
static bool tgBootSynced = false;
static String tgStatMsg = "READY";
static String tgLastVia = "SIM TLS1.2";
static char tgFallReasonBuf[32] = "";
static char tgCancelWhoBuf[24] = "";
static char tgVitAlertBuf[48] = "";
// Per-vital spike-filtered alert state (Core 1 writes, Core 0 reads under stateMux)
static uint32_t spBadStartMs = 0, hrBadStartMs = 0, tpBadStartMs = 0;
static uint32_t spAlertCdMs = 0, hrAlertCdMs = 0, tpAlertCdMs = 0;
static uint32_t spTgCdMs = 0, hrTgCdMs = 0, tpTgCdMs = 0;
static volatile uint32_t vitMuteUntilMs = 0;
static volatile uint8_t vitAlertMask = 0; // bit0=SpO2, bit1=HR, bit2=Temp
static char vitAlertMsg[48] = "";
static uint8_t vitPendingMask = 0;
static int vitPendingSec = 0;
static volatile bool reqCancelFall = false, reqTestFall = false, reqBuzzTest = false;
static volatile bool reqCalUpright = false, reqZeroImu = false, reqTempRead = false;
static volatile bool reqGpsProbe = false, reqRescan = false, reqTftReset = false;
static volatile bool reqReboot = false, reqSaveCfg = false;
static volatile int  reqSetPage = -1;
static volatile bool evBuzzAns = false, evBuzzDeny = false, evBuzzErr = false, evBuzzDial = false;
static char evToastTxt[24] = "";
static volatile uint16_t evToastCol = C_CYAN;
static volatile bool evToastFlag = false;
static volatile uint32_t vitAlertLastMs = 0;

// Snapshot shared for Web API (written by Core 1, read by Core 0 under stateMux)
struct TelemetrySnap {
  bool maxOk, finger, spo2Valid, bpmValid, mpuOk, dsOk, gpsOk, gpsFix, gpsLast, riLow;
  float spo2, bpm, tempC, ax, ay, az, aMag, gx, gy, gz, tilt, peakG, hdop;
  double lat, lon, lastLat, lastLon;
  int sats, page, callSt, fallLeft, callSec, lastAgeSec;
  uint32_t gpsBytes, fallCnt, btnCnt;
  uint8_t posture;
  char dsRom[20], lastFall[32], caller[24], callStat[24], lastUtc[12];
};
static TelemetrySnap snap;

// Timers (Core 1)
static uint32_t lastMpuMs = 0, lastUiMs = 0, lastSlowMs = 0, lastLogMs = 0;
static uint32_t lastTftWakeMs = 0, lastHealthMs = 0, lastGpsReopenMs = 0, lastCallAnimMs = 0;
static bool tftRecoverDue = false;
static uint8_t callAnimPhase = 0;
static uint32_t toastUntil = 0;
static String toastMsg = "";
static uint16_t toastCol = C_CYAN;
static bool toastActive = false;

// Dirty-diff display caches (zero flicker!)
static uint32_t prevStatusHash = 0;
static int prevSpo2Disp = -999, prevBpmDisp = -999, prevTempTenths = -999;
static int prevVitalState = -1, prevVitalPosture = -1, prevHeartOn = -1, prevCallSec = -1, prevFallLeft = -1;
static String prevCallStat = "";
static String prevImuHdr = "", prevImuG1 = "", prevImuG2 = "";
static int prevAxLen = -999, prevAyLen = -999, prevAzLen = -999;
static String prevGpsBadge = "", prevGpsSats = "", prevGpsHdop = "", prevGpsLat = "", prevGpsLon = "", prevGpsAlt = "", prevGpsUtc = "", prevGpsLnk = "";
static String prevGsmBadge = "", prevGsmData = "", prevGsmSim = "", prevGsmNet = "", prevGsmPwr = "", prevGsmIp = "", prevGsmCsq = "";
static uint32_t prevSysHash = 0xFFFFFFFF;
static uint32_t lastPageRefreshMs = 0;

// ===================== BUZZER ENGINE (Core 1) =====================
// ===================== BUZZER ENGINE (direct LEDC, Core 1) =====================
// Uses ledcAttach/ledcWriteTone directly to avoid ESP32 3.3.x Tone.cpp queue/detach glitches
struct ToneStep { uint16_t freq; uint16_t durMs; uint16_t gapMs; };
static const uint8_t BUZZ_Q_MAX = 10;
static ToneStep buzzQ[BUZZ_Q_MAX];
static uint8_t buzzHead = 0, buzzTail = 0;
static uint32_t buzzStepEndMs = 0;
static uint32_t buzzToneOffMs = 0;
static bool buzzActive = false;
static bool buzzHwReady = false;

static void buzzHwInit() {
  if (buzzHwReady) return;
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  buzzHwReady = ledcAttach(BUZZER_PIN, 2000, 8);
  if (buzzHwReady) ledcWriteTone(BUZZER_PIN, 0);
}
static void buzzSetFreq(uint16_t freq) {
  buzzHwInit();
  if (!buzzHwReady) {
    digitalWrite(BUZZER_PIN, freq > 0 ? HIGH : LOW);
    return;
  }
  ledcWriteTone(BUZZER_PIN, freq);
}
static void buzzQueueClear() {
  buzzHead = buzzTail = 0;
  buzzActive = false;
  buzzToneOffMs = 0;
  buzzSetFreq(0);
}
static void buzzQueuePush(uint16_t freq, uint16_t durMs, uint16_t gapMs = 0) {
  if (!cfg.buzEn) return;
  uint8_t next = (uint8_t)((buzzTail + 1) % BUZZ_Q_MAX);
  if (next == buzzHead) return;
  buzzQ[buzzTail] = { freq, durMs, gapMs };
  buzzTail = next;
}
// Advance one tone or gap when its timer expires so the loop can keep sampling sensors.
static void buzzTick() {
  uint32_t now = millis();
  if (buzzToneOffMs != 0 && (int32_t)(now - buzzToneOffMs) >= 0) {
    buzzToneOffMs = 0;
    buzzSetFreq(0);
  }
  if (buzzActive && (int32_t)(now - buzzStepEndMs) < 0) return;
  if (buzzHead == buzzTail) {
    if (buzzActive) { buzzActive = false; buzzToneOffMs = 0; buzzSetFreq(0); }
    return;
  }
  ToneStep st = buzzQ[buzzHead];
  buzzHead = (uint8_t)((buzzHead + 1) % BUZZ_Q_MAX);
  if (st.freq > 0 && st.durMs > 0) {
    buzzSetFreq(st.freq);
    buzzToneOffMs = now + st.durMs;
  } else {
    buzzToneOffMs = 0;
    buzzSetFreq(0);
  }
  buzzStepEndMs = now + st.durMs + st.gapMs;
  buzzActive = true;
}
static void buzz(uint16_t freq, uint16_t ms) {
  if (!cfg.buzEn) return;
  buzzQueueClear();
  buzzQueuePush(freq, ms, 0);
  buzzTick();
}
static void buzzBoot() {
  if (!cfg.buzEn) return;
  buzzQueueClear();
  buzzQueuePush(1568, 60, 18); buzzQueuePush(2093, 65, 18); buzzQueuePush(2637, 95, 0);
  buzzTick();
}
static void buzzNav(int p) {
  if (!cfg.buzEn || !cfg.navSnd) return;
  static const uint16_t n[PAGE_COUNT] = { 1319, 1480, 1661, 1760, 1976, 2217 };
  buzzQueueClear(); buzzQueuePush(n[p % PAGE_COUNT], 24, 0); buzzTick();
}
static void buzzStage2() { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(1175, 25, 0); buzzTick(); }
static void buzzAction() { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(1976, 38, 20); buzzQueuePush(2637, 55, 0); buzzTick(); }
static void buzzDial()   { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(1397, 50, 22); buzzQueuePush(1760, 50, 22); buzzQueuePush(2349, 105, 0); buzzTick(); }
static void buzzAnswer() { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(1760, 42, 18); buzzQueuePush(2637, 75, 0); buzzTick(); }
static void buzzDeny()   { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(1047, 65, 22); buzzQueuePush(698, 110, 0); buzzTick(); }
static void buzzError()  { if (!cfg.buzEn) return; buzzQueueClear(); buzzQueuePush(440, 85, 35); buzzQueuePush(349, 120, 0); buzzTick(); }

static void showToast(const char *msg, uint16_t col, uint32_t durMs = 1100) {
  toastMsg = msg; toastCol = col; toastUntil = millis() + durMs; toastActive = true;
}
static void postToastFromCore0(const char *msg, uint16_t col) {
  portENTER_CRITICAL(&stateMux);
  strlcpy(evToastTxt, msg, sizeof(evToastTxt));
  evToastCol = col;
  evToastFlag = true;
  portEXIT_CRITICAL(&stateMux);
}

// ===================== 1-WIRE / DS18B20 (D21, fast direct GPIO) =====================
static const uint32_t OW_MASK = (1UL << DS18B20_PIN);
static inline void owLow()        { GPIO.out_w1tc = OW_MASK; GPIO.enable_w1ts = OW_MASK; }
static inline void owRel()        { GPIO.enable_w1tc = OW_MASK; }
static inline void owStrongHigh() { GPIO.out_w1ts = OW_MASK; GPIO.enable_w1ts = OW_MASK; }
static inline uint8_t owReadPin() { return (GPIO.in & OW_MASK) ? 1 : 0; }

static bool owReset() {
  owRel(); delayMicroseconds(5);
  portENTER_CRITICAL(&owMux);
  owLow(); delayMicroseconds(480);
  owRel(); delayMicroseconds(70);
  bool pres = (owReadPin() == 0);
  portEXIT_CRITICAL(&owMux);
  delayMicroseconds(410);
  return pres;
}
static void owWriteBit(uint8_t b) {
  portENTER_CRITICAL(&owMux);
  owLow();
  if (b) { delayMicroseconds(3);  owRel(); delayMicroseconds(65); }
  else   { delayMicroseconds(62); owRel(); delayMicroseconds(10); }
  portEXIT_CRITICAL(&owMux);
}
static uint8_t owReadBit() {
  portENTER_CRITICAL(&owMux);
  owLow(); delayMicroseconds(2);
  owRel(); delayMicroseconds(dsReadWaitUs);
  uint8_t r = owReadPin();
  portEXIT_CRITICAL(&owMux);
  delayMicroseconds(55);
  return r;
}
static void owWriteByte(uint8_t v) { for (int i = 0; i < 8; i++) { owWriteBit(v & 1); v >>= 1; } }
static uint8_t owReadByte() { uint8_t v = 0; for (int i = 0; i < 8; i++) v |= (owReadBit() << i); return v; }
static uint8_t owCrc8(const uint8_t *d, uint8_t n) {
  uint8_t crc = 0;
  for (uint8_t i = 0; i < n; i++) {
    uint8_t b = d[i];
    for (uint8_t j = 0; j < 8; j++) {
      uint8_t m = (crc ^ b) & 1; crc >>= 1; if (m) crc ^= 0x8C; b >>= 1;
    }
  }
  return crc;
}
// Start the temperature measurement now. The loop reads it after 760 ms.
static void dsStartConv() {
  if (!owReset()) { if (++dsFailStreak >= 3) dsOk = false; return; }
  owWriteByte(0xCC); owWriteByte(0x44);
  if (dsParasite) owStrongHigh();
  dsConverting = true; dsConvStart = millis();
}
// Check the sensor's checksum before decoding the signed value in units of 1/16 C.
// A rejected sample leaves the previous temperature unchanged.
static bool dsReadTemp() {
  if (dsParasite) { owRel(); delayMicroseconds(10); }
  if (!owReset()) { if (++dsFailStreak >= 3) dsOk = false; return false; }
  owWriteByte(0xCC); owWriteByte(0xBE);
  uint8_t sp[9]; for (int i = 0; i < 9; i++) sp[i] = owReadByte();
  uint8_t crc = owCrc8(sp, 8);
  bool ok = (crc == sp[8]) && !(sp[0] == 0xFF && sp[1] == 0xFF && sp[8] == 0xFF)
                           && !(sp[0] == 0x00 && sp[1] == 0x00 && sp[8] == 0x00);
  if (!ok) {
    if (++dsFailStreak >= 5 && isnan(dsTempC)) dsOk = false;
    return false;
  }
  float t = ((int16_t)((sp[1] << 8) | sp[0])) / 16.0f;
  if (!dsLoggedFirst && sp[0] == 0x50 && sp[1] == 0x05) return false;
  if (t > -55.0f && t < 125.0f) {
    dsTempC = t; dsFailStreak = 0;
    if (!dsLoggedFirst) {
      dsLoggedFirst = true;
      Serial.printf("[DS18B20] FIRST TEMP=%.2f C\n", t);
    }
    return true;
  }
  return false;
}
static bool owProbeReadRom(uint8_t rom[8], uint8_t w) {
  dsReadWaitUs = w;
  if (!owReset()) return false;
  owWriteByte(0x33);
  for (int i = 0; i < 8; i++) rom[i] = owReadByte();
  bool same = true; for (int i = 1; i < 8; i++) if (rom[i] != rom[0]) same = false;
  if (same && (rom[0] == 0xFF || rom[0] == 0x00)) return false;
  return (owCrc8(rom, 7) == rom[7]) && (rom[0] == 0x28 || rom[0] == 0x10 || rom[0] == 0x22);
}
static void initDS18B20(bool verbose = true) {
  pinMode(DS18B20_PIN, INPUT); delayMicroseconds(80);
  GPIO.out_w1tc = OW_MASK; GPIO.enable_w1ts = OW_MASK; delayMicroseconds(25);
  GPIO.enable_w1tc = OW_MASK; delayMicroseconds(50);
  dsHasExtPull = (owReadPin() == 1);

  pinMode(DS18B20_PIN, INPUT_PULLUP);
  GPIO.out_w1tc = OW_MASK; GPIO.enable_w1tc = OW_MASK; delayMicroseconds(180);
  int idlePu = owReadPin();

  portENTER_CRITICAL(&owMux);
  owLow(); delayMicroseconds(30); owRel();
  uint32_t t0 = micros(), riseUs = 0;
  while (owReadPin() == 0 && (riseUs = micros() - t0) < 200) {}
  portEXIT_CRITICAL(&owMux);
  delayMicroseconds(180);

  uint8_t rom[8] = {0};
  const uint8_t waits[] = { 10, 12, 8, 14 };
  bool romOk = false;
  for (uint8_t i = 0; i < sizeof(waits); i++) {
    if (owProbeReadRom(rom, waits[i])) { romOk = true; break; }
  }
  dsFam = rom[0];
  bool spOk = false;
  uint8_t sp[9] = {0};
  if (!romOk && idlePu == 1) {
    dsReadWaitUs = (riseUs > 6) ? 12 : 10;
    if (owReset()) {
      owWriteByte(0xCC); owWriteByte(0xBE);
      for (int i = 0; i < 9; i++) sp[i] = owReadByte();
      spOk = (owCrc8(sp, 8) == sp[8]) && !(sp[0] == 0xFF && sp[1] == 0xFF)
                                      && !(sp[0] == 0x00 && sp[1] == 0x00);
    }
  }
  dsParasite = false;
  if (romOk || spOk) {
    if (owReset()) { owWriteByte(0xCC); owWriteByte(0xB4); dsParasite = (owReadBit() == 0); }
    snprintf(dsRomStr, sizeof(dsRomStr), "%02X%02X%02X%02X%02X%02X%02X%02X",
             rom[0], rom[1], rom[2], rom[3], rom[4], rom[5], rom[6], rom[7]);
    dsOk = true; dsFailStreak = 0; dsStartConv();
    if (verbose) Serial.printf("[DS18B20] OK rom=%s extPU=%d rise=%luus\n", dsRomStr, dsHasExtPull, (unsigned long)riseUs);
  } else {
    dsOk = false; dsConverting = false;
    if (dsFailStreak >= 4) dsTempC = NAN;
    if (verbose) Serial.println("[DS18B20] Not found on D21");
  }
}

// ===================== I2C + AUTO RECOVERY =====================
// Try to free the shared I2C bus before retrying the pulse or motion sensor.
static void i2cBusRecover() {
  Wire.end();
  pinMode(PIN_I2C_SDA, INPUT_PULLUP);
  pinMode(PIN_I2C_SCL, OUTPUT);
  for (int i = 0; i < 9; i++) {
    digitalWrite(PIN_I2C_SCL, HIGH); delayMicroseconds(6);
    digitalWrite(PIN_I2C_SCL, LOW);  delayMicroseconds(6);
  }
  pinMode(PIN_I2C_SDA, OUTPUT);
  digitalWrite(PIN_I2C_SDA, LOW);  delayMicroseconds(6);
  digitalWrite(PIN_I2C_SCL, HIGH); delayMicroseconds(6);
  digitalWrite(PIN_I2C_SDA, HIGH); delayMicroseconds(6);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setClock(100000);
  Wire.setTimeOut(25);
  i2cRecCnt++;
  tftRecoverDue = true;
  addEvent(1, "I2C bus auto-recovered");
}
static bool i2cPing(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }
static bool i2cWrite(uint8_t a, uint8_t r, uint8_t v) {
  Wire.beginTransmission(a); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0;
}
static bool i2cRead(uint8_t a, uint8_t r, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(a); Wire.write(r);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(a, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

// ===================== MAX30102 (100 Hz effective oversampled, anti-ramp SpO2 + median HR) =====================
static void resetSpo2() {
  dcRed = dcIR = acFiltIR = acLp1 = acLp2 = acSqRed = acSqIR = 0;
  prevRaw2 = prevRaw1 = 0; lastBeatFrac = 0.0f; maxBumpSkip = 0;
  spo2Win = 0; spo2Valid = bpmValid = false;
  spo2Val = bpmVal = 0; bpmIdx = bpmCnt = 0;
  ibiCnt = ibiIdx = 0; ibiJitterMs = 0.0f; hrRegular = true;
  ppgEnvMin = -250.0f; ppgEnvMax = 250.0f; ppgDecim = 0;
  spHistCnt = spHistIdx = 0; spHasPend = hrHasPend = false;
  maxSettleLeft = 110; maxWarmCnt = 0; // ignore first ~1.1s finger press transient!
  maxSampleIdx = 0; lastBeatIdx = 0; candBeatIdx = 0; candBeatVal = 0; fallStreak = 0;
  lastBeatMs = 0; prevAc = 0; rising = false; inPeak = false;
  acPeak = 200.0f; acFloor = -100.0f;
}
static bool initMAX30102() {
  if (!i2cPing(MAX_ADDR) || !i2cRead(MAX_ADDR, 0xFF, &maxPartId, 1)) return false;
  i2cWrite(MAX_ADDR, 0x09, 0x40); delay(20);
  i2cWrite(MAX_ADDR, 0x04, 0x00); i2cWrite(MAX_ADDR, 0x05, 0x00); i2cWrite(MAX_ADDR, 0x06, 0x00);
  i2cWrite(MAX_ADDR, 0x08, 0x30); // SMP_AVE=2 + FIFO_ROLLOVER_EN (halves optical noise!)
  i2cWrite(MAX_ADDR, 0x09, 0x03); // SpO2 mode (Red + IR)
  i2cWrite(MAX_ADDR, 0x0A, 0x4B); // 8192nA range (no clipping), 200sps/2=100Hz output, 411us PW
  i2cWrite(MAX_ADDR, 0x0C, 0x30); // Red LED ~9.6 mA (stronger clean pulsatile AC)
  i2cWrite(MAX_ADDR, 0x0D, 0x30); // IR  LED ~9.6 mA
  resetSpo2();
  Serial.printf("[MAX30102] OK @0x57 PART_ID=0x%02X (2x-avg 100Hz)\n", maxPartId);
  return true;
}
static float median3f(float a, float b, float c) {
  if (a > b) { float t = a; a = b; b = t; }
  if (b > c) { float t = b; b = c; c = t; }
  if (a > b) { float t = a; a = b; b = t; }
  return b;
}
// One red/infrared sample pair feeds three outputs: the pulse trace, heart rate
// from the time between peaks, and an SpO2 estimate from both light channels.
static void processMax(uint32_t red, uint32_t ir) {
  if (ir < FINGER_THRESH) {
    if (fingerOn) { fingerOn = false; resetSpo2(); }
    waveLatest = 0; waveDirty = true;
    if (++ppgDecim >= 2) {
      ppgDecim = 0;
      portENTER_CRITICAL(&stateMux);
      ppgRing[ppgHead] = 180;
      ppgBeat[ppgHead] = 0;
      ppgHead = (ppgHead + 1) % PPG_N;
      ppgSeq++;
      portEXIT_CRITICAL(&stateMux);
    }
    return;
  }
  if (!fingerOn) { fingerOn = true; resetSpo2(); dcRed = red; dcIR = ir; return; }

  maxSampleIdx++;
  // Fast DC settle during first 0.3s, then gentle alpha=0.025 (preserves 40-180 BPM pulse waves!)
  double alpha = (maxWarmCnt < 30) ? 0.22 : 0.025;
  if (maxWarmCnt < 60) maxWarmCnt++;
  double prevDcIR = dcIR;
  dcRed = (1.0 - alpha) * dcRed + alpha * (double)red;
  dcIR  = (1.0 - alpha) * dcIR  + alpha * (double)ir;

  // Reject sudden finger press/shift transients before computing AC/SpO2/HR
  double dcJump = fabs(dcIR - prevDcIR);
  bool motionSpike = (maxWarmCnt >= 30) && (dcJump > prevDcIR * 0.015);
  if (maxWarmCnt >= 30 && dcJump > prevDcIR * 0.025) maxBumpSkip = 12; // pause HR peak detector 120ms on hard bump
  double acR = (double)red - dcRed, acI = (double)ir - dcIR;

  // 2-stage cascaded low-pass (0.4-3.8 Hz effective bandpass @ 100 Hz):
  // Cuts 50/60 Hz ambient flicker & ADC jitter while preserving crisp systolic upstroke + dicrotic notch!
  acLp1 += 0.28 * ((-acI) - acLp1);
  acLp2 += 0.28 * (acLp1 - acLp2);
  acFiltIR = acLp2;
  float cur = (float)acFiltIR;
  waveLatest = cur; waveDirty = true;

  // Push 50 Hz normalized clinical waveform sample (0..1000) to ring buffer
  if (++ppgDecim >= 2) {
    ppgDecim = 0;
    ppgEnvMin = min(ppgEnvMin * 0.990f, cur);
    ppgEnvMax = max(ppgEnvMax * 0.990f, cur);
    float spn = ppgEnvMax - ppgEnvMin;
    if (spn < 180.0f) { float mid = 0.5f * (ppgEnvMax + ppgEnvMin); ppgEnvMin = mid - 90.0f; ppgEnvMax = mid + 90.0f; spn = 180.0f; }
    int16_t norm = (int16_t)constrain((int)(((cur - ppgEnvMin) / spn) * 840.0f) + 80, 0, 1000);
    portENTER_CRITICAL(&stateMux);
    ppgRing[ppgHead] = norm;
    ppgBeat[ppgHead] = webBeatPending ? 1 : 0;
    webBeatPending = false;
    ppgHead = (ppgHead + 1) % PPG_N;
    ppgSeq++;
    portEXIT_CRITICAL(&stateMux);
  }

  // Only SpO2 waits for full finger-settle warm-up; HR runs almost immediately (~0.2s)!
  bool spo2Ready = (maxSettleLeft == 0);
  if (maxSettleLeft > 0) maxSettleLeft--;

  // ---- SpO2: clean gated window + median-of-3 + agree-before-lock (zero low ramp-up!) ----
  if (spo2Ready && !motionSpike && dcIR > 1000.0 && fabs(acI) < dcIR * 0.05) {
    acSqRed += acR * acR;
    acSqIR  += acI * acI;
    if (++spo2Win >= 100) { // ~1.0 s window @ 100 Hz
      double rmsR = sqrt(acSqRed / spo2Win), rmsI = sqrt(acSqIR / spo2Win);
      acSqRed = acSqIR = 0; spo2Win = 0;
      double pi = (dcIR > 1000.0) ? (rmsI / dcIR) : 0.0;
      if (dcRed > 1000.0 && rmsI > 20.0 && pi > 0.0005 && pi < 0.05) {
        // Divide each channel's pulse strength by its baseline, then compare red to infrared.
        double R = (rmsR / dcRed) / pi;
        if (R >= 0.35 && R <= 1.85) {
          float sp = (float)constrain(-45.060 * R * R + 30.354 * R + 94.845, 70.0, 100.0);
          if (!spo2Valid) {
            // Require 2 clean windows agreeing within 4.5% before displaying (never shows bogus 75%!)
            if (!spHasPend) { spPending = sp; spHasPend = true; }
            else if (fabsf(sp - spPending) <= 4.5f) {
              float seed = 0.5f * (sp + spPending);
              spo2Val = seed; spo2Valid = true; spHasPend = false;
              spHist[0] = spPending; spHist[1] = sp; spHist[2] = seed;
              spHistCnt = 3; spHistIdx = 0;
            } else {
              spPending = sp; // transient still settling — wait one more clean window
            }
          } else {
            // Once locked, guard against single-window motion glitches (>5% jump needs confirmation)
            if (fabsf(sp - spo2Val) > 5.0f && !spHasPend) {
              spPending = sp; spHasPend = true;
            } else {
              spHasPend = false;
              spHist[spHistIdx] = sp; spHistIdx = (spHistIdx + 1) % 3; if (spHistCnt < 3) spHistCnt++;
              float med = (spHistCnt == 3) ? median3f(spHist[0], spHist[1], spHist[2]) : sp;
              spo2Val = 0.55f * spo2Val + 0.45f * med;
            }
          }
        }
      }
    }
  } else if (spo2Ready && motionSpike) {
    acSqRed = acSqIR = 0; spo2Win = 0; // drop polluted partial window
  }

  // Skip only first 0.25s for HR peak detector & pause briefly on hard finger bumps
  if (maxSampleIdx < 25) { prevRaw2 = prevRaw1; prevRaw1 = cur; prevAc = cur; return; }
  if (maxBumpSkip > 0) {
    maxBumpSkip--;
    inPeak = false;
    prevRaw2 = prevRaw1; prevRaw1 = cur; prevAc = cur;
    return;
  }

  // ---- Heart Rate: parabolic sub-sample timing + dynamic dicrotic refractory + missed-beat guard ----
  float slope = cur - prevAc;
  acPeak  = max(90.0f, max(acPeak * 0.994f, cur));
  acFloor = min(-35.0f, min(acFloor * 0.996f, cur));
  float thresh = max(55.0f, acFloor + 0.40f * (acPeak - acFloor));
  float minRefr = 34.0f;
  if (bpmCnt >= 2 && bpmVal >= 40.0f) {
    // Dynamic refractory = 52% of expected IBI (mathematically blocks dicrotic-notch double-counts!)
    float expSamp = 6000.0f / bpmVal;
    minRefr = constrain(expSamp * 0.52f, 32.0f, 70.0f);
  }

  uint32_t now = millis();
  if (!inPeak) {
    if (cur > thresh && slope > 0.0f) {
      inPeak = true; candBeatVal = cur; candBeatIdx = maxSampleIdx; fallStreak = 0;
    }
  } else {
    if (cur >= candBeatVal) {
      candBeatVal = cur; candBeatIdx = maxSampleIdx; fallStreak = 0;
    } else {
      fallStreak++;
      // Confirm systolic peak only after genuine drop (ignores subtle dicrotic ripples!)
      if (cur < candBeatVal * 0.70f || fallStreak >= 4) {
        inPeak = false;
        // Parabolic sub-sample peak interpolation (5-10x sharper BPM resolution!)
        float subOff = 0.0f;
        if (fallStreak == 1) {
          float denom = (prevRaw2 - 2.0f * prevRaw1 + cur);
          if (fabsf(denom) > 1e-3f) subOff = constrain(0.5f * (prevRaw2 - cur) / denom, -0.5f, 0.5f);
        }
        float curPeakFrac = (float)candBeatIdx + subOff;
        float dtSampF = (lastBeatIdx > 0 && curPeakFrac > lastBeatFrac) ? (curPeakFrac - lastBeatFrac) : 0.0f;

        if (lastBeatIdx == 0) {
          lastBeatIdx = candBeatIdx;
          lastBeatFrac = curPeakFrac;
        } else if (dtSampF >= minRefr && dtSampF <= 165.0f) { // 36..182 BPM valid interval
          float inst = 6000.0f / dtSampF; // exact sub-sample 10ms clock!
          bool accept = true;
          if (bpmCnt == 0) {
            // Strict seed range on very first beat so finger-press artifact never flashes ~100/160 BPM
            if (inst < 42.0f || inst > 145.0f) accept = false;
          } else if (bpmCnt >= 2) {
            float ref = bpmVal;
            float expSamp = 6000.0f / ref;
            // Missed-beat harmonic guard: if ~2x expected IBI, don't cut BPM in half on 1 missed beat!
            if (dtSampF >= expSamp * 1.72f && dtSampF <= expSamp * 2.28f && !hrHasPend) {
              hrPending = inst; hrHasPend = true; accept = false;
            } else if (fabsf(inst - ref) > ref * 0.26f) {
              // Outlier spike: require 2 consecutive agreeing beats before shifting
              if (hrHasPend && fabsf(inst - hrPending) <= hrPending * 0.18f) {
                bpmBuf[0] = hrPending; bpmBuf[1] = inst; bpmCnt = 2; bpmIdx = 2;
                hrHasPend = false;
              } else {
                hrPending = inst; hrHasPend = true; accept = false;
              }
            } else hrHasPend = false;
          }
          if (accept) {
            bpmBuf[bpmIdx] = inst; bpmIdx = (bpmIdx + 1) % 6; if (bpmCnt < 6) bpmCnt++;
            float tmp[6]; for (int i = 0; i < bpmCnt; i++) tmp[i] = bpmBuf[i];
            for (int i = 1; i < bpmCnt; i++) {
              float key = tmp[i]; int j = i - 1;
              while (j >= 0 && tmp[j] > key) { tmp[j + 1] = tmp[j]; j--; }
              tmp[j + 1] = key;
            }
            // With four or more readings, drop the lowest and highest BPM before smoothing.
            if (bpmCnt >= 4) {
              float s = 0; for (int i = 1; i < bpmCnt - 1; i++) s += tmp[i]; // trimmed mean
              bpmVal = 0.35f * bpmVal + 0.65f * (s / (float)(bpmCnt - 2)); // smooth responsive lock
            } else {
              float s = 0; for (int i = 0; i < bpmCnt; i++) s += tmp[i];
              bpmVal = s / (float)bpmCnt;
            }
            if (bpmCnt >= 1) bpmValid = true;
            beatFlashUntil = now + 130;
            uint16_t ibi = (uint16_t)(dtSampF * 10.0f + 0.5f);
            ibiHist[ibiIdx] = ibi; ibiIdx = (ibiIdx + 1) % 8; if (ibiCnt < 8) ibiCnt++;
            if (ibiCnt >= 4) {
              float dSum = 0;
              int prev = (ibiIdx - ibiCnt + 8) % 8;
              for (int k = 1; k < ibiCnt; k++) {
                int ci = (ibiIdx - ibiCnt + k + 8) % 8;
                dSum += fabsf((float)ibiHist[ci] - (float)ibiHist[prev]);
                prev = ci;
              }
              ibiJitterMs = dSum / (float)(ibiCnt - 1);
              hrRegular = (ibiJitterMs < 110.0f);
            } else {
              hrRegular = true;
            }
            // Forward-only beat event flags (NEVER miss a beat spike on TFT or Web Dashboard!)
            portENTER_CRITICAL(&stateMux);
            beatSeq++;
            tftBeatPending = true;
            webBeatPending = true;
            portEXIT_CRITICAL(&stateMux);
          }
          lastBeatIdx = candBeatIdx;
          lastBeatFrac = curPeakFrac;
          lastBeatMs = now;
        } else if (dtSampF > 165.0f) {
          lastBeatIdx = candBeatIdx;
          lastBeatFrac = curPeakFrac;
        }
      }
    }
  }
  if (lastBeatIdx != 0 && (maxSampleIdx - lastBeatIdx) > 360) {
    bpmValid = false; bpmCnt = 0; bpmIdx = 0; lastBeatIdx = 0; lastBeatFrac = 0.0f; hrHasPend = false;
  }
  prevRaw2 = prevRaw1; prevRaw1 = cur; prevAc = cur;
}
// Read queued samples from the sensor so each pair reaches processMax() in order.
static void pollMAX() {
  if (!maxOk) return;
  uint8_t wr = 0, rd = 0;
  if (!i2cRead(MAX_ADDR, 0x04, &wr, 1) || !i2cRead(MAX_ADDR, 0x06, &rd, 1)) {
    if (++maxFailStreak >= 3) { maxFailStreak = 0; maxOk = false; fingerOn = false; resetSpo2(); i2cBusRecover(); }
    return;
  }
  maxFailStreak = 0;
  int avail = ((int)wr - (int)rd) & 0x1F;
  if (avail > 16) avail = 16;
  for (int i = 0; i < avail; i++) {
    uint8_t raw[6];
    if (!i2cRead(MAX_ADDR, 0x07, raw, 6)) {
      if (++maxFailStreak >= 3) { maxFailStreak = 0; maxOk = false; fingerOn = false; resetSpo2(); i2cBusRecover(); }
      return;
    }
    uint32_t red = (((uint32_t)raw[0] << 16) | ((uint32_t)raw[1] << 8) | raw[2]) & 0x03FFFF;
    uint32_t ir  = (((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 8) | raw[5]) & 0x03FFFF;
    processMax(red, ir);
  }
}

// ===================== MPU-6050 (±8g @ 100 Hz) + CHEST-VEST FALL DETECTION =====================
static bool initMPU() {
  const uint8_t cands[2] = { 0x68, 0x69 };
  for (int i = 0; i < 2; i++) {
    uint8_t a = cands[i];
    if (i2cPing(a) && i2cRead(a, 0x75, &mpuWho, 1)) {
      mpuAddr = a;
      i2cWrite(a, 0x6B, 0x01); delay(10); // PLL X-gyro, wake
      i2cWrite(a, 0x19, 0x09); // 100 Hz sample rate
      i2cWrite(a, 0x1A, 0x03); // DLPF 44 Hz
      i2cWrite(a, 0x1B, 0x08); // +-500 dps
      i2cWrite(a, 0x1C, 0x10); // +-8g (4096 LSB/g — never clips fall impact!)
      Serial.printf("[MPU-6050] OK @0x%02X WHO=0x%02X (±8g 100Hz)\n", mpuAddr, mpuWho);
      return true;
    }
  }
  return false;
}

// Start the local alarm and countdown. Telegram can be queued immediately,
// while the voice call waits for the countdown in loop().
static void triggerFallAlert(const char *reason) {
  if (callState != CALL_IDLE) {
    Serial.printf("[FALL] Suppressed (%s), busy callState=%d\n", reason, (int)callState);
    return;
  }
  callState = CALL_FALL_ALERT;
  fallLatched = true;
  layingBedActive = false;
  fallAlertStartMs = millis();
  prevFallLeft = -1;
  fallCount++;
  lastFallStr = String(reason) + " @" + String(millis() / 1000) + "s";
  portENTER_CRITICAL(&stateMux); strlcpy(tgFallReasonBuf, reason, sizeof(tgFallReasonBuf)); portEXIT_CRITICAL(&stateMux);
  if (cfg.tgEn && strlen(cfg.tgToken) > 10 && strlen(cfg.tgChatId) > 2) reqTgFall = true;
  addTrace("FALL_TRIG %s", reason);
  addEvent(2, (String("FALL ALERT: ") + reason).c_str());
  Serial.printf("[FALL] ALARM START (%ds) buzEn=%d testNoCall=%d sos=%s\n",
                cfg.fallAlertSec, cfg.buzEn, cfg.fallTestNoCall, cfg.sos);
  buzz(2500, 180);
  lastRingBeepMs = millis();
  ringPhase = 0;
}

static void cancelFallAlert(const char *who) {
  uint32_t now = millis();
  // Clear pending dial and SMS requests even if the countdown has just expired.
  reqDialSos = false;
  reqSmsSos = false;
  fallPhase = FALL_IDLE;
  tiltOverStartMs = 0;
  fallLatched = false;
  lastFallCooldownMs = now;
  cancelBounceUntilMs = now + 1200UL;
  resetFallHistory(tiltDeg);

  if (callState == CALL_FALL_ALERT) {
    lastFallCancelMs = now;
    hangupGuardUntilMs = now + 15000UL;
    callState = CALL_IDLE;
    fallDialActive = false;
    buzzAction();
    showToast("ALERT CANCELLED", C_GREEN, 1400);
    addTrace("CANCEL_ALERT by=%s", who);
    portENTER_CRITICAL(&stateMux); strlcpy(tgCancelWhoBuf, who, sizeof(tgCancelWhoBuf)); portEXIT_CRITICAL(&stateMux);
    if (cfg.tgEn && strlen(cfg.tgToken) > 10 && strlen(cfg.tgChatId) > 2) reqTgCancel = true;
    addEvent(1, (String("Fall cancelled: ") + who).c_str());
    Serial.printf("[FALL] CANCELLED by %s (cooldown %ds)\n", who, cfg.fallCooldownSec);
  } else if (callState == CALL_OUTGOING && fallDialActive) {
    lastFallCancelMs = now;
    hangupGuardUntilMs = now + 15000UL;
    fallDialActive = false;
    reqHangup = true;
    callState = CALL_IDLE;
    buzzDeny();
    showToast("CALL CANCELLED", C_GREEN, 1400);
    addTrace("ABORT_FALL_DIAL by=%s", who);
    addEvent(1, (String("Fall dial aborted: ") + who).c_str());
    Serial.printf("[FALL] AUTO-DIAL ABORTED by %s\n", who);
  } else if (callState == CALL_OUTGOING || callState == CALL_ACTIVE) {
    // Also catch if call already flipped to CALL_ACTIVE or !fallDialActive right on cancel press!
    hangupGuardUntilMs = now + 15000UL;
    fallDialActive = false;
    reqHangup = true;
    callState = CALL_IDLE;
    buzzDeny();
    showToast("CALL ENDED", C_GREEN, 1400);
    addTrace("CANCEL_ACTIVE by=%s st=%d", who, (int)callState);
    addEvent(1, (String("Call cancelled: ") + who).c_str());
    Serial.printf("[CALL] CANCELLED (active/out) by %s\n", who);
  }
}

// Store the current acceleration direction as zero tilt. Calibrate while still
// and upright because the detector measures future angles relative to this pose.
static void calibrateChestUpright() {
  if (!mpuOk || aMag < 0.5f) { showToast("IMU NOT READY", C_RED); return; }
  portENTER_CRITICAL(&stateMux);
  cfg.refCal = true;
  cfg.refX = ax / aMag; cfg.refY = ay / aMag; cfg.refZ = az / aMag;
  portEXIT_CRITICAL(&stateMux);
  tiltDeg = 0.0f;
  postureCode = 0;
  fallPhase = FALL_IDLE;
  tiltOverStartMs = 0;
  sustTiltArmed = true;
  fallLatched = false;
  layingBedActive = false;
  lastFallCooldownMs = 0;
  lastUprightMs = millis();
  uprightSinceMs = millis();
  resetFallHistory(0.0f);
  reqSaveCfg = true;
  buzzAction();
  showToast("UPRIGHT SAVED!", C_GREEN, 1300);
  addEvent(0, "Chest upright ref saved");
}

// This reset also treats the current rotation as sensor bias, so hold still.
static void instantGyroReset(const char *src) {
  if (!mpuOk) { showToast("IMU OFFLINE", C_RED); buzzError(); return; }
  // Capture fresh gyro bias offset + upright gravity vector instantly
  gxOff += gx; gyOff += gy; gzOff += gz;
  gx = gy = gz = gyroMag = 0.0f;
  gWaveLatest = 0.0f;
  peakGAll = 1.0f;
  peakGyroAll = 0.0f;
  winPeakG = 1.0f;
  winPeakGyro = 0.0f;
  if (aMag >= 0.5f && aMag <= 1.8f) {
    portENTER_CRITICAL(&stateMux);
    cfg.refCal = true;
    cfg.refX = ax / aMag; cfg.refY = ay / aMag; cfg.refZ = az / aMag;
    portEXIT_CRITICAL(&stateMux);
    reqSaveCfg = true;
  }
  tiltDeg = 0.0f;
  postureCode = 0;
  fallPhase = FALL_IDLE;
  tiltOverStartMs = 0;
  sustTiltArmed = true;
  fallLatched = false;
  layingBedActive = false;
  lastFallCooldownMs = 0;
  lastUprightMs = millis();
  uprightSinceMs = millis();
  resetFallHistory(0.0f);
  if (callState == CALL_FALL_ALERT) cancelFallAlert(src);
  buzzAction();
  showToast("GYRO RESET!", C_CYAN, 1100);
  addEvent(0, (String("Gyro reset (") + src + ")").c_str());
  Serial.printf("[IMU] Instant gyro reset (%s) ref=(%.2f,%.2f,%.2f)\n", src, cfg.refX, cfg.refY, cfg.refZ);
}

static void zeroMPU() {
  instantGyroReset("Action");
}

// Fall detection has two routes. Sustained tilt can trigger an alert directly.
// Motion first creates a candidate, then the detector waits to check posture.
// Each call advances the timers without pausing sensor sampling.
static void runFallDetector(uint32_t now) {
  if (!fhReady) resetFallHistory(tiltDeg);
  // Fold latest 100 Hz sample into current 100 ms rolling bin
  if (aMag < fhCurAMin) fhCurAMin = aMag;
  if (aMag > fhCurAMax) fhCurAMax = aMag;
  if (gyroMag > fhCurGPk) fhCurGPk = gyroMag;
  if (tiltDeg < fhCurTMin) fhCurTMin = tiltDeg;
  if (now - fhBinStartMs >= 100) {
    fhAMin[fhIdx] = fhCurAMin; fhAMax[fhIdx] = fhCurAMax;
    fhGPk[fhIdx] = fhCurGPk;   fhTMin[fhIdx] = fhCurTMin;
    fhIdx = (fhIdx + 1) % FHIST_N;
    fhBinStartMs = now;
    fhCurAMin = aMag; fhCurAMax = aMag; fhCurGPk = gyroMag; fhCurTMin = tiltDeg;
  }

  float th = (float)cfg.tiltThreshDeg;
  // Track upright stance:
  // Refresh the last upright time and arm tilt detection using the configured angle.
  if (tiltDeg <= max(22.0f, th - 8.0f)) {
    lastUprightMs = now;
    sustTiltArmed = true;
  }
  // After 600 ms upright, allow another fall once the button guard has expired.
  if (tiltDeg <= max(20.0f, th - 12.0f)) {
    if (uprightSinceMs == 0) uprightSinceMs = now;
    else if (now - uprightSinceMs >= 600UL) {
      if (lastFallCooldownMs != 0 && (int32_t)(now - cancelBounceUntilMs) >= 0) {
        lastFallCooldownMs = 0;
        fallPhase = FALL_IDLE;
        tiltOverStartMs = 0;
        fallFromSlow = false;
        Serial.println("[FALL] Wearer stood upright -> detector RE-ARMED immediately!");
      }
      if (callState == CALL_IDLE) fallLatched = false;
      layingBedActive = false;
    }
  } else {
    uprightSinceMs = 0;
  }

  // Keep tracking motion above, but do not start a new alarm during a call or cooldown.
  if (!cfg.fallEn || callState != CALL_IDLE) { fallPhase = FALL_IDLE; tiltOverStartMs = 0; fallFromSlow = false; return; }
  if (lastFallCooldownMs != 0 && now - lastFallCooldownMs < (uint32_t)cfg.fallCooldownSec * 1000UL) {
    tiltOverStartMs = 0;
    return;
  }

  // Compute rolling 2.5 s human-fall kinematics summary
  float hAMin = fhCurAMin, hAMax = fhCurAMax, hGPk = fhCurGPk, hTMin = fhCurTMin;
  for (int i = 0; i < FHIST_N; i++) {
    if (fhAMin[i] < hAMin) hAMin = fhAMin[i];
    if (fhAMax[i] > hAMax) hAMax = fhAMax[i];
    if (fhGPk[i]  > hGPk)  hGPk  = fhGPk[i];
    if (fhTMin[i] < hTMin) hTMin = fhTMin[i];
  }
  // dA is the acceleration range in g. dropMs measures time since the last
  // upright reading, not the duration of free fall.
  float dA = hAMax - hAMin;
  uint32_t dropMs = now - lastUprightMs;

  // Optional tilt-only route. Start timing above the threshold. A 3-degree
  // reset margin keeps small fluctuations from repeatedly restarting the timer.
  if (cfg.sustTiltEn && sustTiltArmed) {
    if (tiltDeg > th) {
      if (tiltOverStartMs == 0) {
        tiltOverStartMs = now;
        Serial.printf("[FALL] Chest >%ddeg timer started (tilt=%.0f |G|=%.0f)\n",
                      cfg.tiltThreshDeg, tiltDeg, gyroMag);
      } else if (now - tiltOverStartMs >= (uint32_t)(cfg.sustTiltSec * 1000.0f)) {
        tiltOverStartMs = 0; fallPhase = FALL_IDLE; fallFromSlow = false;
        char why[24];
        snprintf(why, sizeof(why), "TILT %ddeg", (int)tiltDeg);
        Serial.printf("[FALL] Slow tilt-only -> TRIGGER! tilt=%.0f (>%d for %.1fs)\n",
                      tiltDeg, cfg.tiltThreshDeg, cfg.sustTiltSec);
        resetFallHistory(tiltDeg);
        triggerFallAlert(why);
        return;
      }
    } else if (tiltOverStartMs != 0 && tiltDeg <= th - 3.0f) {
      Serial.printf("[FALL] Back upright (tilt=%.0f), tilt timer reset\n", tiltDeg);
      tiltOverStartMs = 0;
    }
  } else {
    tiltOverStartMs = 0;
  }

  // Motion route. A low-g dip needs a second clue. A strong impact or a rapid
  // tumble with elevated acceleration can go straight to the posture check.
  if (fallPhase == FALL_IDLE) {
    if (aMag < cfg.ffThreshG) {
      fallPhase = FALL_FF_SEEN;
      fallFfMs = now;
      fallPeakGyro = gyroMag;
      fallFromSlow = false;
      Serial.printf("[FALL] Soft FF dip: |A|=%.2fg (<%.2fg)\n", aMag, cfg.ffThreshG);
    } else if (aMag > cfg.impactThreshG + 0.35f) {
      fallPhase = FALL_WAIT_POSTURE;
      fallImpactMs = now;
      fallImpactG = aMag;
      fallPeakGyro = gyroMag;
      fallDeltaA = dA;
      fallFromSlow = false;
      Serial.printf("[FALL] Chest impact: |A|=%.2fg (tilt=%.0f)\n", aMag, tiltDeg);
    } else if (gyroMag > 175.0f && aMag > 1.45f) {
      fallPhase = FALL_WAIT_POSTURE;
      fallImpactMs = now;
      fallImpactG = aMag;
      fallPeakGyro = gyroMag;
      fallDeltaA = dA;
      fallFromSlow = false;
      Serial.printf("[FALL] Gyro tumble: |G|=%.0f deg/s |A|=%.2fg (tilt=%.0f)\n", gyroMag, aMag, tiltDeg);
    } else if (cfg.humanSlowEn && sustTiltArmed && tiltDeg > th) {
      // For a slower collapse, look for a recent upright pose plus a lurch,
      // a bracing impact or a brief drop in acceleration accompanied by rotation.
      bool wasUpright = (hTMin <= max(20.0f, th - 18.0f));
      bool notSlowRecline = (dropMs <= 2200UL);
      float gTh = cfg.slowGyroDps;
      bool cueLurch  = (hGPk >= gTh && dA >= 0.65f);
      bool cueBrace  = (hGPk >= max(65.0f, gTh * 0.83f) && hAMax >= 1.55f);
      bool cueUnload = (hAMin <= 0.72f && hGPk >= max(65.0f, gTh * 0.80f));
      if (wasUpright && notSlowRecline && (cueLurch || cueBrace || cueUnload)) {
        fallPhase = FALL_WAIT_POSTURE;
        fallImpactMs = now;
        fallImpactG = hAMax;
        fallPeakGyro = hGPk;
        fallDeltaA = dA;
        fallFromSlow = true;
        layingBedActive = false;
        Serial.printf("[FALL] Human slow cue (%s): dA=%.2fg min=%.2fg max=%.2fg gPk=%.0f drop=%lums tilt=%.0f\n",
                      cueLurch ? "LURCH" : (cueBrace ? "BRACE" : "UNLOAD"),
                      dA, hAMin, hAMax, hGPk, (unsigned long)dropMs, tiltDeg);
      } else if (!layingBedActive && !fallLatched) {
        // Without enough motion evidence, show the bed label. This is a posture
        // estimate only. The independent tilt-only timer can still raise an alert.
        layingBedActive = true;
        addEvent(0, "Laying down / bed (sleep)");
        showToast("LAYING BED", C_BLUE, 1200);
        Serial.printf("[POSTURE] Laying down / bed detected (sleep, NO alarm) tilt=%.0f gPk=%.0f dA=%.2fg drop=%lums\n",
                      tiltDeg, hGPk, dA, (unsigned long)dropMs);
      }
    } else if (!cfg.humanSlowEn && tiltDeg > th && !layingBedActive && !fallLatched) {
      layingBedActive = true;
      Serial.printf("[POSTURE] Laying down / bed detected (tilt=%.0f, NO alarm)\n", tiltDeg);
    }
  } else if (fallPhase == FALL_FF_SEEN) {
    // After a low-g dip, look for impact or rotation. Discard an unconfirmed dip after 1.5 s.
    if (gyroMag > fallPeakGyro) fallPeakGyro = gyroMag;
    if (aMag > cfg.impactThreshG || gyroMag > 120.0f) {
      fallPhase = FALL_WAIT_POSTURE;
      fallImpactMs = now;
      fallImpactG = aMag;
      fallDeltaA = dA;
      fallFromSlow = false;
      Serial.printf("[FALL] Bump/rot after FF: |A|=%.2fg |G|=%.0f (tilt=%.0f)\n", aMag, gyroMag, tiltDeg);
    } else if (now - fallFfMs > 1500) {
      fallPhase = FALL_IDLE;
    }
  } else if (fallPhase == FALL_WAIT_POSTURE) {
    if (gyroMag > fallPeakGyro) fallPeakGyro = gyroMag;
    if (dA > fallDeltaA) fallDeltaA = dA;
    uint32_t settleMs = 1300UL; // 1.3s settle rejects quick bends, reach-downs & sudden turns!
    if (now - fallImpactMs >= settleMs) {
      // Check tilt once after settling. If fallTiltReq is off, motion alone is enough.
      bool overTilt = (tiltDeg > th);
      bool trigger = cfg.fallTiltReq ? overTilt : true;
      Serial.printf("[FALL] Confirm (%s): pk=%.2fg g=%.0f dA=%.2fg tilt=%.0f (>%d:%d) -> %s\n",
                    fallFromSlow ? "SLOW" : "FAST", fallImpactG, fallPeakGyro, fallDeltaA,
                    tiltDeg, cfg.tiltThreshDeg, overTilt,
                    trigger ? "TRIGGER!" : "ignored (upright)");
      fallPhase = FALL_IDLE;
      bool wasSlow = fallFromSlow;
      fallFromSlow = false;
      if (trigger) {
        tiltOverStartMs = 0;
        char why[24];
        if (wasSlow) snprintf(why, sizeof(why), "SLOW %ddeg", (int)tiltDeg);
        else snprintf(why, sizeof(why), "%.1fg/%ddeg", fallImpactG, (int)tiltDeg);
        resetFallHistory(tiltDeg);
        triggerFallAlert(why);
      }
    }
  }
}

static void pollMPU() {
  if (!mpuOk) return;
  uint8_t raw[14];
  if (!i2cRead(mpuAddr, 0x3B, raw, 14)) {
    if (++mpuFailStreak >= 3) { mpuFailStreak = 0; mpuOk = false; i2cBusRecover(); }
    return;
  }
  mpuFailStreak = 0;
  // Combine the three axes into one acceleration magnitude in g.
  // At rest, gravity usually gives about 1 g regardless of mounting direction.
  ax = ((int16_t)((raw[0] << 8) | raw[1])) / 4096.0f;
  ay = ((int16_t)((raw[2] << 8) | raw[3])) / 4096.0f;
  az = ((int16_t)((raw[4] << 8) | raw[5])) / 4096.0f;
  aMag = sqrtf(ax * ax + ay * ay + az * az);
  if (aMag > winPeakG) winPeakG = aMag;
  if (aMag > peakGAll) peakGAll = aMag;
  mpuTemp = ((int16_t)((raw[6] << 8) | raw[7])) / 340.0f + 36.53f;
  // Convert raw gyro counts to degrees per second and subtract the zero offsets.
  gx = ((int16_t)((raw[8] << 8) | raw[9])) / 65.5f - gxOff;
  gy = ((int16_t)((raw[10] << 8) | raw[11])) / 65.5f - gyOff;
  gz = ((int16_t)((raw[12] << 8) | raw[13])) / 65.5f - gzOff;
  gyroMag = sqrtf(gx * gx + gy * gy + gz * gz);
  if (gyroMag > gWaveLatest) gWaveLatest = gyroMag;
  if (gyroMag > winPeakGyro) winPeakGyro = gyroMag;
  if (gyroMag > peakGyroAll) peakGyroAll = gyroMag;
  gWaveDirty = true;

  // Compute chest tilt angle vs calibrated upright reference vector
  if (aMag > 0.3f) {
    float rx = cfg.refX, ry = cfg.refY, rz = cfg.refZ;
    if (!cfg.refCal) {
      rx = 0.0f; ry = 1.0f; rz = 0.0f;
    }
    // The normalized dot product gives the cosine of the angle from upright.
    // Clamp rounding errors before acos, then blend 20% of the new angle into the estimate.
    float dot = constrain((ax * rx + ay * ry + az * rz) / aMag, -1.0f, 1.0f);
    float instTilt = acosf(dot) * 57.29578f;
    if (!tiltInitialized) { tiltDeg = instTilt; tiltInitialized = true; }
    else tiltDeg = 0.80f * tiltDeg + 0.20f * instTilt;
  }
  runFallDetector(millis());
  // Semantic posture state for TFT + Web Dashboard:
  // 0 = upright, 1 = leaning, 2 = over the tilt threshold, 3 = possible or latched fall.
  // Code 3 includes the settling period, so it does not mean a call was placed.
  if (fallLatched || fallPhase == FALL_WAIT_POSTURE || callState == CALL_FALL_ALERT || (callState == CALL_OUTGOING && fallDialActive)) {
    postureCode = 3;
  } else if (tiltDeg > (float)cfg.tiltThreshDeg) {
    postureCode = 2;
  } else if (tiltDeg >= 25.0f) {
    postureCode = 1;
  } else {
    postureCode = 0;
  }
}

static void checkI2cHealth() {
  bool glitched = false;
  if (maxOk) {
    uint8_t mode = 0;
    if (!i2cRead(MAX_ADDR, 0x09, &mode, 1) || (mode & 0x03) == 0) {
      maxOk = initMAX30102(); glitched = true;
    }
  } else if (i2cPing(MAX_ADDR)) { maxOk = initMAX30102(); glitched = true; }
  if (mpuOk) {
    uint8_t pwr = 0x40;
    if (!i2cRead(mpuAddr, 0x6B, &pwr, 1) || (pwr & 0x40)) {
      mpuOk = initMPU(); glitched = true;
    }
  } else if (i2cPing(0x68) || i2cPing(0x69)) { mpuOk = initMPU(); glitched = true; }
  if (glitched) tftRecoverDue = true;
}

// ===================== GPS u-blox UBX BINARY (UART1, Core 1) =====================
static inline uint16_t ubxU16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static inline uint32_t ubxU32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline int32_t ubxI32(const uint8_t *p) { return (int32_t)ubxU32(p); }

static void ubxSendPacket(uint8_t cls, uint8_t id, const uint8_t *pay, uint16_t len) {
  uint8_t ckA = 0, ckB = 0;
  auto feed = [&](uint8_t b) { ckA += b; ckB += ckA; };
  gpsSerial.write(0xB5);
  gpsSerial.write(0x62);
  gpsSerial.write(cls); feed(cls);
  gpsSerial.write(id);  feed(id);
  uint8_t lo = len & 0xFF, hi = (len >> 8) & 0xFF;
  gpsSerial.write(lo);  feed(lo);
  gpsSerial.write(hi);  feed(hi);
  for (uint16_t i = 0; i < len; i++) { gpsSerial.write(pay[i]); feed(pay[i]); }
  gpsSerial.write(ckA);
  gpsSerial.write(ckB);
}

static void ubxCfgMsgUart1(uint8_t msgCls, uint8_t msgId, uint8_t rate) {
  // 8-byte UBX-CFG-MSG: [cls, id, I2C, UART1, UART2, USB, SPI, reserved]
  const uint8_t pay[8] = { msgCls, msgId, 0, rate, 0, 0, 0, 0 };
  ubxSendPacket(0x06, 0x01, pay, 8);
  delay(12);
}

static void ubxConfigureNeo() {
  // Turn OFF NMEA sentences on UART1 so only compact UBX binary flows
  const uint8_t nmeaIds[] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05 }; // GGA,GLL,GSA,GSV,RMC,VTG
  for (uint8_t i = 0; i < sizeof(nmeaIds); i++) ubxCfgMsgUart1(0xF0, nmeaIds[i], 0);
  // Enable UBX NAV packets (NEO-6M uses POSLLH/SOL/VELNED/TIMEUTC; NEO-7M/8M also sends PVT)
  ubxCfgMsgUart1(0x01, 0x02, 1); // NAV-POSLLH
  ubxCfgMsgUart1(0x01, 0x06, 1); // NAV-SOL
  ubxCfgMsgUart1(0x01, 0x12, 1); // NAV-VELNED
  ubxCfgMsgUart1(0x01, 0x21, 1); // NAV-TIMEUTC
  ubxCfgMsgUart1(0x01, 0x07, 1); // NAV-PVT (if u-blox 7/8)
  // 1 Hz measurement rate (UTC time ref)
  const uint8_t ratePay[6] = { 0xE8, 0x03, 0x01, 0x00, 0x01, 0x00 };
  ubxSendPacket(0x06, 0x08, ratePay, 6);
  ubxLastCfgMs = millis();
  Serial.printf("[UBX] Configured UART1 (RX=%d TX=%d @%lu): NMEA OFF, UBX NAV ON\n",
                gpsRxAct, gpsTxAct, (unsigned long)gpsBaud);
}

static void ubxHandleFrame(uint8_t cls, uint8_t id, const uint8_t *p, uint16_t len) {
  uint32_t now = millis();
  if (cls == 0x05 && id == 0x01) { ubxAckCnt++; return; } // ACK-ACK
  if (cls == 0x05 && id == 0x00) { ubxNakCnt++; return; } // ACK-NAK
  if (cls != 0x01) return;

  ubxFrames++;
  ubxLastFrameMs = now;
  ubxActive = true;
  gpsOk = true;
  gpsNote = "UBX LIVE";

  if (id == 0x02 && len >= 28) { // UBX-NAV-POSLLH
    ubxLon  = ubxI32(p + 4)  * 1e-7;
    ubxLat  = ubxI32(p + 8)  * 1e-7;
    ubxAltM = ubxI32(p + 16) * 0.001f; // hMSL mm -> m
    ubxHaccM = ubxU32(p + 20) * 0.001f;
  } else if (id == 0x06 && len >= 52) { // UBX-NAV-SOL
    ubxFixType = p[10];
    ubxFixOk   = ((p[11] & 0x01) != 0) && (ubxFixType >= 2);
    ubxPdop100 = ubxU16(p + 44);
    ubxNumSV   = p[47];
  } else if (id == 0x12 && len >= 36) { // UBX-NAV-VELNED
    ubxSpeedKph = ubxU32(p + 20) * 0.036f; // cm/s -> km/h
  } else if (id == 0x21 && len >= 20) { // UBX-NAV-TIMEUTC
    ubxHour = p[16]; ubxMin = p[17]; ubxSec = p[18];
    ubxTimeValid = ((p[19] & 0x04) != 0);
  } else if (id == 0x07 && len >= 92) { // UBX-NAV-PVT (u-blox 7/8 bonus)
    ubxHour = p[8]; ubxMin = p[9]; ubxSec = p[10];
    ubxTimeValid = ((p[11] & 0x02) != 0);
    ubxFixType   = p[20];
    ubxFixOk     = ((p[21] & 0x01) != 0) && (ubxFixType >= 2);
    ubxNumSV     = p[23];
    ubxLon       = ubxI32(p + 24) * 1e-7;
    ubxLat       = ubxI32(p + 28) * 1e-7;
    ubxAltM      = ubxI32(p + 36) * 0.001f;
    ubxHaccM     = ubxU32(p + 40) * 0.001f;
    ubxSpeedKph  = ubxI32(p + 60) * 0.0036f; // mm/s -> km/h
    ubxPdop100   = ubxU16(p + 76);
  }
}

static void gpsFeedByte(uint8_t b) {
  // Always advance UBX state machine
  switch (ubxState) {
    case 0: if (b == 0xB5) ubxState = 1; break;
    case 1: if (b == 0x62) { ubxState = 2; ubxCkA = ubxCkB = 0; }
            else ubxState = (b == 0xB5) ? 1 : 0;
            break;
    case 2: ubxCls = b; ubxCkA += b; ubxCkB += ubxCkA; ubxState = 3; break;
    case 3: ubxId  = b; ubxCkA += b; ubxCkB += ubxCkA; ubxState = 4; break;
    case 4: ubxLen = b; ubxCkA += b; ubxCkB += ubxCkA; ubxState = 5; break;
    case 5:
      ubxLen |= ((uint16_t)b << 8);
      ubxCkA += b; ubxCkB += ubxCkA;
      if (ubxLen > sizeof(ubxPay)) ubxState = 0;
      else if (ubxLen == 0) ubxState = 7;
      else { ubxIdx = 0; ubxState = 6; }
      break;
    case 6:
      ubxPay[ubxIdx++] = b;
      ubxCkA += b; ubxCkB += ubxCkA;
      if (ubxIdx >= ubxLen) ubxState = 7;
      break;
    case 7: ubxRxCkA = b; ubxState = 8; break;
    case 8:
      if (ubxRxCkA == ubxCkA && b == ubxCkB) ubxHandleFrame(ubxCls, ubxId, ubxPay, ubxLen);
      else ubxBadCrc++;
      ubxState = 0;
      break;
  }
  // NMEA fallback only if UBX binary stream isn't active yet
  if (!ubxActive) gps.encode((char)b);
}

// Require a recent fix for live coordinates. Keep the last known position separately.
static bool gpsHasFix() {
  if (ubxActive) return ubxFixOk && (millis() - ubxLastFrameMs < 5000);
  return gps.location.isValid() && gps.location.age() < 5000;
}
static void gpsRecordLastIfLive() {
  if (!gpsHasFix()) return;
  double lt = ubxActive ? ubxLat : gps.location.lat();
  double ln = ubxActive ? ubxLon : gps.location.lng();
  if (fabs(lt) < 0.001 && fabs(ln) < 0.001) return;
  float dop = ubxActive ? (ubxPdop100 * 0.01f) : (gps.hdop.isValid() ? (float)gps.hdop.hdop() : 99.0f);
  int sv = ubxActive ? (int)ubxNumSV : (gps.satellites.isValid() ? (int)gps.satellites.value() : 0);
  uint32_t now = millis();
  double moved = fabs(lt - lastFixLat) + fabs(ln - lastFixLon);
  lastFixValid = true;
  lastFixFromBoot = true;
  lastFixLat = lt;
  lastFixLon = ln;
  lastFixAltM = ubxActive ? ubxAltM : (gps.altitude.isValid() ? (float)gps.altitude.meters() : 0.0f);
  lastFixHaccM = ubxActive ? ubxHaccM : (dop * 5.0f);
  lastFixSats = sv;
  lastFixMs = now;
  if (ubxActive ? ubxTimeValid : gps.time.isValid()) {
    int gh = ((int)(ubxActive ? ubxHour : gps.time.hour()) + 6) % 24;
    int h12 = gh % 12; if (h12 == 0) h12 = 12;
    snprintf(lastFixUtcStr, sizeof(lastFixUtcStr), "%d:%02d %s", h12, ubxActive ? ubxMin : gps.time.minute(), gh >= 12 ? "PM" : "AM");
  }
  // Persist good fix to NVS on Core 0 at most once/60s or when moved > ~25m
  if (dop <= 15.0f && (lastGpsSaveMs == 0 || (now - lastGpsSaveMs >= 60000UL) || moved > 0.00025)) {
    lastGpsSaveMs = now;
    reqSaveGps = true;
  }
}
static int gpsLastAgeSec() {
  if (!lastFixValid || !lastFixFromBoot) return -1;
  return (int)((millis() - lastFixMs) / 1000UL);
}
static String fmtAgeShort(int sec) {
  if (sec < 0) return "saved";
  if (sec < 60) return String(sec) + "s ago";
  if (sec < 3600) return String(sec / 60) + "m ago";
  return String(sec / 3600) + "h ago";
}
static double gpsLat()   { return ubxActive ? ubxLat : (gps.location.isValid() ? gps.location.lat() : 0.0); }
static double gpsLon()   { return ubxActive ? ubxLon : (gps.location.isValid() ? gps.location.lng() : 0.0); }
static float  gpsAltM()  { return ubxActive ? ubxAltM : (gps.altitude.isValid() ? (float)gps.altitude.meters() : 0.0f); }
static float  gpsSpdK()  { return ubxActive ? ubxSpeedKph : (gps.speed.isValid() ? (float)gps.speed.kmph() : 0.0f); }
static int    gpsSats()  { return ubxActive ? (int)ubxNumSV : (gps.satellites.isValid() ? (int)gps.satellites.value() : 0); }
static float  gpsDop()   { return ubxActive ? (ubxPdop100 * 0.01f) : (gps.hdop.isValid() ? (float)gps.hdop.hdop() : 0.0f); }
static bool   gpsTimeOk(){ return ubxActive ? ubxTimeValid : gps.time.isValid(); }
static uint8_t gpsHr()   { return ubxActive ? ubxHour : gps.time.hour(); }
static uint8_t gpsMn()   { return ubxActive ? ubxMin  : gps.time.minute(); }
static uint8_t gpsSc()   { return ubxActive ? ubxSec  : gps.time.second(); }

// Dhaka local time (BST = UTC+6, no DST) synced from GPS and software-maintained indoors!
static bool     dhakaSynced = false;
static uint32_t dhakaBaseSec = 0, dhakaSyncMs = 0;
static bool getDhakaTime(int &hh, int &mm, int &ss) {
  if (gpsTimeOk()) {
    uint32_t dSec = (((uint32_t)gpsHr() + 6U) % 24U) * 3600UL + (uint32_t)gpsMn() * 60UL + (uint32_t)gpsSc();
    dhakaBaseSec = dSec;
    dhakaSyncMs = millis();
    dhakaSynced = true;
  }
  if (!dhakaSynced) { hh = mm = ss = 0; return false; }
  uint32_t elapsed = (millis() - dhakaSyncMs) / 1000UL;
  uint32_t total = (dhakaBaseSec + elapsed) % 86400UL;
  hh = (int)(total / 3600UL);
  mm = (int)((total % 3600UL) / 60UL);
  ss = (int)(total % 60UL);
  return true;
}

static uint32_t probeGpsPort(int rx, int tx, uint32_t baud, uint32_t ms) {
  gpsSerial.end();
  gpsSerial.begin(baud, SERIAL_8N1, rx, tx);
  delay(30);
  ubxConfigureNeo();
  uint32_t got = 0, t0 = millis();
  while (millis() - t0 < ms) {
    while (gpsSerial.available()) { got++; gpsFeedByte((uint8_t)gpsSerial.read()); }
    pollMAX();
    if (mpuOk && millis() - lastMpuMs >= 10) { lastMpuMs = millis(); pollMPU(); }
    delay(2);
  }
  return got;
}
static void checkGPS() {
  gpsOk = false; gpsSwapped = false; ubxActive = false;
  gpsRxAct = GPS_RX_PIN; gpsTxAct = GPS_TX_PIN; gpsBaud = 9600;
  uint32_t b = probeGpsPort(GPS_RX_PIN, GPS_TX_PIN, 9600, 1400);
  if (b > 16 || ubxFrames > 0) {
    gpsOk = true; gpsBytes += b; gpsLastByteMs = millis();
    gpsNote = ubxActive ? "UBX LIVE" : "NMEA LIVE";
    Serial.printf("[UBX] Probe OK bytes=%lu ubx=%lu ack=%lu nak=%lu badCrc=%lu mode=%s\n",
                  (unsigned long)b, (unsigned long)ubxFrames, (unsigned long)ubxAckCnt,
                  (unsigned long)ubxNakCnt, (unsigned long)ubxBadCrc, gpsNote.c_str());
    return;
  }
  b = probeGpsPort(GPS_TX_PIN, GPS_RX_PIN, 9600, 900);
  if (b > 16 || ubxFrames > 0) {
    gpsOk = true; gpsSwapped = true; gpsRxAct = GPS_TX_PIN; gpsTxAct = GPS_RX_PIN;
    gpsBytes += b; gpsLastByteMs = millis(); gpsNote = ubxActive ? "UBX SWP" : "SWAPPED";
    return;
  }
  gpsSerial.end();
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  ubxConfigureNeo();
  gpsNote = "NO RX";
}

// ===================== DISPLAY (zero-flicker + auto-recovery) =====================
static void tftKeepAliveTiny() {
  // 5-byte non-disruptive register nudge: ZERO flicker on healthy display, rescues DISPOFF instantly
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  static const uint8_t madctl[] = { 0xC0 }, colmod[] = { 0x05 };
  tft.sendCommand(ST77XX_INVOFF);
  tft.sendCommand(ST77XX_MADCTL, madctl, 1);
  tft.sendCommand(ST77XX_COLMOD, colmod, 1);
  tft.sendCommand(ST77XX_NORON);
  tft.sendCommand(ST77XX_DISPON);
}
static void tftRestoreRegs() {
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  static const uint8_t f1[] = {0x01,0x2C,0x2D}, f2[] = {0x01,0x2C,0x2D}, f3[] = {0x01,0x2C,0x2D,0x01,0x2C,0x2D};
  static const uint8_t iv[] = {0x07}, p1[] = {0xA2,0x02,0x84}, p2[] = {0xC5}, p3[] = {0x0A,0x00};
  static const uint8_t p4[] = {0x8A,0x2A}, p5[] = {0x8A,0xEE}, vm[] = {0x0E};
  static const uint8_t mc[] = {0xC0}, cm[] = {0x05};
  tft.sendCommand(ST77XX_SLPOUT);
  tft.sendCommand(ST7735_FRMCTR1, f1, 3); tft.sendCommand(ST7735_FRMCTR2, f2, 3); tft.sendCommand(ST7735_FRMCTR3, f3, 6);
  tft.sendCommand(ST7735_INVCTR, iv, 1);  tft.sendCommand(ST7735_PWCTR1, p1, 3);  tft.sendCommand(ST7735_PWCTR2, p2, 1);
  tft.sendCommand(ST7735_PWCTR3, p3, 2);  tft.sendCommand(ST7735_PWCTR4, p4, 2);  tft.sendCommand(ST7735_PWCTR5, p5, 2);
  tft.sendCommand(ST7735_VMCTR1, vm, 1);  tft.sendCommand(ST77XX_INVOFF);
  tft.sendCommand(ST77XX_MADCTL, mc, 1);  tft.sendCommand(ST77XX_COLMOD, cm, 1);
  tft.sendCommand(ST77XX_NORON);          tft.sendCommand(ST77XX_DISPON);
}
static void tftHardRecover() {
  pinMode(TFT_BL, OUTPUT); digitalWrite(TFT_BL, HIGH);
  hspi.end();
  hspi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_BLACKTAB);
  tft.setSPISpeed(TFT_SPI_HZ);
  tft.setRotation(0);
  tft.fillScreen(C_BG);
  prevStatusHash = 0xFFFFFFFF;
  pageNeedsFrame = true;
  if (callState != CALL_IDLE) prevCallState = (CallState)255;
  tftRecCnt++;
  addEvent(1, "Display auto-recovered");
}

// ===================== UI HELPERS (dirty-diffed, ZERO flicker) =====================
static void drawMiniSignal(int x, int y, int rssi) {
  int bars = (rssi >= 20) ? 4 : (rssi >= 15 ? 3 : (rssi >= 10 ? 2 : (rssi >= 2 ? 1 : 0)));
  for (int i = 0; i < 4; i++) {
    int h = 2 + i * 2;
    uint16_t col = (i < bars) ? (bars >= 3 ? C_LIME : (bars == 2 ? C_AMBER : C_RED)) : C_LINE;
    tft.fillRect(x + i * 3, y + (8 - h), 2, h, col);
  }
}
static void drawHeartIcon(int x, int y, uint16_t col) {
  tft.fillCircle(x, y, 2, col);
  tft.fillCircle(x + 4, y, 2, col);
  tft.fillTriangle(x - 2, y + 1, x + 6, y + 1, x + 2, y + 6, col);
}
static void drawPhoneIcon(int cx, int cy, uint16_t col, uint16_t bg) {
  tft.fillRoundRect(cx - 10, cy - 3, 20, 6, 3, col);
  tft.fillRoundRect(cx - 12, cy + 1, 6, 6, 2, col);
  tft.fillRoundRect(cx + 6,  cy + 1, 6, 6, 2, col);
  tft.fillRect(cx - 5, cy + 1, 10, 4, bg);
}
static void drawPill(int x, int y, int w, int h, const char *txt, uint16_t bg, uint16_t fg) {
  tft.fillRoundRect(x, y, w, h, 3, bg);
  tft.setTextSize(1); tft.setTextColor(fg, bg);
  int tx = x + (w - (int)strlen(txt) * 6) / 2;
  tft.setCursor(tx < x + 1 ? x + 1 : tx, y + (h - 8) / 2 + 1);
  tft.print(txt);
}
// Compare with the last displayed value to avoid repainting unchanged fields.
static void drawFieldIfChanged(int x, int y, int w, const String &val, String &cache, uint16_t fg, uint16_t bg) {
  if (val == cache) return;
  cache = val;
  tft.fillRect(x, y, w, 9, bg);
  tft.setTextSize(1); tft.setTextColor(fg, bg);
  tft.setCursor(x, y); tft.print(val);
}
static void drawStatusBar(bool force) {
  int p = (int)curPage;
  int dH = 0, dM = 0, dS = 0;
  bool tOk = getDhakaTime(dH, dM, dS);
  uint32_t h = (tOk ? 1U : 0U) | (gsmOk ? 2U : 0U) | (gsmDataUp ? 4U : 0U) |
               ((uint32_t)p << 4) |
               ((uint32_t)((gsmRssi >= 0 ? gsmRssi : 0) & 0x1F) << 8) |
               ((uint32_t)(dH & 0x1F) << 14) |
               ((uint32_t)(dM & 0x3F) << 19) |
               ((uint32_t)(gpsTimeOk() ? 1U : 0U) << 26);
  if (!force && h == prevStatusHash) return;
  prevStatusHash = h;
  tft.fillRect(0, 0, 128, 15, C_BAR);
  tft.drawFastHLine(0, 15, 128, PAGE_ACCENT[p]);
  // Dhaka local time (UTC+6 BST, full 12-hour AM/PM from GPS) in the upper-left!
  char clk[12];
  if (tOk) {
    int h12 = dH % 12; if (h12 == 0) h12 = 12;
    snprintf(clk, sizeof(clk), "%d:%02d %s", h12, dM, dH >= 12 ? "PM" : "AM");
  } else strlcpy(clk, "--:-- --", sizeof(clk));
  tft.setTextSize(1);
  tft.setTextColor(tOk ? (gpsTimeOk() ? C_CYAN : C_TEXT) : C_MUTED, C_BAR);
  tft.setCursor(3, 4);
  tft.print(clk);
  // Compact signal bars & shrunk page dots with roomy spacing for full AM/PM
  drawMiniSignal(64, 4, gsmOk ? gsmRssi : -1);
  for (int i = 0; i < PAGE_COUNT; i++) {
    int cx = 84 + i * 7;
    if (i == p) tft.fillRoundRect(cx - 2, 6, 5, 4, 1, PAGE_ACCENT[i]);
    else        tft.fillCircle(cx, 7, 1, C_LINE);
  }
}
static void drawFooterHint(const char *leftTxt, const char *rightTxt, uint16_t rightCol) {
  tft.fillRect(0, 146, 128, 14, C_BAR);
  tft.drawFastHLine(0, 145, 128, C_LINE);
  tft.setTextSize(1);
  tft.setTextColor(C_MUTED, C_BAR); tft.setCursor(4, 150); tft.print(leftTxt);
  tft.setTextColor(rightCol, C_BAR); tft.setCursor(70, 150); tft.print(rightTxt);
}
static void drawHoldProgress(int w, uint16_t col, uint8_t stage) {
  if (stage != prevHoldStage) {
    prevHoldStage = stage; prevHoldBarW = 0;
    tft.fillRect(0, 142, 128, 3, (stage == 2) ? C_CARD2 : C_BG);
    if (stage == 1) drawFooterHint("REL:ACTION", "HOLD:SOS", C_AMBER);
    else if (stage == 2) drawFooterHint("KEEP HOLD", "2s:CALL!", C_RED);
  }
  if (w == prevHoldBarW) return;
  if (w > prevHoldBarW) tft.fillRect(prevHoldBarW, 142, w - prevHoldBarW, 3, col);
  else tft.fillRect(w, 142, prevHoldBarW - w, 3, (stage == 2) ? C_CARD2 : C_BG);
  prevHoldBarW = w;
}

static void drawPinoutScreen() {
  tft.fillRoundRect(4, 18, 120, 12, 3, C_CARD);
  tft.fillRect(4, 18, 3, 12, C_PINK);
  tft.setTextSize(1); tft.setTextColor(C_PINK, C_CARD);
  tft.setCursor(11, 20); tft.print("PIN  192.168.4.1");

  struct PinRow { const char *name; const char *pin; uint16_t col; };
  static const PinRow rows[] = {
    { "TFT CS/RS", "D32/D33", C_CYAN   },
    { "TFT DC/BL", "D25/D14", C_CYAN   },
    { "TFT DI/CK", "D26/D27", C_CYAN   },
    { "MAX30102",  "D23/D22", C_RED    },
    { "MPU-6050",  "D23/D22", C_BLUE   },
    { "DS18B20",   "D21",     C_AMBER  },
    { "NEO-6M",    "R19/T18", C_GREEN  },
    { "SIM800L",   "R16/T17", C_PURPLE },
    { "GSM RING",  "D5",      C_PURPLE },
    { "BUTTON",    "D13-GND", C_LIME   },
    { "BUZZER",    "D4",      C_ORANGE },
  };
  for (int i = 0; i < 11; i++) {
    int y = 32 + i * 10;
    uint16_t bg = (i % 2 == 0) ? C_CARD : C_BG;
    if (i % 2 == 0) tft.fillRect(4, y - 1, 120, 10, bg);
    tft.fillRect(5, y + 1, 2, 6, rows[i].col);
    tft.setTextSize(1);
    tft.setTextColor(C_TEXT, bg); tft.setCursor(10, y); tft.print(rows[i].name);
    tft.setTextColor(rows[i].col, bg); tft.setCursor(72, y); tft.print(rows[i].pin);
  }
}

static void resetPageCaches() {
  prevSpo2Disp = -999; prevBpmDisp = -999; prevTempTenths = -999; prevVitalState = -1; prevVitalPosture = -1; prevHeartOn = -1;
  prevImuHdr = prevImuG1 = prevImuG2 = ""; prevAxLen = prevAyLen = prevAzLen = -999;
  prevGpsBadge = prevGpsSats = prevGpsHdop = prevGpsLat = prevGpsLon = prevGpsAlt = prevGpsUtc = prevGpsLnk = "";
  prevGsmBadge = prevGsmData = prevGsmSim = prevGsmNet = prevGsmPwr = prevGsmIp = prevGsmCsq = "";
  prevSysHash = 0xFFFFFFFF;
}

static void drawPageFrame() {
  tft.fillScreen(C_BG);
  prevHoldBarW = 0; prevHoldStage = 0;
  resetPageCaches();
  drawStatusBar(true);
  Page p = curPage;

  if (p == PAGE_VITALS) {
    tft.fillRoundRect(4, 19, 59, 45, 5, C_CARD); tft.drawRoundRect(4, 19, 59, 45, 5, C_LINE); tft.fillRoundRect(4, 19, 59, 3, 1, C_CYAN);
    tft.fillRoundRect(65, 19, 59, 45, 5, C_CARD); tft.drawRoundRect(65, 19, 59, 45, 5, C_LINE); tft.fillRoundRect(65, 19, 59, 3, 1, C_RED);
    tft.fillRoundRect(4, 67, 120, 29, 5, C_CARD); tft.drawRoundRect(4, 67, 120, 29, 5, C_LINE); tft.fillRoundRect(4, 67, 3, 29, 1, C_AMBER);
    tft.fillRoundRect(4, 99, 120, 41, 5, C_CARD); tft.drawRoundRect(4, 99, 120, 41, 5, C_LINE);
    tft.setTextSize(1);
    tft.setTextColor(C_CYAN, C_CARD);  tft.setCursor(10, 25); tft.print("SpO2");
    tft.setTextColor(C_RED, C_CARD);   tft.setCursor(71, 25); tft.print("PULSE");
    tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(11, 71); tft.print("TEMP");
    tft.setTextColor(C_MUTED, C_CARD); tft.setCursor(10, 102); tft.print("PPG WAVE");
    drawFooterHint("TAP:NEXT", "2s:SOS", C_RED);
  } else if (p == PAGE_IMU) {
    tft.fillRoundRect(4, 19, 120, 25, 5, C_CARD); tft.drawRoundRect(4, 19, 120, 25, 5, C_LINE); tft.fillRoundRect(4, 19, 120, 3, 1, C_BLUE);
    tft.setTextSize(1);
    tft.setTextColor(C_BLUE, C_CARD); tft.setCursor(10, 28); tft.print("CHEST");
    tft.setTextColor(C_CYAN, C_BG);   tft.setCursor(6, 51);  tft.print("AX");
    tft.setTextColor(C_GREEN, C_BG);  tft.setCursor(6, 65);  tft.print("AY");
    tft.setTextColor(C_ORANGE, C_BG); tft.setCursor(6, 79);  tft.print("AZ");
    tft.fillRoundRect(4, 95, 120, 44, 5, C_CARD); tft.drawRoundRect(4, 95, 120, 44, 5, C_LINE); tft.fillRoundRect(4, 95, 3, 44, 1, C_PURPLE);
    tft.setTextColor(C_PURPLE, C_CARD); tft.setCursor(10, 99); tft.print("GYRO");
    gWaveCur = 0; gWavePrevY = GWY + GWH - 1; tWavePrevY = GWY + GWH - 1;
    drawFooterHint("2xTAP:RST", "2s:SOS", C_RED);
  } else if (p == PAGE_GPS) {
    tft.fillRoundRect(4, 19, 120, 22, 5, C_CARD); tft.drawRoundRect(4, 19, 120, 22, 5, C_LINE); tft.fillRoundRect(4, 19, 120, 3, 1, C_GREEN);
    tft.setTextSize(1); tft.setTextColor(C_GREEN, C_CARD); tft.setCursor(10, 27); tft.print("GPS TRACK");
    tft.fillRoundRect(4, 44, 59, 25, 4, C_CARD); tft.drawRoundRect(4, 44, 59, 25, 4, C_LINE);
    tft.fillRoundRect(65, 44, 59, 25, 4, C_CARD); tft.drawRoundRect(65, 44, 59, 25, 4, C_LINE);
    tft.setTextColor(C_BLUE, C_CARD); tft.setCursor(10, 47); tft.print("SATS");
    tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(71, 47); tft.print("PDOP");
    tft.fillRoundRect(4, 72, 120, 67, 5, C_CARD); tft.drawRoundRect(4, 72, 120, 67, 5, C_LINE); tft.fillRoundRect(4, 72, 3, 67, 1, C_BLUE);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.setCursor(11, 77); tft.print("LAT"); tft.setCursor(11, 90); tft.print("LON");
    tft.setCursor(11, 103); tft.print("ALT"); tft.setCursor(11, 116); tft.print("BST"); tft.setCursor(11, 128); tft.print("LNK");
    drawFooterHint("HOLD:PRB", "2s:SOS", C_RED);
  } else if (p == PAGE_GSM) {
    tft.fillRoundRect(4, 19, 120, 22, 5, C_CARD); tft.drawRoundRect(4, 19, 120, 22, 5, C_LINE); tft.fillRoundRect(4, 19, 120, 3, 1, C_PURPLE);
    tft.setTextSize(1); tft.setTextColor(C_PURPLE, C_CARD); tft.setCursor(10, 27); tft.print("CELL & DATA");
    tft.fillRoundRect(4, 44, 59, 28, 4, C_CARD); tft.drawRoundRect(4, 44, 59, 28, 4, C_LINE);
    tft.fillRoundRect(65, 44, 59, 28, 4, C_CARD); tft.drawRoundRect(65, 44, 59, 28, 4, C_LINE);
    tft.setTextColor(C_CYAN, C_CARD); tft.setCursor(9, 47); tft.print("SIGNAL");
    tft.setTextColor(C_LIME, C_CARD); tft.setCursor(70, 47); tft.print("DATA");
    tft.fillRoundRect(4, 75, 120, 64, 5, C_CARD); tft.drawRoundRect(4, 75, 120, 64, 5, C_LINE); tft.fillRoundRect(4, 75, 3, 64, 1, C_PURPLE);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.setCursor(11, 80); tft.print("SIM"); tft.setCursor(11, 92); tft.print("NET");
    tft.setCursor(11, 104); tft.print("PWR"); tft.setCursor(11, 116); tft.print("IP "); tft.setCursor(11, 128); tft.print("WEB");
    drawFooterHint("HOLD:DATA", "2s:SOS", C_RED);
  } else if (p == PAGE_SYS) {
    tft.fillRoundRect(4, 19, 120, 14, 3, C_CARD); tft.fillRect(4, 19, 3, 14, C_AMBER);
    tft.setTextSize(1); tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(11, 22); tft.print("SYSTEM STATUS");
    drawFooterHint("HOLD:SCAN", "2s:SOS", C_RED);
  } else if (p == PAGE_PINOUT) {
    drawPinoutScreen();
    drawFooterHint("HOLD:BEEP", "2s:SOS", C_RED);
  }
  pageNeedsFrame = false;
  lastPageRefreshMs = 0;
}

static void drawBarIfChanged(int y, float gVal, int &prevLen, uint16_t col) {
  int bx = 24, bw = 64, bh = 9, mid = bx + bw / 2;
  float c = constrain(gVal, -2.0f, 2.0f);
  int len = (int)(c * (bw / 2) / 2.0f);
  if (len == prevLen) return;
  prevLen = len;
  tft.fillRoundRect(bx, y, bw, bh, 2, C_CARD2);
  tft.drawFastVLine(mid, y, bh, C_MUTED);
  if (len > 0) tft.fillRect(mid, y + 1, len, bh - 2, col);
  else if (len < 0) tft.fillRect(mid + len, y + 1, -len, bh - 2, col);
  tft.fillRect(92, y + 1, 34, 8, C_BG);
  tft.setTextSize(1); tft.setTextColor(C_TEXT, C_BG);
  tft.setCursor(92, y + 1); tft.printf("%+4.2f", gVal);
}

static void updateVitalsPage() {
  int spInt = (maxOk && fingerOn && spo2Valid) ? (int)(spo2Val + 0.5f) : -1;
  int bpInt = (maxOk && fingerOn && bpmValid)  ? (int)(bpmVal + 0.5f)  : -1;
  int tTenths = !dsOk ? -999 : (isnan(dsTempC) ? -998 : (int)(dsTempC * 10.0f));

  if (spInt != prevSpo2Disp) {
    prevSpo2Disp = spInt;
    tft.fillRect(7, 36, 53, 25, C_CARD);
    tft.setTextSize(2); tft.setTextColor(spInt >= 0 ? C_CYAN : C_MUTED, C_CARD);
    tft.setCursor(10, 38); if (spInt >= 0) tft.printf("%d%%", spInt); else tft.print("--%");
    tft.fillRect(9, 57, 48, 3, C_CARD2);
    if (spInt >= 0) {
      int sw = constrain((spInt - 70) * 48 / 30, 3, 48);
      tft.fillRect(9, 57, sw, 3, spInt >= 95 ? C_GREEN : (spInt >= 90 ? C_AMBER : C_RED));
    }
  }
  if (bpInt != prevBpmDisp) {
    prevBpmDisp = bpInt;
    tft.fillRect(68, 36, 53, 25, C_CARD);
    tft.setTextSize(2); tft.setTextColor(bpInt >= 0 ? C_RED : C_MUTED, C_CARD);
    tft.setCursor(72, 38); if (bpInt >= 0) tft.printf("%3d", bpInt); else tft.print(" --");
    tft.setTextSize(1); tft.setTextColor(C_MUTED, C_CARD); tft.setCursor(82, 55); tft.print("BPM");
  }
  int hOn = (millis() < beatFlashUntil) ? 1 : 0;
  if (hOn != prevHeartOn) { prevHeartOn = hOn; drawHeartIcon(110, 26, hOn ? C_PINK : C_CARD2); }

  if (tTenths != prevTempTenths) {
    prevTempTenths = tTenths;
    tft.fillRect(11, 80, 108, 13, C_CARD);
    tft.setTextSize(1);
    if (dsOk && !isnan(dsTempC)) {
      uint16_t tCol = (dsTempC >= cfg.tHi) ? C_RED : (dsTempC >= 34.0f ? C_GREEN : (dsTempC >= 20.0f ? C_AMBER : C_BLUE));
      tft.setTextColor(tCol, C_CARD); tft.setCursor(11, 81); tft.printf("%.2f C", dsTempC);
      tft.setTextColor(C_CYAN, C_CARD); tft.setCursor(62, 81); tft.printf("%.1f F", dsTempC * 1.8f + 32.0f);
      tft.fillRect(11, 91, 106, 2, C_CARD2);
      tft.fillRect(11, 91, constrain((int)((dsTempC - 15.0f) * 106.0f / 27.0f), 4, 106), 2, tCol);
    } else if (dsOk) {
      tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(11, 82); tft.print("Reading...");
    } else {
      tft.setTextColor(C_RED, C_CARD); tft.setCursor(11, 82); tft.print("No sensor");
    }
  }
  int st = !maxOk ? 0 : (!fingerOn ? 1 : 2);
  if (st != prevVitalState) {
    prevVitalState = st;
    if (st == 0) drawPill(76, 101, 44, 10, "NO SNS", C_RED, C_BG);
    else if (st == 1) drawPill(76, 101, 44, 10, "NO FGR", C_AMBER, C_BG);
    else drawPill(76, 101, 44, 10, "LOCKED", C_GREEN, C_BG);
  }
  // Live posture status pill on Vitals home screen: UPRIGHT / LEANING / LAYING BED / FALL DET!
  if (postureCode != prevVitalPosture) {
    prevVitalPosture = postureCode;
    if (postureCode == 3)      drawPill(50, 69, 71, 10, "FALL DET!",  C_RED,    C_TEXT);
    else if (postureCode == 2) drawPill(50, 69, 71, 10, "LAYING BED", C_BLUE,   C_BG);
    else if (postureCode == 1) drawPill(50, 69, 71, 10, "LEANING",    C_AMBER,  C_BG);
    else                       drawPill(50, 69, 71, 10, "UPRIGHT",    C_GREEN,  C_BG);
  }
  // Scrolling right-to-left monitor: clean old state once (remove redundant outer vars)
  // (tftPulseTick / tftWaveY / tftWaveBuf live inside the block below)
  (void)0;

  // Flicker-free RIGHT-TO-LEFT scrolling crimson monitor on moving dotted grid paper!
  static int tftPulseTick = -1;
  static uint8_t tftWaveY[WW];
  static uint16_t tftWaveBuf[WW * WH];
  static bool tftWaveInit = false;
  static uint32_t tftScrollX = 0;
  if (!tftWaveInit) {
    tftWaveInit = true;
    memset(tftWaveY, 16, sizeof(tftWaveY));
  }

  uint32_t curSeq;
  bool fireBeat = false;
  portENTER_CRITICAL(&stateMux);
  curSeq = ppgSeq;
  if (tftBeatPending) { tftBeatPending = false; fireBeat = true; }
  portEXIT_CRITICAL(&stateMux);
  if (fireBeat && maxOk && fingerOn) tftPulseTick = 0; // immediately trigger real beat spike!

  bool needBlit = false;
  if (curSeq != tftPpgSeq) {
    if (curSeq - tftPpgSeq > (uint32_t)PPG_N) tftPpgSeq = curSeq - 4;
    int steps = 0;
    while (tftPpgSeq < curSeq && steps < 6) {
      tftPpgSeq++;
      int slot = (int)((ppgHead - (int)(curSeq - tftPpgSeq) - 1 + PPG_N * 4) % PPG_N);
      int16_t nv;
      portENTER_CRITICAL(&stateMux); nv = ppgRing[slot]; portEXIT_CRITICAL(&stateMux);
      static const int8_t qrsOff[22] = {
        0, -1, -2, -3, -2, -1, 0,         // smooth P wave
        0,  2, -5, -12, -12, -5, 5, 2, 0, // balanced Q-R-S
        0, -1, -3, -4, -3, -1             // smooth T wave
      };
      int base = 16;
      int liveDrift = (maxOk && fingerOn) ? constrain(((int)nv - 420) / 140, -2, 2) : 0;
      int ry = base + liveDrift;
      if (maxOk && fingerOn && tftPulseTick >= 0) {
        ry = constrain(base + qrsOff[tftPulseTick] + liveDrift / 2, 2, WH - 2);
        tftPulseTick++;
        if (tftPulseTick >= 22) tftPulseTick = -1;
      }
      // Shift entire waveform LEFT by 1 px, append new sample on RIGHT edge!
      memmove(tftWaveY, tftWaveY + 1, WW - 1);
      tftWaveY[WW - 1] = (uint8_t)ry;
      tftScrollX++;
      steps++;
      needBlit = true;
    }
  }
  if (needBlit) {
    // Render dotted scrolling charcoal grid into offscreen buffer (zero flicker!)
    for (int i = 0; i < WW * WH; i++) tftWaveBuf[i] = 0x0841;
    for (int x = 0; x < WW; x++) {
      uint32_t gx = x + tftScrollX;
      for (int y = 2; y < WH; y += 6) {
        if ((gx % 6 == 0) || ((y % 12 == 2) && (gx % 3 == 0))) {
          tftWaveBuf[y * WW + x] = 0x2945;
        }
      }
    }
    uint16_t col = !maxOk ? C_RED : (fingerOn ? 0xF8A3 : 0x4208);
    // Draw continuous right-to-left scrolling crimson trace with balanced peak weight
    for (int x = 1; x < WW; x++) {
      int y0 = tftWaveY[x - 1], y1 = tftWaveY[x];
      int dy = y1 - y0;
      int stepsY = max(1, abs(dy));
      for (int s = 0; s <= stepsY; s++) {
        int yy = y0 + (dy * s) / stepsY;
        if (yy >= 0 && yy < WH) {
          tftWaveBuf[yy * WW + x] = col;
          if (abs(dy) >= 3 && x > 1) tftWaveBuf[yy * WW + (x - 1)] = col;
        }
      }
    }
    // Glowing right-edge leading dot
    if (maxOk && fingerOn) {
      int hy = constrain((int)tftWaveY[WW - 1], 1, WH - 2);
      tftWaveBuf[hy * WW + (WW - 1)] = C_TEXT;
      tftWaveBuf[(hy - 1) * WW + (WW - 1)] = col;
      tftWaveBuf[(hy + 1) * WW + (WW - 1)] = col;
      tftWaveBuf[hy * WW + (WW - 2)] = C_TEXT;
    }
    tft.drawRGBBitmap(WX, WY, tftWaveBuf, WW, WH);
  }
}

static void updateImuPage() {
  uint32_t now = millis();
  if (!mpuOk) {
    if (prevImuHdr != "OFF") { prevImuHdr = "OFF"; drawPill(78, 25, 42, 13, "OFF", C_RED, C_BG); }
    return;
  }
  if (now - lastPageRefreshMs >= 140) {
    lastPageRefreshMs = now;
    const char *ps = (postureCode == 3) ? "FALL!" : (postureCode == 2 ? "LAY BED" : (postureCode == 1 ? "LEAN" : "UPRIGHT"));
    uint16_t pc = (postureCode == 3) ? C_RED : (postureCode == 2 ? C_BLUE : (postureCode == 1 ? C_AMBER : C_GREEN));
    uint16_t pt = (postureCode == 3) ? C_TEXT : C_BG;
    char hdr[24]; snprintf(hdr, sizeof(hdr), "%.1fg|%s", aMag, ps);
    if (String(hdr) != prevImuHdr) {
      prevImuHdr = hdr;
      tft.fillRect(42, 26, 28, 11, C_CARD);
      tft.setTextSize(1); tft.setTextColor(C_TEXT, C_CARD);
      tft.setCursor(42, 28); tft.printf("%.1fg", aMag);
      drawPill(70, 25, 50, 13, ps, pc, pt);
    }
    drawBarIfChanged(50, ax, prevAxLen, C_CYAN);
    drawBarIfChanged(64, ay, prevAyLen, C_GREEN);
    drawBarIfChanged(78, az, prevAzLen, C_ORANGE);

    char l1[24];
    snprintf(l1, sizeof(l1), "T:%2d%c G:%3.0f", (int)tiltDeg, 247, gyroMag);
    drawFieldIfChanged(38, 99, 82, l1, prevImuG1, pc, C_CARD);
  }

  // Live scrolling GYRO (violet/cyan) + TILT (amber) fall graph with 40 deg red trigger line!
  if (gWaveDirty) {
    gWaveDirty = false;
    float gv = gWaveLatest;
    gWaveLatest = 0.0f;
    float tv = tiltDeg;
    int gyPlot = constrain(GWY + GWH - 1 - (int)((min(gv, 360.0f) / 360.0f) * (GWH - 2)), GWY, GWY + GWH - 1);
    int tyPlot = constrain(GWY + GWH - 1 - (int)((min(tv, 90.0f)  / 90.0f)  * (GWH - 2)), GWY, GWY + GWH - 1);
    int thY    = constrain(GWY + GWH - 1 - (int)((min((float)cfg.tiltThreshDeg, 90.0f) / 90.0f) * (GWH - 2)), GWY, GWY + GWH - 1);

    int x = GWX + gWaveCur;
    tft.drawFastVLine(x, GWY, GWH, C_CARD);
    if (gWaveCur + 2 < GWW) { tft.drawFastVLine(x + 1, GWY, GWH, C_CARD); tft.drawFastVLine(x + 2, GWY, GWH, C_CARD); }
    if ((x & 3) == 0) tft.drawPixel(x, thY, C_RED); // dashed >40 deg threshold line

    // Gyro curve (violet normal, red/white spike above 125 deg/s chest-tumble level)
    uint16_t gCol = (gv > 125.0f) ? C_RED : C_PURPLE;
    if (gWaveCur > 0) tft.drawLine(x - 1, gWavePrevY, x, gyPlot, gCol);
    else tft.drawPixel(x, gyPlot, gCol);
    // Tilt curve (amber, red above >40 deg)
    uint16_t tCol = (tv > (float)cfg.tiltThreshDeg) ? C_RED : C_AMBER;
    if (gWaveCur > 0) tft.drawLine(x - 1, tWavePrevY, x, tyPlot, tCol);
    else tft.drawPixel(x, tyPlot, tCol);
    tft.drawPixel(x, gyPlot, C_TEXT);

    gWavePrevY = gyPlot;
    tWavePrevY = tyPlot;
    gWaveCur = (gWaveCur + 1) % GWW;
  }
}

static void updateGpsPage() {
  uint32_t now = millis();
  if (now - lastPageRefreshMs < 350) return;
  lastPageRefreshMs = now;
  bool alive = gpsBytes > 0 && now - gpsLastByteMs < 4000;
  bool fix = gpsHasFix();
  bool hasLast = !fix && lastFixValid;
  String badge = fix ? (ubxActive ? (ubxFixType >= 3 ? "3D" : "2D") : "FIX")
                     : (hasLast ? "LAST" : (ubxActive ? "UBX" : (alive ? "NMEA" : "WAIT")));
  if (badge != prevGpsBadge) {
    prevGpsBadge = badge;
    drawPill(80, 24, 40, 12, badge.c_str(), fix ? C_GREEN : (hasLast ? C_AMBER : (alive ? C_AMBER : C_RED)), C_BG);
  }
  String sats = String(gpsSats());
  if (sats != prevGpsSats) {
    prevGpsSats = sats;
    tft.fillRect(10, 56, 46, 12, C_CARD); tft.setTextSize(2); tft.setTextColor(C_BLUE, C_CARD);
    tft.setCursor(10, 56); tft.print(sats);
  }
  float dop = gpsDop();
  String hdop = (dop > 0.0f) ? String(dop, 1) : "--";
  if (hdop != prevGpsHdop) {
    prevGpsHdop = hdop;
    tft.fillRect(71, 56, 48, 12, C_CARD); tft.setTextSize(2); tft.setTextColor(C_AMBER, C_CARD);
    tft.setCursor(71, 56); tft.print(hdop);
  }
  double dispLat = fix ? gpsLat() : lastFixLat;
  double dispLon = fix ? gpsLon() : lastFixLon;
  bool showCoord = fix || hasLast;
  drawFieldIfChanged(36, 77, 84, showCoord ? String(dispLat, 5) : "No fix", prevGpsLat, fix ? C_GREEN : (hasLast ? C_AMBER : C_MUTED), C_CARD);
  drawFieldIfChanged(36, 90, 84, showCoord ? String(dispLon, 5) : "No fix", prevGpsLon, fix ? C_GREEN : (hasLast ? C_AMBER : C_MUTED), C_CARD);
  char ab[22]; snprintf(ab, sizeof(ab), "%.1fm %.1fkph", fix ? gpsAltM() : lastFixAltM, fix ? gpsSpdK() : 0.0f);
  drawFieldIfChanged(36, 103, 84, ab, prevGpsAlt, C_TEXT, C_CARD);
  char tb[20];
  int gH = 0, gM = 0, gS = 0;
  if (getDhakaTime(gH, gM, gS)) {
    int h12 = gH % 12; if (h12 == 0) h12 = 12;
    snprintf(tb, sizeof(tb), "%d:%02d:%02d %s", h12, gM, gS, gH >= 12 ? "PM" : "AM");
  } else if (hasLast && lastFixUtcStr[0]) strlcpy(tb, lastFixUtcStr, sizeof(tb));
  else strlcpy(tb, "--:--:-- --", sizeof(tb));
  drawFieldIfChanged(36, 116, 84, tb, prevGpsUtc, C_CYAN, C_CARD);
  char lb[22];
  if (fix && ubxActive) snprintf(lb, sizeof(lb), "UBX +/-%.0fm", ubxHaccM);
  else if (hasLast) snprintf(lb, sizeof(lb), "LAST %s", fmtAgeShort(gpsLastAgeSec()).c_str());
  else if (ubxActive) snprintf(lb, sizeof(lb), "UBX %lu pkt", (unsigned long)ubxFrames);
  else strlcpy(lb, fix ? "Locked" : (alive ? "NMEA Rx" : "No signal"), sizeof(lb));
  drawFieldIfChanged(36, 128, 84, lb, prevGpsLnk, fix ? C_CYAN : (hasLast ? C_AMBER : (alive ? C_GREEN : C_MUTED)), C_CARD);
}

static void updateGsmPage() {
  uint32_t now = millis();
  if (now - lastPageRefreshMs < 350) return;
  lastPageRefreshMs = now;
  String simC, cregC, opC, ipC, dNoteC;
  bool okC, regC, dataC, attC; int rssiC, battC;
  portENTER_CRITICAL(&stateMux);
  simC = gsmSim; cregC = gsmCreg; opC = gsmOperator; ipC = gsmIp; dNoteC = gsmDataNote;
  okC = gsmOk; regC = gsmRegOk; dataC = gsmDataUp; attC = gsmGprsAttach; rssiC = gsmRssi; battC = gsmBattMv;
  portEXIT_CRITICAL(&stateMux);

  String badge = okC ? (regC ? "REG" : "LIVE") : "DOWN";
  if (badge != prevGsmBadge) {
    prevGsmBadge = badge;
    drawPill(80, 24, 40, 12, badge.c_str(), okC ? (regC ? C_GREEN : C_AMBER) : C_RED, C_BG);
  }
  String csqS = (rssiC >= 0) ? (String(rssiC) + "/31") : "--";
  if (csqS != prevGsmCsq) {
    prevGsmCsq = csqS;
    tft.fillRect(8, 57, 50, 12, C_CARD);
    drawMiniSignal(10, 58, okC ? rssiC : -1);
    tft.setTextSize(1); tft.setTextColor(C_TEXT, C_CARD); tft.setCursor(26, 60); tft.print(csqS);
  }
  if (dNoteC != prevGsmData) {
    prevGsmData = dNoteC;
    drawPill(70, 57, 48, 11, dNoteC.c_str(), dataC ? C_LIME : (attC ? C_AMBER : C_RED), C_BG);
  }
  drawFieldIfChanged(35, 80, 84, simC, prevGsmSim, simC == "READY" ? C_GREEN : (simC == "NO SIM" ? C_RED : C_AMBER), C_CARD);
  String netTxt = opC.length() ? opC : cregC; if (netTxt.length() > 13) netTxt = netTxt.substring(0, 13);
  drawFieldIfChanged(35, 92, 84, netTxt, prevGsmNet, C_CYAN, C_CARD);
  String pwrTxt = battC > 0 ? String(battC / 1000.0f, 2) + " V" : "--";
  drawFieldIfChanged(35, 104, 84, pwrTxt, prevGsmPwr, battC > 4400 ? C_AMBER : C_GREEN, C_CARD);
  String ipTxt = dataC ? ipC : (simC == "READY" ? "No IP" : "No SIM"); if (ipTxt.length() > 13) ipTxt = ipTxt.substring(0, 13);
  drawFieldIfChanged(35, 116, 84, ipTxt, prevGsmIp, dataC ? C_LIME : C_MUTED, C_CARD);
  static String webDone = "";
  if (webDone != "192.168.4.1") {
    webDone = "192.168.4.1";
    tft.setTextSize(1); tft.setTextColor(C_PINK, C_CARD); tft.setCursor(35, 128); tft.print("192.168.4.1");
  }
}

static void drawSysRow(int y, const char *name, const char *status, uint16_t col) {
  tft.fillCircle(9, y + 3, 2, col);
  tft.setTextSize(1); tft.setTextColor(C_TEXT, C_BG);
  tft.setCursor(15, y); tft.print(name);
  drawPill(82, y - 1, 40, 10, status, col, C_BG);
}
static void updateSysPage() {
  uint32_t now = millis();
  if (now - lastPageRefreshMs < 350) return;
  lastPageRefreshMs = now;
  bool riLow = (digitalRead(GSM_RING_PIN) == LOW);
  bool simOkC = gsmSimReady;
  uint32_t h = (maxOk ? 1 : 0) | (mpuOk ? 2 : 0) | (dsOk ? 4 : 0) | (gpsOk ? 8 : 0) |
               (gsmOk ? 16 : 0) | (gsmDataUp ? 32 : 0) | (riLow ? 64 : 0) | (cfg.fallEn ? 128 : 0) |
               ((simOkC ? 1 : 0) << 8);
  if (h == prevSysHash) return;
  prevSysHash = h;
  int okCnt = 1 + (maxOk ? 1 : 0) + (mpuOk ? 1 : 0) + (dsOk ? 1 : 0) + (gpsOk ? 1 : 0) + (gsmOk ? 1 : 0) + (gsmDataUp ? 1 : 0) + (cfg.fallEn ? 1 : 0);
  drawPill(88, 20, 34, 11, (String(okCnt) + "/8").c_str(), okCnt >= 6 ? C_GREEN : C_AMBER, C_BG);
  drawSysRow(36,  "Display",     "OK",                                   C_GREEN);
  drawSysRow(49,  "Pulse/SpO2",  maxOk ? "OK" : "OFF",                   maxOk ? C_GREEN : C_RED);
  drawSysRow(62,  "Motion IMU",  mpuOk ? "OK" : "OFF",                   mpuOk ? C_GREEN : C_RED);
  drawSysRow(75,  "Temp Probe",  dsOk ? "OK" : "OFF",                    dsOk ? C_GREEN : C_RED);
  drawSysRow(88,  "GPS Track",   gpsOk ? "OK" : "WAIT",                  gpsOk ? C_GREEN : C_AMBER);
  drawSysRow(101, "SIM / Cell",  gsmOk ? (simOkC ? "OK" : "NOSIM") : "OFF", gsmOk ? (simOkC ? C_GREEN : C_AMBER) : C_RED);
  drawSysRow(114, "Mobile Data", gsmDataUp ? "ON" : "OFF",               gsmDataUp ? C_LIME : C_RED);
  drawSysRow(127, "Fall Guard",  cfg.fallEn ? (riLow ? "RING" : "ARM") : "OFF", cfg.fallEn ? (riLow ? C_AMBER : C_CYAN) : C_MUTED);
}

static void drawCallOverlay(bool force) {
  CallState cs = callState;
  uint16_t bg = (cs == CALL_FALL_ALERT) ? C_FALL_R : (cs == CALL_RINGING ? C_CALL_R : (cs == CALL_OUTGOING ? C_CALL_O : C_CALL_G));
  uint16_t ac = (cs == CALL_FALL_ALERT) ? C_AMBER  : (cs == CALL_RINGING ? C_AMBER  : (cs == CALL_OUTGOING ? C_CYAN  : C_LIME));
  uint32_t now = millis();

  if (force) {
    tftRestoreRegs();
    tft.fillScreen(bg);
    tft.drawRect(0, 0, 128, 160, ac);
    tft.fillRect(0, 0, 128, 4, ac);
    if (cs == CALL_FALL_ALERT) {
      // TOP SIDE: Warning + countdown + reason + TAP TO CANCEL
      drawPill(6, 7, 116, 15, "! FALL WARNING !", C_AMBER, C_BG);
      tft.fillRoundRect(6, 25, 116, 35, 5, C_CARD);
      tft.drawRoundRect(6, 25, 116, 35, 5, C_AMBER);
      tft.setTextSize(1); tft.setTextColor(C_TEXT, C_CARD);
      tft.setCursor(34, 43); tft.print("s");
      tft.setTextColor(C_AMBER, C_CARD);
      tft.setCursor(45, 30); tft.print("FALL ALERT!");
      String rsn;
      portENTER_CRITICAL(&stateMux);
      rsn = lastFallStr;
      portEXIT_CRITICAL(&stateMux);
      int spAt = rsn.indexOf(" @");
      if (spAt > 0) rsn = rsn.substring(0, spAt);
      if (rsn.length() == 0) rsn = "Detected";
      if (rsn.length() > 12) rsn = rsn.substring(0, 12);
      tft.setTextColor(C_MUTED, C_CARD);
      tft.setCursor(45, 42); tft.print(rsn);

      drawPill(6, 63, 116, 22, "TAP TO CANCEL", C_GREEN, C_BG);
      tft.drawFastHLine(6, 89, 116, C_AMBER);

      // BOTTOM SIDE: Auto-calling panel (activates after countdown)
      tft.fillRoundRect(6, 93, 116, 62, 6, C_CALL_O);
      tft.drawRoundRect(6, 93, 116, 62, 6, C_CYAN);
      String sosStr = String(cfg.sos);
      if (sosStr.length() > 17) sosStr = sosStr.substring(0, 17);
      tft.setTextSize(1); tft.setTextColor(C_TEXT, C_CALL_O);
      tft.setCursor(max(10, 64 - (int)sosStr.length() * 3), 117);
      tft.print(sosStr);
      char subBuf[24];
      if (cfg.fallTestNoCall) strlcpy(subBuf, "Safe test mode", sizeof(subBuf));
      else snprintf(subBuf, sizeof(subBuf), "Auto-call after %ds", cfg.fallAlertSec);
      int slen = (int)strlen(subBuf);
      tft.setTextColor(C_MUTED, C_CALL_O);
      tft.setCursor(max(10, 64 - slen * 3), 142);
      tft.print(subBuf);
      prevFallLeft = -1;
    } else if (cs == CALL_RINGING) {
      drawPill(20, 10, 88, 13, "INCOMING CALL", C_AMBER, C_BG);
      tft.fillRoundRect(8, 66, 112, 46, 6, C_CARD); tft.drawRoundRect(8, 66, 112, 46, 6, ac);
      drawPill(10, 118, 108, 18, "TAP  : ANSWER", C_GREEN, C_BG);
      drawPill(10, 139, 108, 16, "HOLD : REJECT", C_RED, C_TEXT);
    } else if (cs == CALL_OUTGOING) {
      // Keep Calling card prominently on the bottom half (seamless after fall alert)
      drawPill(16, 10, 96, 13, fallDialActive ? "FALL SOS CALL" : "CALLING...", fallDialActive ? C_AMBER : C_CYAN, C_BG);
      tft.fillRoundRect(6, 70, 116, 50, 6, C_CARD); tft.drawRoundRect(6, 70, 116, 50, 6, ac);
      drawPill(6, 126, 116, 26, "TAP / HOLD : END", C_RED, C_TEXT);
    } else {
      drawPill(24, 10, 80, 13, "CONNECTED", C_LIME, C_BG);
      tft.fillRoundRect(8, 66, 112, 46, 6, C_CARD); tft.drawRoundRect(8, 66, 112, 46, 6, ac);
      drawPill(10, 124, 108, 26, "TAP / HOLD : END", C_RED, C_TEXT);
    }
    if (cs != CALL_FALL_ALERT) {
      String dispNum;
      portENTER_CRITICAL(&stateMux);
      dispNum = callerNum.length() ? callerNum : (cs == CALL_RINGING ? "Unknown Caller" : String(cfg.sos));
      portEXIT_CRITICAL(&stateMux);
      if (dispNum.length() > 16) dispNum = dispNum.substring(0, 16);
      tft.setTextSize(1); tft.setTextColor(C_TEXT, C_CARD);
      tft.setCursor(max(12, 64 - (int)dispNum.length() * 3), (cs == CALL_OUTGOING) ? 79 : 75);
      tft.print(dispNum);
    }
    prevCallSec = -1; prevCallStat = ""; lastCallAnimMs = 0;
  }

  if (cs == CALL_FALL_ALERT) {
    uint32_t durMs = (uint32_t)max(1, cfg.fallAlertSec) * 1000UL;
    int32_t elS = (int32_t)(millis() - fallAlertStartMs);
    uint32_t el = (elS < 0) ? 0UL : (uint32_t)elS;
    int left = (el >= durMs) ? 0 : (int)((durMs - el + 999) / 1000);
    // Top warning bar shrinks left <- right
    int wb = (el >= durMs) ? 0 : (int)(((durMs - el) * 108UL) / durMs);
    tft.fillRect(10, 55, wb, 3, (left <= 1) ? C_RED : C_AMBER);
    tft.fillRect(10 + wb, 55, 108 - wb, 3, C_CARD2);
    // Bottom calling bar fills left -> right
    int cb = (el >= durMs) ? 104 : (int)((el * 104UL) / durMs);
    tft.fillRect(12, 130, cb, 7, cfg.fallTestNoCall ? C_CYAN : (left <= 1 ? C_RED : C_CYAN));
    tft.fillRect(12 + cb, 130, 104 - cb, 7, C_CARD2);
    if (left != prevFallLeft) {
      prevFallLeft = left;
      // Update top countdown digit
      tft.fillRect(11, 28, 22, 25, C_CARD);
      tft.setTextSize(3); tft.setTextColor(left <= 1 ? C_RED : C_AMBER, C_CARD);
      tft.setCursor(13, 29); tft.print(left);
      // Update bottom calling pill
      char cBuf[20];
      if (cfg.fallTestNoCall) strlcpy(cBuf, "TEST: NO CALL", sizeof(cBuf));
      else if (left > 0) snprintf(cBuf, sizeof(cBuf), "CALLING IN %ds", left);
      else strlcpy(cBuf, "DIALING SOS...", sizeof(cBuf));
      drawPill(12, 97, 104, 15, cBuf, (left == 0 && !cfg.fallTestNoCall) ? C_RED : C_CYAN, (left == 0 && !cfg.fallTestNoCall) ? C_TEXT : C_BG);
      uint16_t bdr = (left & 1) ? C_AMBER : C_TEXT;
      tft.drawRect(0, 0, 128, 160, bdr);
    }
    return;
  }

  if (now - lastCallAnimMs >= 220) {
    lastCallAnimMs = now;
    callAnimPhase = (uint8_t)((callAnimPhase + 1) & 3);
    tft.fillRect(36, 26, 56, 38, bg);
    if (cs == CALL_RINGING) {
      uint16_t rc = (callAnimPhase & 1) ? C_AMBER : C_TEXT;
      tft.drawCircle(64, 45, 16 + (callAnimPhase & 1) * 3, rc);
      tft.fillCircle(64, 45, 14, C_GREEN);
      drawPhoneIcon(64, 44, C_BG, C_GREEN);
      tft.drawRect(0, 0, 128, 160, rc);
    } else if (cs == CALL_OUTGOING) {
      tft.drawCircle(64, 45, 14 + callAnimPhase * 2, C_CYAN);
      tft.fillCircle(64, 45, 13, C_BLUE);
      drawPhoneIcon(64, 44, C_TEXT, C_BLUE);
    } else {
      static const uint8_t pat[4][5] = {
        {8,18,12,22,10},{14,10,24,14,16},{20,24,10,18,8},{10,14,20,12,22}
      };
      for (int i = 0; i < 5; i++) {
        int h = pat[callAnimPhase][i];
        tft.fillRoundRect(43 + i * 9, 58 - h, 6, h, 2, (i == 2) ? C_TEXT : ((i & 1) ? C_LIME : C_CYAN));
      }
    }
  }
  if (cs == CALL_RINGING) {
    String rt = (callAnimPhase & 1) ? "Ringing..." : "Voice Call";
    if (rt != prevCallStat) { prevCallStat = rt; tft.fillRect(16, 90, 96, 14, C_CARD); tft.setTextSize(1); tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(34, 93); tft.print(rt); }
  } else if (cs == CALL_OUTGOING) {
    String st; portENTER_CRITICAL(&stateMux); st = callStatusMsg; portEXIT_CRITICAL(&stateMux);
    if (st == "Dialing...") st = (callAnimPhase == 0) ? "Dialing." : (callAnimPhase == 1 ? "Dialing.." : (callAnimPhase == 2 ? "Dialing..." : "Dialing"));
    if (st != prevCallStat) {
      prevCallStat = st; tft.fillRect(12, 87, 104, 11, C_CARD);
      tft.setTextSize(1); tft.setTextColor(C_AMBER, C_CARD);
      tft.setCursor(max(12, 64 - (int)st.length() * 3), 88); tft.print(st);
    }
    int32_t csS = (int32_t)(millis() - callStartMs);
    int sec = (csS < 0) ? 0 : (int)(csS / 1000);
    if (sec != prevCallSec) { prevCallSec = sec; tft.fillRect(38, 99, 52, 10, C_CARD); tft.setTextSize(1); tft.setTextColor(C_CYAN, C_CARD); tft.setCursor(49, 100); tft.printf("%02d:%02d", sec / 60, sec % 60); }
  } else if (cs == CALL_ACTIVE) {
    int32_t csS = (int32_t)(millis() - callStartMs);
    int sec = (csS < 0) ? 0 : (int)(csS / 1000);
    if (sec != prevCallSec) { prevCallSec = sec; tft.fillRect(20, 88, 88, 19, C_CARD); tft.setTextSize(2); tft.setTextColor(C_LIME, C_CARD); tft.setCursor(34, 90); tft.printf("%02d:%02d", sec / 60, sec % 60); }
  }
}

// ===================== ONE-BUTTON ACTIONS (Core 1) =====================
// Show outgoing status now and queue the actual modem work for Core 0.
// If enabled, the SMS waits until the call state returns to idle.
static void startSosDial(const char *src, bool fromFall = false) {
  portENTER_CRITICAL(&stateMux);
  callerNum = cfg.sos;
  callStatusMsg = "Dialing...";
  portEXIT_CRITICAL(&stateMux);
  if (!fromFall) hangupGuardUntilMs = 0; // manual SOS clears old kill-guard
  else hangupGuardUntilMs = 0;
  fallDialActive = fromFall;
  callState = CALL_OUTGOING;
  callStartMs = millis();
  buzzDial();
  addTrace("START_DIAL src=%s f=%d btn=%d", src, (int)fromFall, digitalRead(BUTTON_PIN));
  addEvent(2, (String("SOS Dial (") + src + ")").c_str());
  if (cfg.autoSms) reqSmsSos = true;
  reqDialSos = true;
}

// A short press handles an alarm or call first. When idle it advances the page.
static void onShortPress() {
  btnPressCount++;
  if (callState == CALL_FALL_ALERT) { cancelFallAlert("Button"); return; }
  if (callState == CALL_RINGING) { reqAnswer = true; return; }
  if (callState == CALL_OUTGOING || callState == CALL_ACTIVE) {
    fallDialActive = false; reqDialSos = false; reqSmsSos = false; reqHangup = true;
    return;
  }
  curPage = (Page)(((int)curPage + 1) % PAGE_COUNT);
  tftRestoreRegs();
  pageNeedsFrame = true;
  buzzNav((int)curPage);
}

static void onPageAction() {
  btnPressCount++;
  if (callState == CALL_FALL_ALERT) { cancelFallAlert("Button"); return; }
  if (callState != CALL_IDLE) { reqHangup = true; return; }
  Page p = curPage;
  if (p == PAGE_VITALS) {
    buzzAction();
    if (dsOk) { dsStartConv(); showToast("TEMP READ...", C_AMBER); }
    else { initDS18B20(true); showToast(dsOk ? "TEMP OK!" : "NO SENSOR", dsOk ? C_GREEN : C_RED); }
  } else if (p == PAGE_IMU) {
    zeroMPU();
  } else if (p == PAGE_GPS) {
    buzzAction(); showToast("PROBING GPS", C_BLUE, 1400); checkGPS(); pageNeedsFrame = true;
  } else if (p == PAGE_GSM) {
    buzzAction(); showToast("SYNCING GSM", C_PURPLE, 1400); reqGprsSync = true;
  } else if (p == PAGE_SYS) {
    buzzBoot(); showToast("SCANNING...", C_CYAN, 1600); reqRescan = true;
  } else if (p == PAGE_PINOUT) {
    buzzBoot(); showToast("BUZZER OK", C_PINK, 900);
  }
}

static void pollButton() {
  int raw = digitalRead(BUTTON_PIN);
  uint32_t now = millis();

  // Fire delayed single-tap page navigation if double-tap window expired
  if (pendingSingleTap && !btnDown && (now - firstTapRelMs >= DBL_TAP_MS)) {
    pendingSingleTap = false;
    onShortPress();
  }

  if (raw != btnRawLast) { btnRawLast = raw; btnDebounceMs = now; }
  if (now - btnDebounceMs >= DEBOUNCE_MS) {
    bool isDown = (raw != btnIdle);
    if (isDown && !btnDown) {
      if ((int32_t)(now - btnLockUntil) < 0) return; // ignore breadboard contact bounce after cancel
      btnDown = true; btnStage2Fired = false; btnCallFired = false; btnSwallowRel = false; btnDownMs = now;
      // Instant cancel of fall alarm (or just-started fall auto-dial) on press edge!
      addTrace("BTN_DN st=%d f=%d rd=%d", (int)callState, (int)fallDialActive, (int)reqDialSos);
      if (callState == CALL_FALL_ALERT || (callState == CALL_OUTGOING && fallDialActive)) {
        pendingSingleTap = false;
        btnSwallowRel = true;
        btnLockUntil = now + 500;
        cancelFallAlert("Button");
      } else if (callState == CALL_OUTGOING || callState == CALL_ACTIVE) {
        // Hang up immediately on button press (no release/hold lag!)
        pendingSingleTap = false;
        btnSwallowRel = true;
        btnLockUntil = now + 450;
        hangupGuardUntilMs = now + 8000UL;
        fallDialActive = false; reqDialSos = false; reqSmsSos = false; reqHangup = true;
        callState = CALL_IDLE;
        Serial.println("[CALL] Hangup requested by Button");
      } else if (callState == CALL_IDLE && pendingSingleTap && (now - firstTapRelMs < DBL_TAP_MS)) {
        // Double tap -> INSTANT gyro & upright reset!
        pendingSingleTap = false;
        btnSwallowRel = true;
        btnPressCount++;
        instantGyroReset("2x Tap");
      }
    } else if (isDown && btnDown && !btnCallFired && !btnSwallowRel) {
      uint32_t held = now - btnDownMs;
      uint32_t callMs = (uint32_t)constrain(cfg.callHoldMs, 1500, 4000);
      if (callState == CALL_IDLE) {
        if (held < ACTION_HOLD_MS) {
          drawHoldProgress(constrain((int)((held * 128) / ACTION_HOLD_MS), 0, 128), C_CYAN, 1);
        } else {
          if (!btnStage2Fired) { btnStage2Fired = true; buzzStage2(); }
          drawHoldProgress(constrain((int)(((held - ACTION_HOLD_MS) * 128) / (callMs - ACTION_HOLD_MS)), 0, 128), C_RED, 2);
        }
      }
      if (held >= callMs) {
        btnCallFired = true;
        if (callState == CALL_IDLE) drawHoldProgress(0, C_BG, 0);
        if (callState != CALL_IDLE) reqHangup = true;
        else startSosDial("Button 2s");
      }
    } else if (!isDown && btnDown) {
      uint32_t held = now - btnDownMs;
      btnDown = false;
      if (callState == CALL_IDLE && !btnSwallowRel) {
        drawHoldProgress(0, C_BG, 0);
        Page p = curPage;
        drawFooterHint(p == PAGE_VITALS ? "TAP:NEXT" : p == PAGE_IMU ? "2xTAP:RST" : p == PAGE_GPS ? "HOLD:PRB" : p == PAGE_GSM ? "HOLD:DATA" : p == PAGE_SYS ? "HOLD:SCAN" : "HOLD:BEEP", "2s:SOS", C_RED);
      }
      if (!btnCallFired && !btnSwallowRel) {
        if (held >= ACTION_HOLD_MS) {
          pendingSingleTap = false;
          onPageAction();
        } else if (callState == CALL_IDLE) {
          // Wait briefly for possible 2nd tap (double-tap gyro reset)
          pendingSingleTap = true;
          firstTapRelMs = now;
        } else {
          pendingSingleTap = false;
          onShortPress();
        }
      }
    }
  }
}

static void scanAllSensorsCore1(bool resetTft) {
  if (resetTft) tftHardRecover();
  Wire.end(); Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL); Wire.setClock(100000); Wire.setTimeOut(25);
  maxOk = initMAX30102();
  mpuOk = initMPU();
  initDS18B20(true);
  checkGPS();
  reqGsmScan = true;
  prevStatusHash = 0xFFFFFFFF;
  pageNeedsFrame = true;
}

// Copy related readings under the same lock so the dashboard can read one snapshot.
static void publishSnapshot() {
  uint32_t now = millis();
  portENTER_CRITICAL(&stateMux);
  snap.maxOk = maxOk; snap.finger = fingerOn; snap.spo2Valid = spo2Valid; snap.bpmValid = bpmValid;
  snap.spo2 = spo2Val; snap.bpm = bpmVal;
  snap.mpuOk = mpuOk; snap.ax = ax; snap.ay = ay; snap.az = az; snap.aMag = aMag;
  snap.gx = gx; snap.gy = gy; snap.gz = gz; snap.tilt = tiltDeg; snap.peakG = peakGAll;
  snap.posture = postureCode;
  snap.dsOk = dsOk; snap.tempC = dsTempC; strlcpy(snap.dsRom, dsRomStr, sizeof(snap.dsRom));
  snap.gpsOk = gpsOk; snap.gpsBytes = gpsBytes;
  gpsRecordLastIfLive();
  snap.gpsFix = gpsHasFix();
  snap.gpsLast = lastFixValid;
  snap.lat = snap.gpsFix ? gpsLat() : lastFixLat;
  snap.lon = snap.gpsFix ? gpsLon() : lastFixLon;
  snap.lastLat = lastFixLat;
  snap.lastLon = lastFixLon;
  snap.lastAgeSec = gpsLastAgeSec();
  strlcpy(snap.lastUtc, lastFixUtcStr, sizeof(snap.lastUtc));
  snap.sats = gpsSats();
  snap.hdop = gpsDop();
  snap.riLow = (digitalRead(GSM_RING_PIN) == LOW);
  snap.page = (int)curPage; snap.callSt = (int)callState;
  snap.fallCnt = fallCount; snap.btnCnt = btnPressCount;
  if (callState == CALL_FALL_ALERT) {
    uint32_t d = (uint32_t)max(1, cfg.fallAlertSec) * 1000UL;
    int32_t eS = (int32_t)(now - fallAlertStartMs);
    uint32_t e = (eS < 0) ? 0UL : (uint32_t)eS;
    snap.fallLeft = (e >= d) ? 0 : (int)((d - e + 999) / 1000);
  } else snap.fallLeft = 0;
  int32_t cS = (int32_t)(now - callStartMs);
  snap.callSec = (callState == CALL_OUTGOING || callState == CALL_ACTIVE) ? (cS < 0 ? 0 : (int)(cS / 1000)) : 0;
  strlcpy(snap.lastFall, lastFallStr.c_str(), sizeof(snap.lastFall));
  strlcpy(snap.caller, callerNum.c_str(), sizeof(snap.caller));
  strlcpy(snap.callStat, callStatusMsg.c_str(), sizeof(snap.callStat));
  portEXIT_CRITICAL(&stateMux);
}

// ===================== CORE 0: GSM + GPRS + WIFI AP + WEB SERVER =====================
static String pickApn(const String &op) {
  if (strlen(cfg.apn) > 0 && strcasecmp(cfg.apn, "auto") != 0) return String(cfg.apn);
  String l = op; l.toLowerCase();
  if (l.indexOf("grameen") >= 0 || l.indexOf("gp") >= 0) return "gpinternet";
  if (l.indexOf("banglalink") >= 0 || l.indexOf("bl") >= 0) return "blweb";
  if (l.indexOf("teletalk") >= 0) return "wap";
  return "internet";
}
static String oneLine(String s) { s.replace('\n', ' '); s.trim(); return s; }
static int parseRangeMax(const String &resp, int fb) {
  int d = resp.lastIndexOf('-'); if (d < 0) return fb;
  int v = resp.substring(d + 1).toInt(); return (v > 0) ? v : fb;
}

// Handle unsolicited modem messages such as an incoming ring or a disconnected call.
static void handleGsmUrcLine(const String &raw) {
  String line = raw; line.trim();
  if (!line.length()) return;
  if (line == "RING" || line.startsWith("+CRING:")) {
    if (callState == CALL_IDLE || callState == CALL_FALL_ALERT) {
      callState = CALL_RINGING;
      portENTER_CRITICAL(&stateMux); callStatusMsg = "Incoming"; portEXIT_CRITICAL(&stateMux);
      ringPhase = 0; lastRingBeepMs = 0;
      addEvent(1, "Incoming call");
    }
    lastRingEventMs = millis();
  } else if (line.startsWith("+CLIP:")) {
    int q1 = line.indexOf('"'), q2 = line.indexOf('"', q1 + 1);
    if (q1 >= 0 && q2 > q1) {
      portENTER_CRITICAL(&stateMux); callerNum = line.substring(q1 + 1, q2); portEXIT_CRITICAL(&stateMux);
    }
    if (callState == CALL_IDLE) { callState = CALL_RINGING; ringPhase = 0; lastRingBeepMs = 0; }
    lastRingEventMs = millis();
  } else if (line.startsWith("+CLCC:")) {
    int c1 = line.indexOf(','), c2 = (c1 >= 0) ? line.indexOf(',', c1 + 1) : -1, c3 = (c2 >= 0) ? line.indexOf(',', c2 + 1) : -1;
    int q1 = line.indexOf('"'), q2 = (q1 >= 0) ? line.indexOf('"', q1 + 1) : -1;
    if (q1 >= 0 && q2 > q1) {
      portENTER_CRITICAL(&stateMux); callerNum = line.substring(q1 + 1, q2); portEXIT_CRITICAL(&stateMux);
    }
    if (c2 >= 0 && c3 > c2) {
      int st = line.substring(c2 + 1, c3).toInt();
      if (st == 4 || st == 5) {
        if (callState == CALL_IDLE) { callState = CALL_RINGING; ringPhase = 0; lastRingBeepMs = 0; }
        lastRingEventMs = millis();
      } else if (callState == CALL_OUTGOING) {
        if (st == 0) {
          callState = CALL_ACTIVE; callStartMs = millis();
          portENTER_CRITICAL(&stateMux); callStatusMsg = "Connected"; portEXIT_CRITICAL(&stateMux);
          evBuzzAns = true; addEvent(0, "Call connected");
        } else if (st == 3) { portENTER_CRITICAL(&stateMux); callStatusMsg = "Ringing..."; portEXIT_CRITICAL(&stateMux); }
        else if (st == 2)   { portENTER_CRITICAL(&stateMux); callStatusMsg = "Dialing..."; portEXIT_CRITICAL(&stateMux); }
      }
    }
  } else if (line.indexOf("NO CARRIER") >= 0 || line.indexOf("BUSY") >= 0 ||
             line.indexOf("NO ANSWER") >= 0 || line.indexOf("NO DIALTONE") >= 0) {
    callState = CALL_IDLE; fallDialActive = false;
    portENTER_CRITICAL(&stateMux); callerNum = ""; callStatusMsg = ""; portEXIT_CRITICAL(&stateMux);
    evBuzzDeny = true;
    postToastFromCore0(line.indexOf("BUSY") >= 0 ? "LINE BUSY" : "CALL ENDED", C_AMBER);
    addEvent(0, "Call ended");
  } else if (callState == CALL_OUTGOING && line == "ERROR") {
    callState = CALL_IDLE; fallDialActive = false;
    portENTER_CRITICAL(&stateMux); callerNum = ""; callStatusMsg = ""; portEXIT_CRITICAL(&stateMux);
    evBuzzErr = true; postToastFromCore0("CALL FAILED", C_RED);
  } else if (line == "RDY" || line == "Call Ready" || line == "SMS Ready" ||
             line.indexOf("UNDER-VOLTAGE") >= 0 || line.indexOf("NORMAL POWER DOWN") >= 0) {
    gsmNeedReinit = true; gsmRecCnt++;
    addEvent(1, (String("GSM event: ") + line).c_str());
  }
}

static void scanUrgentUrcs(const String &blk) {
  int st = 0;
  while (st < (int)blk.length()) {
    int nl = blk.indexOf('\n', st); if (nl < 0) nl = blk.length();
    String ln = blk.substring(st, nl); ln.trim();
    if (ln == "RING" || ln.startsWith("+CRING:") || ln.startsWith("+CLIP:") ||
        ln.startsWith("+CLCC:") || ln.indexOf("NO CARRIER") >= 0 || ln == "RDY") {
      handleGsmUrcLine(ln);
    }
    st = nl + 1;
  }
}

static String gsmCmd(const char *cmd, uint32_t waitMs) {
  String pre = "";
  while (gsmSerial.available()) { char c = (char)gsmSerial.read(); if (c != '\r') pre += c; }
  if (pre.length()) scanUrgentUrcs(pre);
  gsmSerial.print(cmd); gsmSerial.print("\r\n");
  String r = ""; uint32_t t0 = millis();
  while (millis() - t0 < waitMs) {
    while (gsmSerial.available()) { char c = (char)gsmSerial.read(); if (c != '\r') r += c; }
    if (r.indexOf("\nOK") >= 0 || r.indexOf("\nERROR") >= 0 || r.startsWith("OK") || r.startsWith("ERROR")) {
      vTaskDelay(pdMS_TO_TICKS(20));
      while (gsmSerial.available()) { char c = (char)gsmSerial.read(); if (c != '\r') r += c; }
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(4));
  }
  r.trim();
  if (r.indexOf("RING") >= 0 || r.indexOf("+CLIP:") >= 0) scanUrgentUrcs(r);
  return r;
}

static void gsmBoostAudio(bool logDiag) {
  if (!gsmOk) return;
  if (logDiag) {
    gsmSpkMax = parseRangeMax(gsmCmd("AT+CLVL=?", 350), 100);
    gsmMicMax = parseRangeMax(gsmCmd("AT+CMIC=?", 350), 15);
    gsmRingerMax = parseRangeMax(gsmCmd("AT+CRSL=?", 350), 100);
  }
  int spk = constrain(cfg.spkVol, 0, gsmSpkMax);
  int mic = constrain(cfg.micGain, 0, gsmMicMax);
  int ch  = (cfg.chfa == 2) ? 2 : 0;
  gsmCmd((String("AT+CHFA=") + ch).c_str(), 300);
  gsmCmd((String("AT+CLVL=") + spk).c_str(), 300);
  gsmCmd((String("AT+CMIC=0,") + mic).c_str(), 300);
  gsmCmd((String("AT+CMIC=1,") + mic).c_str(), 300);
  gsmCmd((String("AT+CRSL=") + gsmRingerMax).c_str(), 300);
  gsmCmd("AT+SIDET=0,0", 300);
  if (logDiag) Serial.printf("[AUDIO] CHFA=%d SPK=%d/%d MIC=%d/%d\n", ch, spk, gsmSpkMax, mic, gsmMicMax);
}

static void gsmParseSapbr(const String &resp) {
  int idx = resp.indexOf("+SAPBR:");
  if (idx < 0) { portENTER_CRITICAL(&stateMux); gsmDataUp = false; gsmIp = ""; portEXIT_CRITICAL(&stateMux); return; }
  int c1 = resp.indexOf(',', idx), c2 = (c1 >= 0) ? resp.indexOf(',', c1 + 1) : -1;
  int st = (c1 >= 0) ? resp.substring(c1 + 1, c2 > c1 ? c2 : resp.length()).toInt() : 3;
  int q1 = resp.indexOf('"', idx), q2 = (q1 >= 0) ? resp.indexOf('"', q1 + 1) : -1;
  String ip = (q1 >= 0 && q2 > q1) ? resp.substring(q1 + 1, q2) : "";
  portENTER_CRITICAL(&stateMux);
  if (st == 1 && ip.length() >= 7 && ip != "0.0.0.0") { gsmDataUp = true; gsmIp = ip; gsmDataNote = "ONLINE"; }
  else { gsmDataUp = false; gsmIp = ""; }
  portEXIT_CRITICAL(&stateMux);
}

static bool simTlsOpen = false; // forward decl for gsmCheckGprs

static String gsmReadIpAddr(uint32_t timeoutMs = 2000) {
  while (gsmSerial.available()) gsmSerial.read();
  gsmSerial.print("AT+CIFSR\r\n");
  String line = "";
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        line.trim();
        if (line.indexOf('.') > 0 && line.indexOf("ERROR") < 0 && line.indexOf("CIFSR") < 0) return line;
        if (line.indexOf("ERROR") >= 0) return "";
        line = "";
      } else if (c >= 32 && c <= 126 && line.length() < 40) line += c;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return "";
}

static String gsmReadIpStatus(uint32_t timeoutMs = 1000) {
  while (gsmSerial.available()) gsmSerial.read();
  gsmSerial.print("AT+CIPSTATUS\r\n");
  String line = "";
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        line.trim();
        if (line.startsWith("STATE:")) return line;
        line = "";
      } else if (c >= 32 && c <= 126 && line.length() < 48) line += c;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return line;
}

static bool gsmTcpIpReady() {
  String st = gsmReadIpStatus(1000);
  return (st.indexOf("CONNECT OK") >= 0 || st.indexOf("IP STATUS") >= 0 ||
          st.indexOf("IP GPRSACT") >= 0 || st.indexOf("TCP CLOSED") >= 0 ||
          st.indexOf("IP PROCESSING") >= 0);
}

static void gsmCheckGprs(bool attach) {
  if (!gsmOk || gsmSim != "READY") {
    portENTER_CRITICAL(&stateMux); gsmGprsAttach = false; gsmDataUp = false; gsmIp = ""; gsmDataNote = gsmOk ? "NO SIM" : "OFF"; portEXIT_CRITICAL(&stateMux);
    return;
  }
  // Keep live TLS session intact if already connected & online
  if (simTlsOpen && gsmDataUp) return;

  String op = gsmCmd("AT+COPS?", 450);
  int oq1 = op.indexOf('"'), oq2 = (oq1 >= 0) ? op.indexOf('"', oq1 + 1) : -1;
  String opName = (oq1 >= 0 && oq2 > oq1) ? op.substring(oq1 + 1, oq2) : gsmOperator;
  String apn = pickApn(opName);
  String ga = gsmCmd("AT+CGATT?", 400);
  int gi = ga.indexOf("+CGATT:");
  bool att = (gi >= 0 && ga.substring(gi + 7).toInt() == 1);
  portENTER_CRITICAL(&stateMux); gsmOperator = opName; gsmApn = apn; gsmGprsAttach = att; portEXIT_CRITICAL(&stateMux);

  if (gsmTcpIpReady()) {
    String ip = gsmReadIpAddr(1200);
    if (ip.length() >= 7 && ip != "0.0.0.0") {
      portENTER_CRITICAL(&stateMux); gsmDataUp = true; gsmIp = ip; gsmDataNote = "ONLINE"; portEXIT_CRITICAL(&stateMux);
      return;
    }
  }
  if (!gsmRegOk) { portENTER_CRITICAL(&stateMux); gsmDataUp = false; gsmIp = ""; gsmDataNote = "NO NET"; portEXIT_CRITICAL(&stateMux); return; }
  portENTER_CRITICAL(&stateMux); gsmDataUp = false; gsmIp = ""; gsmDataNote = att ? "ATTACH" : "IDLE"; portEXIT_CRITICAL(&stateMux);

  if (attach) {
    if (!att) att = gsmCmd("AT+CGATT=1", 2500).indexOf("OK") >= 0;
    gsmCmd("AT+CIPSHUT", 2500);
    gsmCmd("AT+CIPMUX=0", 400);
    gsmCmd("AT+CIPRXGET=1", 400);
    gsmCmd((String("AT+CSTT=\"") + apn + "\",\"\",\"\"").c_str(), 1200);
    String ci = gsmCmd("AT+CIICR", 16000);
    String ip = (ci.indexOf("OK") >= 0) ? gsmReadIpAddr(2000) : "";
    portENTER_CRITICAL(&stateMux);
    gsmGprsAttach = att;
    if (ip.length() >= 7 && ip != "0.0.0.0") { gsmDataUp = true; gsmIp = ip; gsmDataNote = "ONLINE"; }
    else { gsmDataUp = false; gsmIp = ""; gsmDataNote = att ? "NO IP" : "ERR"; }
    portEXIT_CRITICAL(&stateMux);
    if (gsmDataUp) addEvent(0, (String("Data ONLINE ") + gsmIp).c_str());
  }
}

static void gsmRefreshQuick(bool force = false) {
  if (!gsmOk || (!force && callState != CALL_IDLE)) return;
  if (gsmCmd("AT", 300).indexOf("OK") < 0) {
    if (++gsmFailStreak >= 2) { gsmFailStreak = 0; gsmOk = false; gsmDataUp = false; gsmNeedReinit = true; gsmRecCnt++; }
    return;
  }
  gsmFailStreak = 0;
  String s = gsmCmd("AT+CPIN?", 400);
  String sim = (s.indexOf("READY") >= 0) ? "READY" : (s.indexOf("ERROR") >= 0 ? "NO SIM" : "WAIT");
  String q = gsmCmd("AT+CSQ", 350);
  int idx = q.indexOf("+CSQ:"); int rssi = (idx >= 0) ? q.substring(idx + 5).toInt() : -1;
  String rg = gsmCmd("AT+CREG?", 350);
  int ci = rg.indexOf(','); int st = (ci >= 0) ? rg.substring(ci + 1).toInt() : 0;
  String cb = gsmCmd("AT+CBC", 350);
  int b1 = cb.indexOf(','), b2 = (b1 >= 0) ? cb.indexOf(',', b1 + 1) : -1;
  int mv = (b2 >= 0) ? cb.substring(b2 + 1).toInt() : 0;
  portENTER_CRITICAL(&stateMux);
  gsmSim = sim; gsmSimReady = (sim == "READY"); gsmRssi = rssi; gsmRegOk = (st == 1 || st == 5);
  gsmCreg = (st == 1) ? "HOME" : (st == 5 ? "ROAM" : (st == 2 ? "SEARCH" : "NONE"));
  gsmBattMv = mv;
  portEXIT_CRITICAL(&stateMux);
}

static bool tryGsmBaud(int rx, int tx, uint32_t baud) {
  gsmSerial.end(); gsmSerial.setRxBufferSize(2048); gsmSerial.begin(baud, SERIAL_8N1, rx, tx); vTaskDelay(pdMS_TO_TICKS(50));
  for (int i = 0; i < 2; i++) { if (gsmCmd("AT", 400).indexOf("OK") >= 0) return true; vTaskDelay(pdMS_TO_TICKS(50)); }
  return false;
}

static void gsmFullCheck(bool tryData) {
  bool ok = false, swp = false; int rx = GSM_RX_PIN, tx = GSM_TX_PIN; uint32_t bd = 9600;
  if (tryGsmBaud(GSM_RX_PIN, GSM_TX_PIN, 9600)) ok = true;
  else if (tryGsmBaud(GSM_RX_PIN, GSM_TX_PIN, 115200)) { ok = true; bd = 115200; }
  else if (tryGsmBaud(GSM_TX_PIN, GSM_RX_PIN, 9600)) { ok = true; swp = true; rx = GSM_TX_PIN; tx = GSM_RX_PIN; }
  portENTER_CRITICAL(&stateMux); gsmOk = ok; gsmSwapped = swp; gsmRxAct = rx; gsmTxAct = tx; gsmBaud = bd; portEXIT_CRITICAL(&stateMux);
  if (ok) {
    gsmCmd("ATE0", 300); gsmCmd("AT+IPR=9600", 300); gsmCmd("AT+CLIP=1", 300);
    gsmBoostAudio(true);
    gsmRefreshQuick(true); // force even during an active dial attempt!
    if (tryData) gsmCheckGprs(true);
    Serial.printf("[GSM] OK @%lu sim=%s op=%s csq=%d reg=%s data=%s ip=%s\n",
                  (unsigned long)bd, gsmSim.c_str(), gsmOperator.c_str(), gsmRssi, gsmCreg.c_str(), gsmDataNote.c_str(), gsmIp.c_str());
  } else {
    gsmSerial.end(); gsmSerial.begin(9600, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
    portENTER_CRITICAL(&stateMux); gsmDataNote = "OFF"; portEXIT_CRITICAL(&stateMux);
  }
}

static void gsmSendSosSms() {
  if (!gsmOk || gsmSim != "READY") return;
  // Never run AT+CMGS during an active/dialing call — SMS+ATD collision locks SIM800L UART2!
  TelemetrySnap sc; portENTER_CRITICAL(&stateMux); sc = snap; portEXIT_CRITICAL(&stateMux);
  if (gsmCmd("AT+CMGF=1", 450).indexOf("OK") < 0) return;
  while (gsmSerial.available()) gsmSerial.read();
  gsmSerial.print("AT+CMGS=\""); gsmSerial.print(cfg.sos); gsmSerial.print("\"\r\n");
  // Wait strictly for '>' prompt; if rejected/timed out, send ESC (0x1B) to exit cleanly!
  bool gotPrompt = false;
  uint32_t t0 = millis();
  while (millis() - t0 < 2000UL) {
    if (reqHangup) { gsmSerial.write(27); vTaskDelay(pdMS_TO_TICKS(100)); return; }
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '>') { gotPrompt = true; break; }
    }
    if (gotPrompt) break;
    vTaskDelay(pdMS_TO_TICKS(15));
  }
  if (!gotPrompt) {
    gsmSerial.write(27); // ESC exits any stuck SMS prompt
    vTaskDelay(pdMS_TO_TICKS(120));
    addTrace("SMS_ABORT no_prompt");
    return;
  }
  gsmSerial.print("SOS ALERT! "); gsmSerial.print(cfg.wearer);
  if (sc.gpsFix || sc.gpsLast) {
    gsmSerial.print(sc.gpsFix ? " LIVE " : " LAST ");
    gsmSerial.print("https://maps.google.com/?q="); gsmSerial.print(sc.lat, 5); gsmSerial.print(","); gsmSerial.print(sc.lon, 5);
  } else { gsmSerial.print(" Temp:"); gsmSerial.print(isnan(sc.tempC) ? 0 : sc.tempC, 1); gsmSerial.print("C"); }
  gsmSerial.write(26); // Ctrl+Z
  String sr = "";
  t0 = millis();
  while (millis() - t0 < 4500UL) {
    if (reqHangup) break;
    while (gsmSerial.available()) { char c = (char)gsmSerial.read(); if (c != '\r') sr += c; }
    if (sr.indexOf("+CMGS:") >= 0 || sr.indexOf("ERROR") >= 0) break;
    vTaskDelay(pdMS_TO_TICKS(25));
  }
  addTrace("SMS_DONE %s", oneLine(sr).c_str());
  addEvent(2, sr.indexOf("+CMGS:") >= 0 ? "SOS SMS sent" : "SOS SMS fail");
}

static bool gsmModemHasCall(String &clccOut, String &cpasOut) {
  clccOut = gsmCmd("AT+CLCC", 600);
  cpasOut = gsmCmd("AT+CPAS", 450);
  bool hasClcc = (clccOut.indexOf("+CLCC:") >= 0);
  int pi = cpasOut.indexOf("+CPAS:");
  int st = (pi >= 0) ? cpasOut.substring(pi + 6).toInt() : -1;
  // +CPAS: 3 = ringing, 4 = call in progress (catches dialing/alerting even before +CLCC populates!)
  return hasClcc || st == 3 || st == 4;
}

static void gsmDumpInfo() {
  Serial.println("=== SIM800L DIAGNOSTICS ===");
  Serial.printf("  cached: gsmOk=%d baud=%lu rx=%d tx=%d callState=%d\n",
                (int)gsmOk, (unsigned long)gsmBaud, gsmRxAct, gsmTxAct, (int)callState);
  const char *cmds[] = { "AT", "AT+GMR", "AT+CBC", "AT+CSQ", "AT+CREG?", "AT+IPR?", "AT+IFC?", "AT+CSCLK?", "AT+CPAS", "AT+CLCC", "AT+CGATT?", "AT+SAPBR=2,1" };
  for (size_t i = 0; i < sizeof(cmds)/sizeof(cmds[0]); i++) {
    String r = gsmCmd(cmds[i], 500);
    Serial.printf("  %-12s -> %s (len=%d)\n", cmds[i], oneLine(r).c_str(), (int)r.length());
  }
  Serial.println("=== END SIM800L DIAGNOSTICS ===");
}

static void gsmReopenUart2() {
  gsmSerial.end();
  vTaskDelay(pdMS_TO_TICKS(25));
  gsmSerial.setRxBufferSize(2048);
  gsmSerial.begin(gsmBaud, SERIAL_8N1, gsmRxAct, gsmTxAct);
  vTaskDelay(pdMS_TO_TICKS(60));
  while (gsmSerial.available()) gsmSerial.read();
}

static void gsmKillCallOnce(String &chupR, String &athR) {
  while (gsmSerial.available()) gsmSerial.read();
  // Send ATH FIRST (exact command that worked before on this module!)
  athR = gsmCmd("ATH", 700);
  if (athR.indexOf("OK") >= 0) {
    chupR = "SKIP";
    return;
  }
  // If ATH returned 0 bytes, send ESC (0x1B) in case modem is stuck in AT+CMGS SMS prompt!
  if (athR.length() == 0) {
    gsmSerial.write(27);
    vTaskDelay(pdMS_TO_TICKS(100));
    while (gsmSerial.available()) gsmSerial.read();
    athR = gsmCmd("ATH", 700);
    if (athR.indexOf("OK") >= 0) { chupR = "ESC+OK"; return; }
  }
  // Next try AT+CHUP (no premature UART2 reopen!)
  vTaskDelay(pdMS_TO_TICKS(80));
  chupR = gsmCmd("AT+CHUP", 700);
  if (athR.length() == 0 && chupR.length() == 0) {
    gsmReopenUart2();
    gsmCmd("AT", 250);
    athR = gsmCmd("ATH", 700);
    if (athR.indexOf("OK") < 0) chupR = gsmCmd("AT+CHUP", 700);
  }
}

static void gsmExecHangup() {
  // Always attempt hangup on UART2 even if cached gsmOk dipped during a power sag!
  reqDialSos = false;
  reqSmsSos = false;
  fallDialActive = false;
  hangupGuardUntilMs = millis() + 15000UL; // keep watching & killing stray 2G call setup for 15s!
  bool ended = false;
  String chupR, athR, clccR, cpasR;
  for (int attempt = 1; attempt <= 6; attempt++) {
    gsmKillCallOnce(chupR, athR);
    bool noResp = (chupR.length() == 0 && athR.length() == 0);
    if (noResp) {
      // Try alternate baud briefly in case auto-baud SIM800L slipped
      uint32_t alt = (gsmBaud == 9600) ? 115200 : 9600;
      gsmSerial.end(); vTaskDelay(pdMS_TO_TICKS(20));
      gsmSerial.begin(alt, SERIAL_8N1, gsmRxAct, gsmTxAct); vTaskDelay(pdMS_TO_TICKS(50));
      String aR = gsmCmd("AT", 250);
      if (aR.indexOf("OK") >= 0) {
        gsmCmd("AT+CHUP", 600);
        gsmCmd("ATH", 600);
        gsmBaud = alt;
        chupR = "ALT_OK";
      } else {
        gsmSerial.end(); vTaskDelay(pdMS_TO_TICKS(20));
        gsmSerial.begin(gsmBaud, SERIAL_8N1, gsmRxAct, gsmTxAct); vTaskDelay(pdMS_TO_TICKS(50));
      }
    }
    bool busy = gsmModemHasCall(clccR, cpasR);
    addTrace("HUP#%d ch=%s ath=%s cp=%s b=%d",
             attempt, oneLine(chupR).c_str(), oneLine(athR).c_str(), oneLine(cpasR).c_str(), (int)busy);
    if (!busy && (chupR.indexOf("OK") >= 0 || athR.indexOf("OK") >= 0 || cpasR.indexOf("+CPAS: 0") >= 0)) {
      ended = true;
      break;
    }
    if (busy) {
      gsmCmd("ATH0", 500);
      gsmCmd("AT+CHLD=0", 500);
    }
    vTaskDelay(pdMS_TO_TICKS(180));
  }
  callState = CALL_IDLE;
  portENTER_CRITICAL(&stateMux); callerNum = ""; callStatusMsg = ""; portEXIT_CRITICAL(&stateMux);
  evBuzzDeny = true;
  addEvent(0, ended ? "Call ended" : "Call hangup retry armed");
}

// Check the SIM and cancellation flags before sending the dial command to the modem.
static void gsmExecDial() {
  bool wasCancelled = [&]() {
    return reqHangup || reqCancelFall || callState != CALL_OUTGOING ||
           (fallDialActive && lastFallCancelMs != 0 && millis() - lastFallCancelMs < 3500UL);
  }();
  if (wasCancelled) {
    Serial.println("[CALL] Dial aborted before start");
    return;
  }
  if (!gsmOk) gsmFullCheck(false);
  if (!gsmOk) {
    callState = CALL_IDLE; evBuzzErr = true;
    postToastFromCore0("GSM OFFLINE", C_RED);
    addEvent(2, "Call fail: GSM off");
    return;
  }
  // Always check SIM readiness fresh (abort promptly if user cancels mid-check!)
  String simResp = "";
  for (int i = 0; i < 3; i++) {
    if (reqHangup || reqCancelFall || callState != CALL_OUTGOING) {
      Serial.println("[CALL] Dial aborted during SIM check");
      return;
    }
    simResp = gsmCmd("AT+CPIN?", 450);
    if (simResp.indexOf("READY") >= 0) break;
    if (simResp.indexOf("ERROR") >= 0) break;
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  bool simOk = (simResp.indexOf("READY") >= 0);
  portENTER_CRITICAL(&stateMux);
  gsmSim = simOk ? "READY" : (simResp.indexOf("ERROR") >= 0 ? "NO SIM" : "WAIT");
  gsmSimReady = simOk;
  portEXIT_CRITICAL(&stateMux);
  if (!simOk) {
    callState = CALL_IDLE; evBuzzErr = true;
    postToastFromCore0("NO SIM CARD", C_RED);
    addEvent(2, "Call fail: NO SIM");
    Serial.printf("[CALL] ABORT simResp=%s\n", oneLine(simResp).c_str());
    return;
  }
  gsmBoostAudio(false);
  // Final cancel check right before ATD so a press during SIM/audio setup NEVER dials!
  if (reqHangup || reqCancelFall || callState != CALL_OUTGOING) {
    Serial.println("[CALL] Dial aborted right before ATD");
    return;
  }
  String dialCmd = String("ATD") + cfg.sos + ";";
  addTrace("ATD_SEND st=%d f=%d ca=%lu", (int)callState, (int)fallDialActive,
           lastFallCancelMs ? (unsigned long)(millis() - lastFallCancelMs) : 999999UL);
  String dr = gsmCmd(dialCmd.c_str(), 2000);
  addTrace("ATD_RESP %s", oneLine(dr).c_str());
  if (reqHangup || reqCancelFall || callState == CALL_IDLE) {
    Serial.println("[CALL] Cancel raced with ATD -> hanging up immediately!");
    gsmExecHangup();
    reqHangup = false;
    return;
  }
  if (dr.indexOf("ERROR") >= 0 || dr.indexOf("NO CARRIER") >= 0) {
    callState = CALL_IDLE; evBuzzErr = true;
    postToastFromCore0("DIAL FAILED", C_RED);
    addEvent(2, "Call fail: ATD ERR");
  }
}

// ===================== TELEGRAM BOT & CHANNEL ALERTS (SIM800L DIRECT TLS 1.2, Core 0) =====================
// Uses ESP32 native mbedTLS over SIM800L raw TCP (AT+CIPSTART/CIPSEND/CIPRXGET).
// Zero Wi-Fi uplink, zero relay server, full keep-alive TLS 1.2, instant preemption for calls/hangup!
static bool tgConfigured(const WatchConfig &c) {
  return c.tgEn && strlen(c.tgToken) > 10 && strlen(c.tgChatId) > 2;
}

static void tgSetStat(const char *s, const char *via = nullptr) {
  portENTER_CRITICAL(&stateMux);
  tgStatMsg = s;
  if (via) tgLastVia = via;
  portEXIT_CRITICAL(&stateMux);
}

static String tgBuildUrl(const WatchConfig &c, const char *method, bool forceDirect = false) {
  (void)forceDirect;
  return String("/bot") + c.tgToken + "/" + method;
}

static mbedtls_ssl_context      simSsl;
static mbedtls_ssl_config       simSslConf;
static mbedtls_ctr_drbg_context simDrbg;
static mbedtls_entropy_context  simEntropy;
static bool     simTlsInitDone = false;
static bool     simTcpOpen = false;
static bool     simTlsAllowAlert = false;
static uint32_t simTlsLastActMs = 0;
static uint8_t  simRxBuf[2048];
static size_t   simRxHead = 0, simRxTail = 0;

static size_t simRxAvail() { return (simRxTail >= simRxHead) ? (simRxTail - simRxHead) : 0; }
static void   simRxReset() { simRxHead = simRxTail = 0; }

static bool simShouldYield() {
  if (reqHangup || reqDialSos || callState == CALL_OUTGOING || callState == CALL_ACTIVE || callState == CALL_RINGING) return true;
  if (!simTlsAllowAlert && callState == CALL_FALL_ALERT) return true;
  return false;
}

static void simTlsClose(bool closeSocket = true) {
  if (simTlsOpen) {
    mbedtls_ssl_session_reset(&simSsl);
    simTlsOpen = false;
  }
  simRxReset();
  if (closeSocket && simTcpOpen) {
    simTcpOpen = false;
    gsmCmd("AT+CIPCLOSE=1", 1200);
  } else {
    simTcpOpen = false;
  }
}

static bool simReadLineTimeout(String &out, uint32_t timeoutMs) {
  out = "";
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (simShouldYield()) return false;
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        if (out.indexOf("RING") >= 0 || out.indexOf("+CLIP:") >= 0) {
          String urc = out; urc.trim();
          handleGsmUrcLine(urc);
        }
        return true;
      }
      out += c;
      if (out.length() > 160) return true;
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return false;
}

static bool simWaitPrompt(uint32_t timeoutMs) {
  String s;
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (simShouldYield()) return false;
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '>') return true;
      s += c;
      if (s.indexOf("RING") >= 0 || s.indexOf("+CLIP:") >= 0) { handleGsmUrcLine(s); return false; }
      if (s.indexOf("ERROR") >= 0 || s.indexOf("CLOSED") >= 0) return false;
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return false;
}

static int simBioSend(void *ctx, const unsigned char *buf, size_t len) {
  (void)ctx;
  if (!simTcpOpen || simShouldYield()) return MBEDTLS_ERR_SSL_CONN_EOF;
  size_t sent = 0;
  while (sent < len) {
    if (simShouldYield()) return MBEDTLS_ERR_SSL_CONN_EOF;
    size_t chunk = min(len - sent, (size_t)1024);
    while (gsmSerial.available()) gsmSerial.read();
    gsmSerial.printf("AT+CIPSEND=%u\r\n", (unsigned)chunk);
    if (!simWaitPrompt(5000)) { simTcpOpen = false; return MBEDTLS_ERR_SSL_INTERNAL_ERROR; }
    gsmSerial.write(buf + sent, chunk);
    String r;
    uint32_t t0 = millis();
    bool ok = false;
    while (millis() - t0 < 12000) {
      if (simShouldYield()) { simTcpOpen = false; return MBEDTLS_ERR_SSL_CONN_EOF; }
      while (gsmSerial.available()) r += (char)gsmSerial.read();
      if (r.indexOf("SEND OK") >= 0) { ok = true; break; }
      if (r.indexOf("SEND FAIL") >= 0 || r.indexOf("CLOSED") >= 0 || r.indexOf("ERROR") >= 0) break;
      vTaskDelay(pdMS_TO_TICKS(4));
    }
    if (!ok) { simTcpOpen = false; return MBEDTLS_ERR_SSL_INTERNAL_ERROR; }
    sent += chunk;
    simTlsLastActMs = millis();
  }
  return (int)sent;
}

static int simPollTcpRx() {
  if (!simTcpOpen || simShouldYield()) return -1;
  if (simRxHead > 0) {
    size_t av = simRxAvail();
    if (av > 0) memmove(simRxBuf, simRxBuf + simRxHead, av);
    simRxHead = 0; simRxTail = av;
  }
  size_t space = sizeof(simRxBuf) - simRxTail;
  if (space < 64) return (int)simRxAvail();
  size_t want = min(space, (size_t)1024);

  while (gsmSerial.available()) gsmSerial.read();
  gsmSerial.printf("AT+CIPRXGET=2,%u\r\n", (unsigned)want);

  uint32_t t0 = millis();
  String ln;
  int rlen = -99;
  while (millis() - t0 < 3500) {
    if (!simReadLineTimeout(ln, 1200)) { if (simShouldYield()) return -1; continue; }
    ln.trim();
    if (!ln.length()) continue;
    if (ln.startsWith("+CIPRXGET: 2,")) {
      int c1 = ln.indexOf(','), c2 = ln.indexOf(',', c1 + 1);
      if (c1 >= 0 && c2 > c1) rlen = ln.substring(c1 + 1, c2).toInt();
      break;
    }
    if (ln.indexOf("CLOSED") >= 0 || ln.indexOf("PDP DEACT") >= 0) { simTcpOpen = false; return -1; }
    if (ln.indexOf("ERROR") >= 0) return -2;
  }
  if (rlen < 0) return 0;
  if (rlen == 0) {
    String tail; uint32_t te = millis();
    while (millis() - te < 300) {
      if (simReadLineTimeout(tail, 150) && tail.indexOf("OK") >= 0) break;
    }
    return 0;
  }
  if ((size_t)rlen > space) rlen = (int)space;
  size_t got = 0;
  uint32_t tb = millis();
  while (got < (size_t)rlen && millis() - tb < 5000) {
    if (simShouldYield()) return -1;
    int a = gsmSerial.available();
    if (a > 0) got += gsmSerial.readBytes(simRxBuf + simRxTail + got, min(a, (int)((size_t)rlen - got)));
    else vTaskDelay(pdMS_TO_TICKS(2));
  }
  simRxTail += got;
  uint32_t te = millis();
  while (millis() - te < 250) {
    if (gsmSerial.available()) { if ((char)gsmSerial.read() == 'K') break; }
    else vTaskDelay(pdMS_TO_TICKS(2));
  }
  simTlsLastActMs = millis();
  return (int)got;
}

static int simBioRecv(void *ctx, unsigned char *buf, size_t len) {
  (void)ctx;
  if (simRxAvail() > 0) {
    size_t n = min(len, simRxAvail());
    memcpy(buf, simRxBuf + simRxHead, n);
    simRxHead += n;
    if (simRxHead == simRxTail) simRxReset();
    return (int)n;
  }
  if (!simTcpOpen || simShouldYield()) return MBEDTLS_ERR_SSL_CONN_EOF;
  int r = simPollTcpRx();
  if (r < 0) return MBEDTLS_ERR_SSL_CONN_EOF;
  if (r > 0 && simRxAvail() > 0) {
    size_t n = min(len, simRxAvail());
    memcpy(buf, simRxBuf + simRxHead, n);
    simRxHead += n;
    if (simRxHead == simRxTail) simRxReset();
    return (int)n;
  }
  vTaskDelay(pdMS_TO_TICKS(20));
  return MBEDTLS_ERR_SSL_WANT_READ;
}

static bool simTlsEnsureConnected() {
  if (simTlsOpen && simTcpOpen && (millis() - simTlsLastActMs) < 300000UL) return true;
  simTlsClose(true);
  if (simShouldYield()) { Serial.printf("[TG-TLS] yield before connect (ring=%d call=%d)\n", (int)(digitalRead(GSM_RING_PIN)==LOW), (int)callState); return false; }

  if (!simTlsInitDone) {
    mbedtls_ssl_init(&simSsl);
    mbedtls_ssl_config_init(&simSslConf);
    mbedtls_ctr_drbg_init(&simDrbg);
    mbedtls_entropy_init(&simEntropy);
    const char *pers = "hv_sim_tls";
    int ir;
    if ((ir = mbedtls_ctr_drbg_seed(&simDrbg, mbedtls_entropy_func, &simEntropy, (const unsigned char*)pers, strlen(pers))) != 0) { Serial.printf("[TG-TLS] seed err -0x%x\n", -ir); return false; }
    if ((ir = mbedtls_ssl_config_defaults(&simSslConf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) != 0) { Serial.printf("[TG-TLS] cfg err -0x%x\n", -ir); return false; }
    mbedtls_ssl_conf_authmode(&simSslConf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&simSslConf, mbedtls_ctr_drbg_random, &simDrbg);
    if ((ir = mbedtls_ssl_setup(&simSsl, &simSslConf)) != 0) { Serial.printf("[TG-TLS] setup err -0x%x\n", -ir); return false; }
    if ((ir = mbedtls_ssl_set_hostname(&simSsl, "api.telegram.org")) != 0) { Serial.printf("[TG-TLS] sni err -0x%x\n", -ir); return false; }
    mbedtls_ssl_set_bio(&simSsl, nullptr, simBioSend, simBioRecv, nullptr);
    simTlsInitDone = true;
  }

  // Check SIM800L TCP state FIRST (never send CIPMUX/CIPRXGET on an already-active IP STATUS!)
  String st = gsmReadIpStatus(1000);
  if (st.indexOf("CONNECT OK") >= 0 || st.indexOf("CLOSING") >= 0 || st.indexOf("CONNECTING") >= 0) {
    gsmCmd("AT+CIPCLOSE=1", 1200);
    st = gsmReadIpStatus(900);
  }
  if (st.indexOf("IP GPRSACT") >= 0) {
    gsmReadIpAddr(1200); // advances IP GPRSACT -> IP STATUS!
    st = gsmReadIpStatus(900);
  }
  if (st.indexOf("IP STATUS") < 0 && st.indexOf("TCP CLOSED") < 0) {
    Serial.printf("[TG-TLS] state='%s' -> bringing up GPRS\n", st.c_str());
    gsmCheckGprs(true);
    if (!gsmDataUp) { tgSetStat("NO DATA", "SIM TLS1.2"); return false; }
    st = gsmReadIpStatus(900);
  }

  while (gsmSerial.available()) gsmSerial.read();
  gsmSerial.print("AT+CIPSTART=\"TCP\",\"api.telegram.org\",\"443\"\r\n");
  String cr = "";
  uint32_t t0 = millis();
  while (millis() - t0 < 16000UL) {
    if (simShouldYield()) { Serial.println("[TG-TLS] yield during CIPSTART"); gsmCmd("AT+CIPCLOSE=1", 800); return false; }
    while (gsmSerial.available()) cr += (char)gsmSerial.read();
    if (cr.indexOf("CONNECT OK") >= 0 || cr.indexOf("ALREADY CONNECT") >= 0) { simTcpOpen = true; break; }
    if (cr.indexOf("CONNECT FAIL") >= 0 || cr.indexOf("ERROR") >= 0 || cr.indexOf("CLOSED") >= 0) break;
    vTaskDelay(pdMS_TO_TICKS(15));
  }
  if (!simTcpOpen) {
    Serial.printf("[TG-TLS] TCP connect fail (state='%s'): %s\n", st.c_str(), oneLine(cr).c_str());
    // Reset stuck PDP/TCP state cleanly so next retry succeeds
    gsmCmd("AT+CIPSHUT", 2000);
    portENTER_CRITICAL(&stateMux); gsmDataUp = false; gsmIp = ""; gsmDataNote = "RESET"; portEXIT_CRITICAL(&stateMux);
    tgSetStat("TCP ERR", "SIM TLS1.2");
    return false;
  }
  simRxReset();
  mbedtls_ssl_session_reset(&simSsl);
  mbedtls_ssl_set_hostname(&simSsl, "api.telegram.org");

  uint32_t th = millis();
  int ret;
  while ((ret = mbedtls_ssl_handshake(&simSsl)) != 0) {
    if (simShouldYield()) { Serial.println("[TG-TLS] yield during handshake"); simTlsClose(true); return false; }
    if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
      Serial.printf("[TG-TLS] Handshake err -0x%x\n", -ret);
      simTlsClose(true);
      tgSetStat("TLS ERR", "SIM TLS1.2");
      return false;
    }
    if (millis() - th > 30000UL) {
      Serial.println("[TG-TLS] Handshake timeout");
      simTlsClose(true);
      tgSetStat("TLS TIMEOUT", "SIM TLS1.2");
      return false;
    }
  }
  simTlsOpen = true;
  simTlsLastActMs = millis();
  Serial.printf("[TG-TLS] Connected TLS %s in %lu ms (heap=%u)\n",
                mbedtls_ssl_get_version(&simSsl), (unsigned long)(millis() - th), (unsigned)ESP.getFreeHeap());
  return true;
}

static int simTlsHttpOnce(const String &path, bool isPost, const String &body, String &respOut) {
  if (!simTlsEnsureConnected()) return -3;
  String req = String(isPost ? "POST " : "GET ") + path + " HTTP/1.1\r\n"
             + "Host: api.telegram.org\r\nConnection: keep-alive\r\n";
  if (isPost) req += "Content-Type: application/json\r\nContent-Length: " + String(body.length()) + "\r\n\r\n" + body;
  else req += "\r\n";

  uint32_t t0 = millis();
  size_t off = 0;
  while (off < req.length()) {
    if (simShouldYield()) { simTlsClose(true); return -1; }
    int r = mbedtls_ssl_write(&simSsl, (const unsigned char*)req.c_str() + off, req.length() - off);
    if (r > 0) off += r;
    else if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) { simTlsClose(true); return -4; }
    if (millis() - t0 > 18000UL) { simTlsClose(true); return -5; }
  }

  String raw;
  raw.reserve(1024);
  uint8_t tmp[256];
  int contentLen = -1, hdrEnd = -1, httpCode = -6;
  uint32_t lastByte = millis();
  while (millis() - t0 < 22000UL) {
    if (simShouldYield()) { simTlsClose(true); return -1; }
    int r = mbedtls_ssl_read(&simSsl, tmp, sizeof(tmp) - 1);
    if (r > 0) {
      tmp[r] = 0;
      if (raw.length() < 4096) raw += (char*)tmp;
      lastByte = millis();
      if (hdrEnd < 0) {
        hdrEnd = raw.indexOf("\r\n\r\n");
        if (hdrEnd >= 0) {
          int sp1 = raw.indexOf(' ');
          if (sp1 > 0) httpCode = raw.substring(sp1 + 1, sp1 + 4).toInt();
          String hdr = raw.substring(0, hdrEnd); hdr.toLowerCase();
          int ci = hdr.indexOf("content-length:");
          if (ci >= 0) contentLen = hdr.substring(ci + 15).toInt();
          if (hdr.indexOf("connection: close") >= 0) simTlsLastActMs = 0;
        }
      }
      if (hdrEnd >= 0 && contentLen >= 0 && (int)raw.length() >= hdrEnd + 4 + contentLen) break;
    } else if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
      if (hdrEnd >= 0 && contentLen < 0 && millis() - lastByte > 1200) break;
    } else {
      simTlsClose(true);
      if (hdrEnd < 0) return -7;
      break;
    }
  }
  if (hdrEnd >= 0) {
    String b = raw.substring(hdrEnd + 4);
    int j1 = b.indexOf('{'), j2 = b.lastIndexOf('}');
    if (j1 >= 0 && j2 > j1) respOut = b.substring(j1, j2 + 1);
    else respOut = b;
  }
  if (simTlsLastActMs == 0) simTlsClose(true);
  else simTlsLastActMs = millis();
  return httpCode;
}

static int tgHttpAction(const String &path, bool isPost, const String &body, String &respOut, bool allowDuringAlert = false) {
  respOut = "";
  simTlsAllowAlert = allowDuringAlert;
  if (simShouldYield()) { tgSetStat("CALL BUSY", "SIM TLS1.2"); return -1; }
  if (!gsmOk || !gsmDataUp) { tgSetStat(gsmOk ? "NO DATA" : "OFFLINE", "SIM TLS1.2"); return -2; }

  uint32_t tReq = millis();
  int httpCode = simTlsHttpOnce(path, isPost, body, respOut);
  // If a stale keep-alive socket closed or PDP needed reset, retry cleanly once!
  if (httpCode < -2 && !simShouldYield()) {
    respOut = "";
    if (!gsmDataUp) gsmCheckGprs(true);
    httpCode = simTlsHttpOnce(path, isPost, body, respOut);
  }
  if (httpCode == 200) {
    tgSetStat("GSM OK", "SIM TLS1.2");
    tgSentCnt++;
    tgBackoffUntilMs = 0;
  } else if (httpCode > 0) {
    char sb[24]; snprintf(sb, sizeof(sb), "HTTP %d", httpCode);
    tgSetStat(sb, "SIM TLS1.2");
    tgFailCnt++;
  } else if (httpCode != -1) {
    tgFailCnt++;
    tgBackoffUntilMs = millis() + 20000UL;
  }
  Serial.printf("[TG-SIM] %s -> HTTP %d len=%u %lums (%s)\n",
                isPost ? "POST" : "GET", httpCode, (unsigned)respOut.length(),
                (unsigned long)(millis() - tReq), tgStatMsg.c_str());
  return httpCode;
}

static void tgAddInlineMenu(JsonObject doc) {
  JsonObject rm = doc["reply_markup"].to<JsonObject>();
  JsonArray kb = rm["inline_keyboard"].to<JsonArray>();
  JsonArray r1 = kb.add<JsonArray>();
  { JsonObject b = r1.add<JsonObject>(); b["text"] = "📊 Full Stats"; b["callback_data"] = "status"; }
  { JsonObject b = r1.add<JsonObject>(); b["text"] = "❤️ Vitals";     b["callback_data"] = "vitals"; }
  JsonArray r2 = kb.add<JsonArray>();
  { JsonObject b = r2.add<JsonObject>(); b["text"] = "📍 Location";   b["callback_data"] = "location"; }
  { JsonObject b = r2.add<JsonObject>(); b["text"] = "🧍 Fall/Bed";   b["callback_data"] = "fall"; }
  JsonArray r3 = kb.add<JsonArray>();
  { JsonObject b = r3.add<JsonObject>(); b["text"] = "📶 Network";    b["callback_data"] = "network"; }
  { JsonObject b = r3.add<JsonObject>(); b["text"] = "📞 SOS Call";   b["callback_data"] = "sos"; }
  JsonArray r4 = kb.add<JsonArray>();
  { JsonObject b = r4.add<JsonObject>(); b["text"] = "🛑 Cancel/End"; b["callback_data"] = "cancel"; }
  { JsonObject b = r4.add<JsonObject>(); b["text"] = "🔄 Refresh";    b["callback_data"] = "status"; }
}

static String tgFmtStats(const char *mode, const char *alertReason = nullptr) {
  TelemetrySnap sc; WatchConfig cc;
  String opC, regC, simC, ipC; int csqC, mvC;
  portENTER_CRITICAL(&stateMux);
  sc = snap; cc = cfg;
  opC = gsmOperator; regC = gsmCreg; simC = gsmSim; ipC = gsmIp; csqC = gsmRssi; mvC = gsmBattMv;
  portEXIT_CRITICAL(&stateMux);

  const char *pName = (sc.posture == 3) ? "🚨 FALL DETECT" : (sc.posture == 2 ? "🛏 LAYING BED (sleep)" : (sc.posture == 1 ? "⚠️ LEANING" : "🧍 UPRIGHT"));
  String s;
  if (strcmp(mode, "vitals") == 0) {
    s = "❤️ <b>VITALS — " + String(cc.wearer) + "</b>\n";
    s += "SpO2: <b>" + (sc.spo2Valid ? String((int)sc.spo2) + "%" : String("--")) + "</b>\n";
    s += "Heart Rate: <b>" + (sc.bpmValid ? String((int)sc.bpm) + " BPM" : String("--")) + "</b>\n";
    s += "Finger: " + String(sc.finger ? "Locked ✅" : "Not placed") + "\n";
    s += "Temp: <b>" + ((sc.dsOk && !isnan(sc.tempC)) ? (String(sc.tempC, 2) + " °C (" + String(sc.tempC * 1.8f + 32.0f, 1) + " °F)") : String("--")) + "</b>\n";
  } else if (strcmp(mode, "location") == 0) {
    s = "📍 <b>GPS LOCATION — " + String(cc.wearer) + "</b>\n";
    if (sc.gpsFix) {
      s += "Status: <b>LIVE FIX ✅</b>\n";
      s += "Lat: <code>" + String(sc.lat, 6) + "</code>\n";
      s += "Lon: <code>" + String(sc.lon, 6) + "</code>\n";
      s += "Sats: <b>" + String(sc.sats) + "</b> · PDOP: " + String(sc.hdop, 1) + "\n";
      s += "🗺 <a href=\"https://maps.google.com/?q=" + String(sc.lat, 6) + "," + String(sc.lon, 6) + "\">Open in Google Maps</a>\n";
    } else if (sc.gpsLast) {
      s += "Status: <b>LAST KNOWN (" + fmtAgeShort(sc.lastAgeSec) + ")</b>\n";
      s += "Lat: <code>" + String(sc.lastLat, 6) + "</code>\n";
      s += "Lon: <code>" + String(sc.lastLon, 6) + "</code>\n";
      s += "Now searching (" + String(sc.sats) + " sats visible)\n";
      s += "🗺 <a href=\"https://maps.google.com/?q=" + String(sc.lastLat, 6) + "," + String(sc.lastLon, 6) + "\">Open Last Location</a>\n";
    } else {
      s += "Status: Searching indoors (UBX active)\n";
      s += "Sats: <b>" + String(sc.sats) + "</b> · Bytes: " + String(sc.gpsBytes) + "\n";
    }
  } else if (strcmp(mode, "fall") == 0) {
    s = "🧍 <b>POSTURE & FALL GUARD</b>\n";
    s += "State: <b>" + String(pName) + "</b>\n";
    s += "Chest Tilt: <b>" + String((int)sc.tilt) + "°</b> (limit &gt;" + String(cc.tiltThreshDeg) + "°)\n";
    s += "Accel |A|: <b>" + String(sc.aMag, 2) + "g</b> · Peak: " + String(sc.peakG, 2) + "g\n";
    s += "Falls Count: <b>" + String(sc.fallCnt) + "</b>\n";
    s += "Last Alert: " + String(sc.lastFall[0] ? sc.lastFall : "None") + "\n";
    s += "Slow Guard: " + String(cc.humanSlowEn ? ("ON (" + String((int)cc.slowGyroDps) + "°/s)") : "OFF") + "\n";
  } else if (strcmp(mode, "network") == 0) {
    s = "📶 <b>NETWORK & SYSTEM</b>\n";
    s += "SIM: <b>" + simC + "</b> · " + opC + " (" + regC + ")\n";
    s += "Signal: <b>" + String(csqC) + "/31</b>\n";
    s += "GPRS Data: <b>" + String(gsmDataUp ? "ONLINE" : "OFF") + "</b>" + (ipC.length() ? (" · " + ipC) : "") + "\n";
    s += "Power: <b>" + String(mvC / 1000.0f, 2) + " V</b>\n";
    s += "Wi-Fi AP: <code>192.168.4.1</code> (" + String(WiFi.softAPgetStationNum()) + " cli)\n";
    s += "Uptime: " + String(millis() / 1000) + "s · Heap: " + String(ESP.getFreeHeap() / 1024) + " KB\n";
  } else {
    if (alertReason && alertReason[0]) {
      s = "🚨🚨 <b>FALL ALERT — " + String(cc.wearer) + "</b> 🚨🚨\n";
      s += "Trigger: <b>" + String(alertReason) + "</b>\n";
      s += "Auto-calling SOS in " + String(cc.fallAlertSec) + "s unless cancelled!\n";
      s += "───────────────\n";
    } else {
      s = "📊 <b>HEALTHVEST OS — " + String(cc.wearer) + "</b>\n";
    }
    s += "Posture: <b>" + String(pName) + "</b> · Tilt: <b>" + String((int)sc.tilt) + "°</b>\n";
    s += "Accel |A|: " + String(sc.aMag, 2) + "g · Peak: " + String(sc.peakG, 2) + "g\n";
    s += "SpO2: <b>" + (sc.spo2Valid ? String((int)sc.spo2) + "%" : String("--")) + "</b> · HR: <b>" + (sc.bpmValid ? String((int)sc.bpm) + " BPM" : String("--")) + "</b>\n";
    s += "Temp: <b>" + ((sc.dsOk && !isnan(sc.tempC)) ? (String(sc.tempC, 2) + " °C") : String("--")) + "</b>\n";
    if (sc.gpsFix) {
      s += "📍 <a href=\"https://maps.google.com/?q=" + String(sc.lat, 6) + "," + String(sc.lon, 6) + "\">GPS LIVE: " + String(sc.lat, 5) + ", " + String(sc.lon, 5) + "</a> (" + String(sc.sats) + " sats)\n";
    } else if (sc.gpsLast) {
      s += "📍 <a href=\"https://maps.google.com/?q=" + String(sc.lastLat, 6) + "," + String(sc.lastLon, 6) + "\">GPS LAST (" + fmtAgeShort(sc.lastAgeSec) + "): " + String(sc.lastLat, 5) + ", " + String(sc.lastLon, 5) + "</a>\n";
    } else {
      s += "📍 GPS: Searching (" + String(sc.sats) + " sats)\n";
    }
    s += "SIM: " + simC + " · " + opC + " (" + String(csqC) + "/31) · " + String(mvC / 1000.0f, 2) + "V\n";
    s += "Falls: " + String(sc.fallCnt) + " · Up: " + String(millis() / 1000) + "s\n";
  }
  return s;
}

static bool tgSendMessage(const String &chatId, const String &htmlText, bool withMenu = true, bool allowDuringAlert = false) {
  WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux);
  if (strlen(c.tgToken) <= 10 || chatId.length() < 2) { tgSetStat("NO TOKEN"); return false; }
  JsonDocument doc;
  doc["chat_id"] = chatId;
  doc["text"] = htmlText;
  doc["parse_mode"] = "HTML";
  doc["disable_web_page_preview"] = false;
  if (withMenu) tgAddInlineMenu(doc.as<JsonObject>());
  String body, resp;
  serializeJson(doc, body);
  int code = tgHttpAction(tgBuildUrl(c, "sendMessage"), true, body, resp, allowDuringAlert);
  return code == 200;
}

static void tgSendLocationIfFix(const String &chatId) {
  TelemetrySnap sc; WatchConfig c;
  portENTER_CRITICAL(&stateMux); sc = snap; c = cfg; portEXIT_CRITICAL(&stateMux);
  if ((!sc.gpsFix && !sc.gpsLast) || strlen(c.tgToken) <= 10 || chatId.length() < 2) return;
  JsonDocument doc;
  doc["chat_id"] = chatId;
  doc["latitude"]  = sc.gpsFix ? sc.lat : sc.lastLat;
  doc["longitude"] = sc.gpsFix ? sc.lon : sc.lastLon;
  String body, resp;
  serializeJson(doc, body);
  tgHttpAction(tgBuildUrl(c, "sendLocation"), true, body, resp, false);
}

static void tgAnswerCallback(const String &cbId, const char *txt) {
  WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux);
  if (strlen(c.tgToken) <= 10 || !cbId.length()) return;
  JsonDocument doc;
  doc["callback_query_id"] = cbId;
  doc["text"] = txt;
  String body, resp;
  serializeJson(doc, body);
  tgHttpAction(tgBuildUrl(c, "answerCallbackQuery"), true, body, resp, false);
}

static void tgHandleCommand(const String &chatId, const String &cmdRaw) {
  String cmd = cmdRaw; cmd.trim(); cmd.toLowerCase();
  int at = cmd.indexOf('@'); if (at > 0) cmd = cmd.substring(0, at);
  if (cmd == "/start" || cmd == "/menu" || cmd == "/help" || cmd == "help") {
    String welcome = "🩺 <b>HealthVest OS Interactive Control</b>\nTap any button below to view live vitals, GPS location, posture/fall status, or trigger/cancel SOS.";
    tgSendMessage(chatId, welcome, true);
  } else if (cmd == "/vitals" || cmd == "vitals") {
    tgSendMessage(chatId, tgFmtStats("vitals"), true);
  } else if (cmd == "/location" || cmd == "location") {
    tgSendMessage(chatId, tgFmtStats("location"), true);
    tgSendLocationIfFix(chatId);
  } else if (cmd == "/fall" || cmd == "fall") {
    tgSendMessage(chatId, tgFmtStats("fall"), true);
  } else if (cmd == "/network" || cmd == "network") {
    tgSendMessage(chatId, tgFmtStats("network"), true);
  } else if (cmd == "/sos" || cmd == "sos") {
    hangupGuardUntilMs = 0; fallDialActive = false; reqDialSos = true;
    callState = CALL_OUTGOING; callStartMs = millis();
    portENTER_CRITICAL(&stateMux); callerNum = cfg.sos; callStatusMsg = "Dialing..."; portEXIT_CRITICAL(&stateMux);
    evBuzzDial = true;
    tgSendMessage(chatId, "📞 <b>Emergency SOS call started</b> to <code>" + String(cfg.sos) + "</code>", true, true);
    addEvent(2, "TG SOS call");
  } else if (cmd == "/cancel" || cmd == "cancel") {
    reqDialSos = false; reqSmsSos = false; lastFallCancelMs = millis(); hangupGuardUntilMs = millis() + 15000UL;
    if (callState == CALL_OUTGOING || callState == CALL_ACTIVE) { reqHangup = true; fallDialActive = false; callState = CALL_IDLE; }
    reqCancelFall = true;
    tgSendMessage(chatId, "🛑 <b>Alert cancelled / Call hang-up sent!</b>", true, true);
    addEvent(1, "TG cancel/hangup");
  } else {
    tgSendMessage(chatId, tgFmtStats("status"), true);
  }
}

static void tgPollUpdates() {
  WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux);
  if (!tgConfigured(c) || !c.tgPoll) return;
  if (callState != CALL_IDLE || !gsmOk || !gsmDataUp) return;
  if (tgBackoffUntilMs != 0 && (int32_t)(millis() - tgBackoffUntilMs) < 0) return;

  // Flush stale queued updates on first poll after boot (prevents replaying old 'sos' clicks!)
  if (!tgBootSynced) {
    String syncResp;
    if (tgHttpAction(tgBuildUrl(c, "getUpdates") + "?offset=-1&limit=1", false, "", syncResp, false) == 200) {
      JsonDocument sdoc;
      if (!deserializeJson(sdoc, syncResp)) {
        JsonArray sres = sdoc["result"].as<JsonArray>();
        for (JsonObject u : sres) {
          uint32_t uid = u["update_id"] | 0U;
          if (uid > tgLastUpdateId) tgLastUpdateId = uid;
        }
        tgBootSynced = true;
        Serial.printf("[TG-SIM] Boot sync done (skipped old updates up to %lu)\n", (unsigned long)tgLastUpdateId);
      }
    }
    return;
  }

  String url = tgBuildUrl(c, "getUpdates") + "?timeout=0&limit=3";
  if (tgLastUpdateId > 0) url += "&offset=" + String((unsigned long)(tgLastUpdateId + 1));
  String resp;
  if (tgHttpAction(url, false, "", resp, false) != 200 || resp.length() < 10) return;

  JsonDocument doc;
  if (deserializeJson(doc, resp)) return;
  JsonArray res = doc["result"].as<JsonArray>();
  for (JsonObject u : res) {
    uint32_t uid = u["update_id"] | 0U;
    if (uid > tgLastUpdateId) tgLastUpdateId = uid;
    if (u["callback_query"].is<JsonObject>()) {
      JsonObject cb = u["callback_query"];
      String cbId = cb["id"] | "";
      String data = cb["data"] | "";
      String cid  = cb["message"]["chat"]["id"].as<String>();
      // Send the actual reply FIRST so user sees it ~2-3s faster, then clear button spinner!
      if (cid.length()) tgHandleCommand(cid, data);
      tgAnswerCallback(cbId, "Done");
    } else if (u["message"].is<JsonObject>()) {
      JsonObject m = u["message"];
      String txt = m["text"] | "";
      String cid = m["chat"]["id"].as<String>();
      if (cid.length() && txt.startsWith("/")) tgHandleCommand(cid, txt);
    } else if (u["channel_post"].is<JsonObject>()) {
      JsonObject m = u["channel_post"];
      String txt = m["text"] | "";
      String cid = m["chat"]["id"].as<String>();
      if (cid.length() && txt.startsWith("/")) tgHandleCommand(cid, txt);
    }
  }
}

// ===================== WEB API HANDLERS (Core 0) =====================
static void addCfgJson(JsonObject o) {
  WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux);
  o["wearer"] = c.wearer; o["sos"] = c.sos; o["ssid"] = c.ssid; o["pass"] = c.pass; o["apn"] = c.apn;
  o["fallEn"] = c.fallEn; o["fallTiltReq"] = c.fallTiltReq; o["fallTestNoCall"] = c.fallTestNoCall;
  o["slowEn"] = c.humanSlowEn; o["slowG"] = c.slowGyroDps;
  o["sustEn"] = c.sustTiltEn; o["sustSec"] = c.sustTiltSec;
  o["ff"] = c.ffThreshG; o["imp"] = c.impactThreshG; o["tilt"] = c.tiltThreshDeg;
  o["fallSec"] = c.fallAlertSec; o["fallCd"] = c.fallCooldownSec;
  o["callHold"] = c.callHoldMs; o["autoSms"] = c.autoSms;
  o["buzEn"] = c.buzEn; o["navSnd"] = c.navSnd;
  o["spk"] = c.spkVol; o["mic"] = c.micGain; o["chfa"] = c.chfa;
  o["vitAlert"] = c.vitAlert; o["vitDelay"] = c.vitDelaySec; o["spLo"] = c.spLo; o["hrLo"] = c.hrLo; o["hrHi"] = c.hrHi; o["tHi"] = c.tHi;
  o["tgEn"] = c.tgEn; o["tgPoll"] = c.tgPoll;
  o["tgToken"] = c.tgToken; o["tgChatId"] = c.tgChatId; o["tgRelay"] = c.tgRelay;
  o["staSsid"] = c.staSsid; o["staPass"] = c.staPass;
}

static void handleApiStatus() {
  TelemetrySnap sc; WatchConfig cc;
  String simC, opC, regC, apnC, ipC, dNoteC;
  bool gOk, dUp; int rssiC, battC;
  EventItem logs[LOG_MAX]; int lc, lh;

  portENTER_CRITICAL(&stateMux);
  sc = snap; cc = cfg;
  simC = gsmSim; opC = gsmOperator; regC = gsmCreg; apnC = gsmApn; ipC = gsmIp; dNoteC = gsmDataNote;
  gOk = gsmOk; dUp = gsmDataUp; rssiC = gsmRssi; battC = gsmBattMv;
  lc = evCount; lh = evHead;
  for (int i = 0; i < lc; i++) logs[i] = evLog[(lh - lc + i + LOG_MAX) % LOG_MAX];
  portEXIT_CRITICAL(&stateMux);

  JsonDocument doc;
  doc["up"] = millis() / 1000; doc["rst"] = resetReasonCode; doc["heap"] = ESP.getFreeHeap();
  doc["ipAp"] = WiFi.softAPIP().toString(); doc["clients"] = WiFi.softAPgetStationNum();
  doc["page"] = sc.page; doc["call"] = sc.callSt; doc["fallLeft"] = sc.fallLeft; doc["callSec"] = sc.callSec;
  doc["caller"] = sc.caller; doc["callStat"] = sc.callStat;
  doc["max"] = sc.maxOk; doc["finger"] = sc.finger;
  doc["spo2Valid"] = sc.spo2Valid; doc["spo2"] = sc.spo2;
  doc["hrValid"] = sc.bpmValid; doc["hr"] = sc.bpm;
  doc["ds"] = sc.dsOk;
  if (sc.dsOk && !isnan(sc.tempC)) doc["temp"] = sc.tempC; else doc["temp"] = nullptr;
  doc["dsRom"] = sc.dsRom;
  doc["mpu"] = sc.mpuOk; doc["ax"] = sc.ax; doc["ay"] = sc.ay; doc["az"] = sc.az; doc["amag"] = sc.aMag;
  doc["gx"] = sc.gx; doc["gy"] = sc.gy; doc["gz"] = sc.gz; doc["tilt"] = sc.tilt; doc["peakG"] = sc.peakG;
  doc["posture"] = (sc.posture == 3) ? "FALL" : (sc.posture == 2 ? "LAYING" : (sc.posture == 1 ? "LEAN" : "UPRIGHT"));
  doc["refCal"] = cc.refCal; doc["refX"] = cc.refX; doc["refY"] = cc.refY; doc["refZ"] = cc.refZ;
  doc["fallCount"] = sc.fallCnt; doc["lastFall"] = sc.lastFall; doc["btnCnt"] = sc.btnCnt;
  doc["gps"] = sc.gpsOk; doc["gpsFix"] = sc.gpsFix; doc["gpsLast"] = sc.gpsLast; doc["gpsBytes"] = sc.gpsBytes;
  doc["lat"] = sc.lat; doc["lon"] = sc.lon;
  doc["lastLat"] = sc.lastLat; doc["lastLon"] = sc.lastLon; doc["lastAgeSec"] = sc.lastAgeSec; doc["lastUtc"] = sc.lastUtc;
  doc["sats"] = sc.sats; doc["hdop"] = sc.hdop;
  doc["gsm"] = gOk; doc["sim"] = simC; doc["op"] = opC; doc["reg"] = regC; doc["csq"] = rssiC;
  doc["battMv"] = battC; doc["apn"] = apnC; doc["dataUp"] = dUp; doc["dataIp"] = ipC; doc["dataNote"] = dNoteC;
  doc["riLow"] = sc.riLow;
  doc["i2cRec"] = i2cRecCnt; doc["tftRec"] = tftRecCnt; doc["gsmRec"] = gsmRecCnt;
  portENTER_CRITICAL(&stateMux);
  String tgStC = tgStatMsg, tgViaC = tgLastVia;
  uint8_t vaMask = vitAlertMask, vaPend = vitPendingMask; int vaPsec = vitPendingSec;
  char vaTxt[48]; strlcpy(vaTxt, vitAlertMsg, sizeof(vaTxt));
  portEXIT_CRITICAL(&stateMux);
  doc["vitMask"] = vaMask; doc["vitMsg"] = vaTxt;
  doc["vitPend"] = vaPend; doc["vitPendSec"] = vaPsec;
  doc["tgStat"] = tgStC; doc["tgVia"] = tgViaC; doc["tgSent"] = tgSentCnt; doc["tgFail"] = tgFailCnt;
  doc["staUp"] = false; doc["staIp"] = "";

  addCfgJson(doc["cfg"].to<JsonObject>());
  JsonArray la = doc["logs"].to<JsonArray>();
  for (int i = 0; i < lc; i++) { JsonObject lo = la.add<JsonObject>(); lo["t"] = logs[i].t; lo["s"] = logs[i].sev; lo["m"] = logs[i].msg; }
  String out; serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void handleApiPpg() {
  uint32_t since = (uint32_t)server.arg("since").toInt();
  uint32_t curSeq; int hd;
  int16_t sCopy[60]; uint8_t bCopy[60]; int n = 0;
  portENTER_CRITICAL(&stateMux);
  curSeq = ppgSeq; hd = ppgHead;
  if (curSeq > since) {
    uint32_t diff = curSeq - since;
    if (diff > 40) diff = 40; // send at most 0.8s burst per poll (keeps JSON tiny & snappy!)
    n = (int)diff;
    for (int i = 0; i < n; i++) {
      int idx = (hd - n + i + PPG_N * 4) % PPG_N;
      sCopy[i] = ppgRing[idx];
      bCopy[i] = ppgBeat[idx];
    }
  }
  bool fOn = fingerOn, bVal = bpmValid, sVal = spo2Valid, reg = hrRegular;
  int bp = (int)(bpmVal + 0.5f), sp = (int)(spo2Val + 0.5f);
  float jit = ibiJitterMs;
  portEXIT_CRITICAL(&stateMux);

  JsonDocument doc;
  doc["ok"] = maxOk; doc["finger"] = fOn;
  doc["bpm"] = bVal ? bp : 0; doc["spo2"] = sVal ? sp : 0;
  doc["reg"] = reg; doc["jit"] = (int)(jit + 0.5f);
  doc["seq"] = curSeq;
  doc["bs"] = beatSeq;
  JsonArray sa = doc["s"].to<JsonArray>();
  JsonArray ba = doc["b"].to<JsonArray>();
  for (int i = 0; i < n; i++) { sa.add(sCopy[i]); if (bCopy[i]) ba.add(i); }
  String out; serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void handleApiHistory() {
  JsonDocument doc;
  JsonArray aS = doc["spo2"].to<JsonArray>(), aH = doc["hr"].to<JsonArray>(), aT = doc["temp"].to<JsonArray>();
  JsonArray aA = doc["amag"].to<JsonArray>(), aTi = doc["tilt"].to<JsonArray>(), aG = doc["gyro"].to<JsonArray>();
  portENTER_CRITICAL(&stateMux);
  int cnt = histCnt, idx = histIdx;
  for (int i = 0; i < cnt; i++) {
    int k = (idx - cnt + i + HIST_N) % HIST_N;
    if (isnan(histSpo2[k])) aS.add(nullptr); else aS.add(histSpo2[k]);
    if (isnan(histHr[k]))   aH.add(nullptr); else aH.add(histHr[k]);
    if (isnan(histTemp[k])) aT.add(nullptr); else aT.add(histTemp[k]);
    aA.add(histAmag[k]); aTi.add(histTilt[k]); aG.add(histGyro[k]);
  }
  portEXIT_CRITICAL(&stateMux);
  String out; serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void handleApiConfig() {
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"msg\":\"Bad JSON\"}"); return; }
  WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux);
  if (doc["wearer"].is<const char*>()) strlcpy(c.wearer, doc["wearer"], sizeof(c.wearer));
  if (doc["sos"].is<const char*>())    strlcpy(c.sos, doc["sos"], sizeof(c.sos));
  if (doc["ssid"].is<const char*>())   { const char *s = doc["ssid"]; if (strlen(s) >= 2) strlcpy(c.ssid, s, sizeof(c.ssid)); }
  if (doc["pass"].is<const char*>())   { const char *p = doc["pass"]; if (strlen(p) >= 8) strlcpy(c.pass, p, sizeof(c.pass)); }
  if (doc["apn"].is<const char*>())    strlcpy(c.apn, doc["apn"], sizeof(c.apn));
  if (doc["fallEn"].is<bool>())        c.fallEn = doc["fallEn"];
  if (doc["fallTiltReq"].is<bool>())   c.fallTiltReq = doc["fallTiltReq"];
  if (doc["fallTestNoCall"].is<bool>())c.fallTestNoCall = doc["fallTestNoCall"];
  if (doc["slowEn"].is<bool>())        c.humanSlowEn = doc["slowEn"];
  if (doc["slowG"].is<float>())        c.slowGyroDps = constrain((float)doc["slowG"], 30.0f, 150.0f);
  if (doc["sustEn"].is<bool>())        c.sustTiltEn = doc["sustEn"];
  if (doc["sustSec"].is<float>())      c.sustTiltSec = constrain((float)doc["sustSec"], 0.8f, 6.0f);
  if (doc["ff"].is<float>())           c.ffThreshG = constrain((float)doc["ff"], 0.25f, 0.92f);
  if (doc["imp"].is<float>())          c.impactThreshG = constrain((float)doc["imp"], 1.15f, 4.5f);
  if (doc["tilt"].is<int>())           c.tiltThreshDeg = constrain((int)doc["tilt"], 25, 80);
  if (doc["fallSec"].is<int>())        c.fallAlertSec = constrain((int)doc["fallSec"], 2, 15);
  if (doc["fallCd"].is<int>())         c.fallCooldownSec = constrain((int)doc["fallCd"], 5, 60);
  if (doc["callHold"].is<int>())       c.callHoldMs = constrain((int)doc["callHold"], 1500, 4000);
  if (doc["autoSms"].is<bool>())       c.autoSms = doc["autoSms"];
  if (doc["buzEn"].is<bool>())         c.buzEn = doc["buzEn"];
  if (doc["navSnd"].is<bool>())        c.navSnd = doc["navSnd"];
  if (doc["spk"].is<int>())            c.spkVol = constrain((int)doc["spk"], 0, 100);
  if (doc["mic"].is<int>())            c.micGain = constrain((int)doc["mic"], 0, 15);
  if (doc["chfa"].is<int>())           c.chfa = ((int)doc["chfa"] == 2) ? 2 : 0;
  if (doc["vitAlert"].is<bool>())      c.vitAlert = doc["vitAlert"];
  if (doc["vitDelay"].is<int>())       c.vitDelaySec = constrain((int)doc["vitDelay"], 2, 30);
  if (doc["spLo"].is<int>())           c.spLo = constrain((int)doc["spLo"], 70, 98);
  if (doc["hrLo"].is<int>())           c.hrLo = constrain((int)doc["hrLo"], 30, 80);
  if (doc["hrHi"].is<int>())           c.hrHi = constrain((int)doc["hrHi"], 90, 200);
  if (doc["tHi"].is<float>())          c.tHi = constrain((float)doc["tHi"], 35.0f, 42.0f);
  if (doc["tgEn"].is<bool>())          c.tgEn = doc["tgEn"];
  if (doc["tgPoll"].is<bool>())        c.tgPoll = doc["tgPoll"];
  if (doc["tgToken"].is<const char*>())  strlcpy(c.tgToken,  doc["tgToken"],  sizeof(c.tgToken));
  if (doc["tgChatId"].is<const char*>()) strlcpy(c.tgChatId, doc["tgChatId"], sizeof(c.tgChatId));
  if (doc["tgRelay"].is<const char*>())  strlcpy(c.tgRelay,  doc["tgRelay"],  sizeof(c.tgRelay));
  if (doc["staSsid"].is<const char*>())  strlcpy(c.staSsid,  doc["staSsid"],  sizeof(c.staSsid));
  if (doc["staPass"].is<const char*>())  strlcpy(c.staPass,  doc["staPass"],  sizeof(c.staPass));
  tgBackoffUntilMs = 0;

  portENTER_CRITICAL(&stateMux); cfg = c; portEXIT_CRITICAL(&stateMux);
  saveConfig(c);
  reqAudioBoost = true;
  addEvent(0, "Settings saved");
  server.send(200, "application/json", "{\"msg\":\"Settings saved & applied!\"}");
}

static void handleApiAction() {
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"msg\":\"Bad JSON\"}"); return; }
  String a = doc["action"] | "";
  if (a == "call")              { hangupGuardUntilMs = 0; fallDialActive = false; reqDialSos = true; callState = CALL_OUTGOING; callStartMs = millis(); portENTER_CRITICAL(&stateMux); callerNum = cfg.sos; callStatusMsg = "Dialing..."; portEXIT_CRITICAL(&stateMux); evBuzzDial = true; if (cfg.autoSms) reqSmsSos = true; addEvent(2, "Web SOS call"); }
  else if (a == "answer")       { hangupGuardUntilMs = 0; reqAnswer = true; }
  else if (a == "hangup")       { hangupGuardUntilMs = millis() + 8000UL; fallDialActive = false; reqDialSos = false; reqSmsSos = false; reqHangup = true; callState = CALL_IDLE; }
  else if (a == "cancel_fall")  {
    // Cancel immediately on Core 0 too so zero race window with ATD
    reqDialSos = false; reqSmsSos = false; lastFallCancelMs = millis(); hangupGuardUntilMs = millis() + 8000UL;
    if (callState == CALL_OUTGOING || callState == CALL_ACTIVE) { reqHangup = true; fallDialActive = false; callState = CALL_IDLE; }
    reqCancelFall = true;
  }
  else if (a == "test_fall")    reqTestFall = true;
  else if (a == "buzzer")       reqBuzzTest = true;
  else if (a == "calibrate_upright") reqCalUpright = true;
  else if (a == "zero_imu")     reqZeroImu = true;
  else if (a == "temp_read")    reqTempRead = true;
  else if (a == "gsm_sync")     reqGprsSync = true;
  else if (a == "gps_probe")    reqGpsProbe = true;
  else if (a == "tft_reset")    reqTftReset = true;
  else if (a == "rescan")       reqRescan = true;
  else if (a == "audio")        reqAudioBoost = true;
  else if (a == "tg_test")      reqTgTest = true;
  else if (a == "tg_stats")     reqTgStats = true;
  else if (a == "vit_mute")     { vitMuteUntilMs = millis() + 60000UL; portENTER_CRITICAL(&stateMux); vitAlertMask = 0; vitAlertMsg[0] = 0; portEXIT_CRITICAL(&stateMux); addEvent(0, "Vitals alert silenced 60s"); }
  else if (a == "page")         reqSetPage = constrain((int)(doc["page"] | 0), 0, PAGE_COUNT - 1);
  else if (a == "clear_log")    { portENTER_CRITICAL(&stateMux); evHead = evCount = 0; portEXIT_CRITICAL(&stateMux); }
  else if (a == "factory_reset"){ WatchConfig d; loadDefaultConfig(d); portENTER_CRITICAL(&stateMux); cfg = d; portEXIT_CRITICAL(&stateMux); saveConfig(d); addEvent(1, "Factory defaults restored"); }
  else if (a == "reboot")       { server.send(200, "application/json", "{\"msg\":\"Rebooting...\"}"); vTaskDelay(pdMS_TO_TICKS(350)); ESP.restart(); return; }
  server.send(200, "application/json", (String("{\"msg\":\"OK: ") + a + "\"}").c_str());
}

static void commsTask(void *pv) {
  // Start WiFi AP-ONLY on Core 0 (TX power capped at 18.0 dBm to save power)
  // Telegram runs 100% over SIM800L GPRS via ESP32 native mbedTLS (TLS 1.2) — no Wi-Fi uplink or relay needed!
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(cfg.ssid, cfg.pass);
  esp_wifi_set_max_tx_power(72); // 72 * 0.25 dBm = 18.0 dBm exact
  int8_t txQdbm = 0;
  esp_wifi_get_max_tx_power(&txQdbm);
  Serial.printf("[WIFI] AP '%s' pw='%s' IP=%s TX=%.2f dBm\n",
                cfg.ssid, cfg.pass, WiFi.softAPIP().toString().c_str(), txQdbm * 0.25f);

  // The browser loads the dashboard at /. GET routes provide readings and charts.
  // POST routes change settings or request actions such as calibration.
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", WEB_UI_HTML); });
  server.on("/api/status",  HTTP_GET,  handleApiStatus);
  server.on("/api/ppg",     HTTP_GET,  handleApiPpg);
  server.on("/api/history", HTTP_GET,  handleApiHistory);
  server.on("/api/config",  HTTP_POST, handleApiConfig);
  server.on("/api/action",  HTTP_POST, handleApiAction);
  server.begin();
  addEvent(0, "Web dashboard ready");

  // Initial GSM + GPRS check runs entirely in background on Core 0!
  gsmFullCheck(true);

  uint32_t lastPoll = millis(), lastClcc = 0, lastGuardChk = 0;
  for (;;) {
    server.handleClient();

    // Handle urgent cross-core GSM commands
    if (reqSaveCfg) { reqSaveCfg = false; WatchConfig c; portENTER_CRITICAL(&stateMux); c = cfg; portEXIT_CRITICAL(&stateMux); saveConfig(c); }
    if (reqSaveGps) {
      reqSaveGps = false;
      double glt, gln; float galt, gacc; int gsv; char gutc[12];
      portENTER_CRITICAL(&stateMux);
      glt = lastFixLat; gln = lastFixLon; galt = lastFixAltM; gacc = lastFixHaccM; gsv = lastFixSats;
      strlcpy(gutc, lastFixUtcStr, sizeof(gutc));
      portEXIT_CRITICAL(&stateMux);
      if (prefs.begin("hvest", false)) {
        prefs.putBool("gValid", true);
        prefs.putDouble("gLat", glt); prefs.putDouble("gLon", gln);
        prefs.putFloat("gAlt", galt); prefs.putFloat("gAcc", gacc);
        prefs.putInt("gSat", gsv); prefs.putString("gUtc", gutc);
        prefs.end();
      }
    }
    if (reqAnswer) {
      reqAnswer = false;
      if (simTlsOpen || simTcpOpen) simTlsClose(true);
      if (gsmOk) { gsmSerial.print("ATA\r\n"); gsmSerial.printf("AT+CLVL=%d\r\nAT+CMIC=0,%d\r\n", constrain(cfg.spkVol, 0, gsmSpkMax), constrain(cfg.micGain, 0, gsmMicMax)); }
      callState = CALL_ACTIVE; callStartMs = millis();
      portENTER_CRITICAL(&stateMux); callStatusMsg = "Connected"; portEXIT_CRITICAL(&stateMux);
      evBuzzAns = true; addEvent(0, "Call answered");
    }
    if (reqHangup) {
      reqHangup = false;
      if (simTlsOpen || simTcpOpen) simTlsClose(true);
      gsmExecHangup();
    }
    if (reqDialSos) {
      reqDialSos = false;
      bool cancelled = fallDialActive && (reqCancelFall || (lastFallCancelMs != 0 && millis() - lastFallCancelMs < 2000));
      if (cancelled || callState != CALL_OUTGOING) {
        reqSmsSos = false;
        Serial.println("[CALL] Skipped cancelled/stale dial request");
      } else {
        if (simTlsOpen || simTcpOpen) simTlsClose(true);
        gsmExecDial();
      }
    }
    if (reqSmsSos && callState == CALL_IDLE && !reqHangup && !reqDialSos) {
      // Wait until voice call is NOT dialing/active so AT+CMGS never locks SIM800L UART2 mid-call!
      reqSmsSos = false;
      if (!fallDialActive || !reqCancelFall) gsmSendSosSms();
    }
    // Telegram alerts & test sends (runs strictly on Core 0, yields instantly to calls/hangup!)
    if (reqTgFall && !reqHangup && !reqDialSos && callState != CALL_OUTGOING && callState != CALL_ACTIVE) {
      reqTgFall = false;
      char rbuf[32]; portENTER_CRITICAL(&stateMux); strlcpy(rbuf, tgFallReasonBuf, sizeof(rbuf)); portEXIT_CRITICAL(&stateMux);
      WatchConfig tc; portENTER_CRITICAL(&stateMux); tc = cfg; portEXIT_CRITICAL(&stateMux);
      if (tgConfigured(tc)) {
        if (tgSendMessage(String(tc.tgChatId), tgFmtStats("status", rbuf), true, true)) {
          addEvent(0, "TG Fall alert sent");
          tgSendLocationIfFix(String(tc.tgChatId));
        } else addEvent(1, ("TG fail: " + tgStatMsg).c_str());
      }
    }
    if (reqTgCancel && callState == CALL_IDLE && !reqHangup && !reqDialSos) {
      reqTgCancel = false;
      char wbuf[24]; portENTER_CRITICAL(&stateMux); strlcpy(wbuf, tgCancelWhoBuf, sizeof(wbuf)); portEXIT_CRITICAL(&stateMux);
      WatchConfig tc; portENTER_CRITICAL(&stateMux); tc = cfg; portEXIT_CRITICAL(&stateMux);
      if (tgConfigured(tc)) tgSendMessage(String(tc.tgChatId), "✅ <b>FALL ALERT CANCELLED</b> by " + String(wbuf), true, false);
    }
    if (reqTgVitAlert && callState == CALL_IDLE && !reqHangup && !reqDialSos) {
      reqTgVitAlert = false;
      char vbuf[48]; portENTER_CRITICAL(&stateMux); strlcpy(vbuf, tgVitAlertBuf, sizeof(vbuf)); portEXIT_CRITICAL(&stateMux);
      WatchConfig tc; portENTER_CRITICAL(&stateMux); tc = cfg; portEXIT_CRITICAL(&stateMux);
      if (tgConfigured(tc)) {
        String msg = "⚠️ <b>VITALS ALERT — " + String(tc.wearer) + "</b>\n" +
                     "Condition: <b>" + String(vbuf) + "</b>\n" +
                     "Sustained for &gt;= " + String(tc.vitDelaySec) + "s (spike-filtered)\n" +
                     "───────────────\n" + tgFmtStats("status");
        if (tgSendMessage(String(tc.tgChatId), msg, true, false)) addEvent(1, "TG Vitals alert sent");
      }
    }
    if (reqTgTest && callState == CALL_IDLE) {
      reqTgTest = false;
      WatchConfig tc; portENTER_CRITICAL(&stateMux); tc = cfg; portEXIT_CRITICAL(&stateMux);
      bool ok = tgSendMessage(String(tc.tgChatId), "🔔 <b>HealthVest OS Test Alert</b>\nTelegram connection is working!\n\n" + tgFmtStats("status"), true, false);
      postToastFromCore0(ok ? "TG SENT OK!" : "TG FAIL", ok ? C_GREEN : C_RED);
    }
    if (reqTgStats && callState == CALL_IDLE) {
      reqTgStats = false;
      WatchConfig tc; portENTER_CRITICAL(&stateMux); tc = cfg; portEXIT_CRITICAL(&stateMux);
      bool ok = tgSendMessage(String(tc.tgChatId), tgFmtStats("status"), true, false);
      if (ok) tgSendLocationIfFix(String(tc.tgChatId));
      postToastFromCore0(ok ? "STATS SENT!" : "TG FAIL", ok ? C_CYAN : C_RED);
    }
    if (reqAudioBoost) { reqAudioBoost = false; gsmBoostAudio(true); postToastFromCore0("AUDIO BOOSTED", C_PURPLE); }
    if (reqClcc) { reqClcc = false; if (gsmOk) gsmSerial.print("AT+CLCC\r\n"); }
    if (reqGsmDump) { reqGsmDump = false; gsmDumpInfo(); }
    if (reqGsmScan) { reqGsmScan = false; gsmFullCheck(true); }
    if (reqGprsSync) { reqGprsSync = false; gsmRefreshQuick(); gsmCheckGprs(true); postToastFromCore0(gsmDataUp ? "DATA ONLINE" : "DATA CHECKED", gsmDataUp ? C_LIME : C_AMBER); }

    // Drain UART2 continuously for incoming RING/+CLIP/+CLCC/RDY
    while (gsmSerial.available()) {
      char c = (char)gsmSerial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        gsmUrc.trim();
        if (gsmUrc.length() > 0 && gsmUrc != "OK") handleGsmUrcLine(gsmUrc);
        gsmUrc = "";
      } else if (c >= 32 && c <= 126 && gsmUrc.length() < 90) gsmUrc += c;
    }

    uint32_t now = millis();
    // 15-second Background Call-Kill Guard: runs EVEN IF gsmOk dipped during 2A RF burst!
    if (hangupGuardUntilMs != 0 && callState == CALL_IDLE) {
      if ((int32_t)(now - hangupGuardUntilMs) >= 0) {
        hangupGuardUntilMs = 0;
      } else if (now - lastGuardChk >= 1000UL) {
        lastGuardChk = now;
        String clccR, cpasR;
        bool busy = gsmModemHasCall(clccR, cpasR);
        if (cpasR.length() == 0 && clccR.length() == 0) {
          gsmReopenUart2();
          gsmCmd("AT", 250);
          gsmCmd("AT+CHUP", 600);
          gsmCmd("ATH", 500);
          busy = gsmModemHasCall(clccR, cpasR);
          if (cpasR.indexOf("OK") >= 0) gsmOk = true;
        }
        if (busy) {
          String chupR, athR;
          gsmKillCallOnce(chupR, athR);
          gsmCmd("ATH0", 500);
          addTrace("GUARD_KILL cp=%s cl=%s ch=%s", oneLine(cpasR).c_str(), oneLine(clccR).c_str(), oneLine(chupR).c_str());
          addEvent(1, "Stray BG call killed");
        }
      }
    }
    if (callState == CALL_RINGING && (int32_t)(millis() - lastRingEventMs) > 6500) {
      callState = CALL_IDLE; fallDialActive = false; portENTER_CRITICAL(&stateMux); callerNum = ""; callStatusMsg = ""; portEXIT_CRITICAL(&stateMux);
    }
    if ((callState == CALL_OUTGOING || (callState == CALL_RINGING && callerNum.length() == 0)) && gsmOk && now - lastClcc >= 2000) {
      lastClcc = now; gsmSerial.print("AT+CLCC\r\n");
    }
    if (callState == CALL_OUTGOING && (int32_t)(millis() - callStartMs) > 45000) {
      reqHangup = true; postToastFromCore0("NO ANSWER", C_AMBER);
    }

    // Background GSM restart recovery & periodic heartbeat (ZERO impact on Core 1!)
    if (gsmNeedReinit && callState == CALL_IDLE) {
      gsmNeedReinit = false; vTaskDelay(pdMS_TO_TICKS(250)); gsmFullCheck(true);
    }
    if (callState == CALL_IDLE && now - lastPoll >= (gsmOk ? 20000UL : 10000UL)) {
      lastPoll = now;
      if (!gsmOk) { simTlsClose(false); gsmFullCheck(true); }
      else {
        gsmRefreshQuick();
        if (gsmSim == "READY" && gsmRegOk) gsmCheckGprs(!gsmDataUp);
      }
    }
    static uint32_t lastTgPollMs = 0;
    uint32_t tgPollEvery = simTlsOpen ? 3500UL : 8000UL; // 3.5s snappy polling while TLS keep-alive is warm!
    if (now - lastTgPollMs >= tgPollEvery && callState == CALL_IDLE && gsmOk && gsmDataUp) {
      lastTgPollMs = now;
      tgPollUpdates();
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ===================== SETUP & REAL-TIME LOOP (Core 1) =====================
void setup() {
  Serial.begin(115200);
  delay(200);
  resetReasonCode = (int)esp_reset_reason();
  Serial.printf("\n=== HEALTHVEST OS v4 (DUAL-CORE + FALL 5s + WEB AP) rst=%d ===\n", resetReasonCode);

  loadConfig();
  Serial.printf("[CFG] sos=%s fallEn=%d slow=%d(%.0fdps) tiltReq=%d sust=%d(%.1fs) ff=%.2fg imp=%.2fg tilt=%d sec=%ds autoSms=%d buzEn=%d\n",
                cfg.sos, cfg.fallEn, cfg.humanSlowEn, cfg.slowGyroDps, cfg.fallTiltReq, cfg.sustTiltEn, cfg.sustTiltSec,
                cfg.ffThreshG, cfg.impactThreshG, cfg.tiltThreshDeg, cfg.fallAlertSec,
                cfg.autoSms, cfg.buzEn);
  for (int i = 0; i < HIST_N; i++) histSpo2[i] = histHr[i] = histTemp[i] = NAN;

  // Display fast init
  pinMode(TFT_BL, OUTPUT); digitalWrite(TFT_BL, HIGH);
  hspi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_BLACKTAB);
  tft.setSPISpeed(TFT_SPI_HZ);
  tft.setRotation(0);

  // Boot splash
  tft.fillScreen(C_BG);
  tft.fillRoundRect(4, 14, 120, 132, 8, C_CARD);
  tft.fillRoundRect(4, 14, 120, 4, 2, C_CYAN);
  drawHeartIcon(62, 32, C_RED);
  tft.setTextSize(2);
  tft.setTextColor(C_CYAN, C_CARD); tft.setCursor(26, 48); tft.print("HEALTH");
  tft.setTextColor(C_TEXT, C_CARD); tft.setCursor(22, 68); tft.print("VEST OS");
  tft.setTextSize(1);
  tft.setTextColor(C_GREEN, C_CARD); tft.setCursor(18, 96); tft.print("WiFi: 192.168.4.1");
  tft.setTextColor(C_AMBER, C_CARD); tft.setCursor(22, 110); tft.print("Fall Guard: ON");
  tft.fillRoundRect(20, 126, 88, 5, 2, C_CARD2);
  tft.fillRoundRect(20, 126, 44, 5, 2, C_PURPLE);
  buzzBoot();

  pinMode(BUTTON_PIN, INPUT_PULLUP); delay(10);
  btnIdle = digitalRead(BUTTON_PIN); btnRawLast = btnIdle;
  pinMode(GSM_RING_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(GSM_RING_PIN), onRingISR, FALLING);

  // Init Core-1 local hardware
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL); Wire.setClock(100000); Wire.setTimeOut(25);
  maxOk = initMAX30102();
  mpuOk = initMPU();
  initDS18B20(true);
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  ubxConfigureNeo(); // Switch NEO-6M to compact u-blox UBX binary mode
  gsmSerial.setRxBufferSize(2048);
  gsmSerial.begin(9600, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);

  tft.fillRoundRect(20, 126, 88, 5, 2, C_GREEN);
  addEvent(0, "System booted");

  // Launch Core 0 background WiFi AP + Web Dashboard + GSM/GPRS + Telegram task
  xTaskCreatePinnedToCore(commsTask, "comms", 14336, nullptr, 1, &commsTaskHandle, 0);
  delay(150);
  Serial.println("[READY] Keys: n=next, l=act, f=test fall, x=cancel, d=SOS, g=data, c=ans, h=hang, s=scan, r=TFT, t=beep");
}

void loop() {
  uint32_t now = millis();
  buzzTick();

  // Serial controls. The 'f' test enters the real alert path and can dial SOS
  // unless fallTestNoCall is enabled. Use 'x' to cancel the countdown.
  if (Serial.available()) {
    char ch = Serial.read();
    if (ch == 'n') onShortPress();
    else if (ch == 'l') onPageAction();
    else if (ch == 'f') triggerFallAlert("TEST");
    else if (ch == 'x') cancelFallAlert("Serial");
    else if (ch == 'z') instantGyroReset("Serial");
    else if (ch == 'd') startSosDial("Serial");
    else if (ch == 'g') reqGprsSync = true;
    else if (ch == 'c') reqAnswer = true;
    else if (ch == 'h') { hangupGuardUntilMs = millis() + 8000UL; fallDialActive = false; reqDialSos = false; reqSmsSos = false; reqHangup = true; callState = CALL_IDLE; }
    else if (ch == 's') scanAllSensorsCore1(true);
    else if (ch == 'a') reqAudioBoost = true;
    else if (ch == 'r') tftHardRecover();
    else if (ch == 't') buzzBoot();
    else if (ch == 'p') dumpTrace();
    else if (ch == 'm') reqGsmDump = true;
    else if (ch == 'k') reqTgTest = true;
  }

  // Drain Core 0 buzzer/toast events
  if (evBuzzAns)  { evBuzzAns = false;  buzzAnswer(); }
  if (evBuzzDeny) { evBuzzDeny = false; buzzDeny(); }
  if (evBuzzErr)  { evBuzzErr = false;  buzzError(); }
  if (evBuzzDial) { evBuzzDial = false; buzzDial(); }
  if (evToastFlag) {
    char tb[24]; uint16_t tc;
    portENTER_CRITICAL(&stateMux); strlcpy(tb, evToastTxt, sizeof(tb)); tc = evToastCol; evToastFlag = false; portEXIT_CRITICAL(&stateMux);
    showToast(tb, tc, 1400);
  }

  // Handle Web UI requests mapped to Core 1 hardware
  if (reqCancelFall) { reqCancelFall = false; cancelFallAlert("Web"); }
  if (reqTestFall)   { reqTestFall = false; triggerFallAlert("TEST"); }
  if (reqBuzzTest)   { reqBuzzTest = false; buzzBoot(); showToast("BUZZER OK", C_PINK, 900); }
  if (reqCalUpright) { reqCalUpright = false; calibrateChestUpright(); }
  if (reqZeroImu)    { reqZeroImu = false; zeroMPU(); }
  if (reqTempRead)   { reqTempRead = false; if (dsOk) dsStartConv(); else initDS18B20(true); showToast("TEMP READ", C_AMBER); }
  if (reqGpsProbe)   { reqGpsProbe = false; checkGPS(); pageNeedsFrame = true; }
  if (reqRescan)     { reqRescan = false; scanAllSensorsCore1(true); }
  if (reqTftReset)   { reqTftReset = false; tftHardRecover(); }
  if (reqSetPage >= 0) { curPage = (Page)reqSetPage; reqSetPage = -1; tftRestoreRegs(); pageNeedsFrame = true; buzzNav((int)curPage); }

  pollButton();
  pollMAX(); // continuous real-time FIFO drain

  // Aim for one motion reading every 10 ms. A busy loop can delay the next sample.
  if (mpuOk && now - lastMpuMs >= 10) {
    lastMpuMs = now;
    pollMPU();
  }

  // D5 RING pin debounce -> instant UI + Core 0 caller ID lookup
  if (ringIsrFlag) { ringIsrFlag = false; if (ringLowStartMs == 0) ringLowStartMs = now; }
  if (digitalRead(GSM_RING_PIN) == LOW) {
    if (ringLowStartMs == 0) ringLowStartMs = now;
    if (callState == CALL_RINGING) lastRingEventMs = now;
    else if (gsmSimReady && callState == CALL_IDLE && now - ringLowStartMs >= 150) {
      ringLowStartMs = 0; lastRingEventMs = now; callState = CALL_RINGING;
      ringPhase = 0; lastRingBeepMs = 0; reqClcc = true;
      addEvent(1, "Incoming call (RING)");
    }
  } else ringLowStartMs = 0;

  // GPS UART1 UBX binary drain (+ NMEA fallback) & auto re-configure after power wiggle
  while (gpsSerial.available()) {
    uint8_t b = (uint8_t)gpsSerial.read();
    gpsBytes++; gpsLastByteMs = now;
    gpsFeedByte(b);
    if (!gpsOk && !ubxActive && gpsBytes > 16 && b == '$') { gpsOk = true; gpsNote = "NMEA LIVE"; }
  }
  if (gpsOk && now - gpsLastByteMs > 6000) {
    gpsOk = false; ubxActive = false; ubxFixOk = false; gpsNote = "NO RX";
  }
  if (gpsOk && !ubxActive && now - ubxLastCfgMs >= 6000) {
    ubxConfigureNeo(); // Retry switching to UBX if module rebooted back to NMEA
  }
  if (!gpsOk && now - lastGpsReopenMs >= 10000) {
    lastGpsReopenMs = now;
    gpsSerial.end(); gpsSerial.begin(gpsBaud, SERIAL_8N1, gpsRxAct, gpsTxAct);
    ubxConfigureNeo();
  }

  // Non-blocking DS18B20 conversion
  if (dsOk && dsConverting && now - dsConvStart >= 760) { dsConverting = false; dsReadTemp(); }
  if (now - lastSlowMs >= 2000) { lastSlowMs = now; if (dsOk && !dsConverting) dsStartConv(); }
  if (!dsOk && now - lastDsRetryMs >= 2000) {
    lastDsRetryMs = now;
    initDS18B20(now - lastDsDiagMs >= 9000);
    if (now - lastDsDiagMs >= 9000) lastDsDiagMs = now;
  }

  // Alternate alarm tones while the wearer has time to cancel. The actual
  // countdown comes from fallAlertSec, regardless of the text in the dial log.
  if (callState == CALL_FALL_ALERT) {
    if (now - lastRingBeepMs >= 240) {
      lastRingBeepMs = now;
      buzz(ringPhase ? 2500 : 1850, 175);
      ringPhase ^= 1;
    }
    bool rawBtnDown = (digitalRead(BUTTON_PIN) != btnIdle);
    int32_t fallElapsedMs = (int32_t)(millis() - fallAlertStartMs);
    int32_t fallDurMs = (int32_t)((uint32_t)max(1, cfg.fallAlertSec) * 1000UL);
    // Signed comparison prevents uint32_t underflow when fallAlertStartMs is set AFTER top-of-loop `now`!
    // Check both the raw button and its processed state so a press at expiry can stop dialing.
    if (!btnDown && !rawBtnDown && !reqCancelFall && fallElapsedMs >= fallDurMs) {
      if (cfg.fallTestNoCall) {
        cancelFallAlert("Test timer end");
        showToast("TEST OK (NO CALL)", C_CYAN, 1600);
      } else {
        startSosDial("Fall 3s", true);
      }
    }
  } else if (callState == CALL_RINGING && now - lastRingBeepMs >= (ringPhase == 0 ? 150 : 1200)) {
    lastRingBeepMs = now;
    buzz(ringPhase == 0 ? 1976 : 2349, ringPhase == 0 ? 140 : 220);
    ringPhase ^= 1;
  }

  // Spike-filtered Temp, SpO2 & Heart Rate alerts (must stay abnormal continuously for vitDelaySec!)
  {
    uint32_t holdMs = (uint32_t)constrain(cfg.vitDelaySec, 2, 30) * 1000UL;
    bool muted = (vitMuteUntilMs != 0 && (int32_t)(now - vitMuteUntilMs) < 0);
    if (vitMuteUntilMs != 0 && !muted) vitMuteUntilMs = 0;

    bool rawSp = cfg.vitAlert && maxOk && fingerOn && spo2Valid && (spo2Val < (float)cfg.spLo);
    bool rawHr = cfg.vitAlert && maxOk && fingerOn && bpmValid  && (bpmVal < (float)cfg.hrLo || bpmVal > (float)cfg.hrHi);
    bool rawTp = cfg.vitAlert && dsOk  && !isnan(dsTempC)       && (dsTempC > cfg.tHi);

    // Each vital has its own timer. A normal or invalid reading resets that timer.
    if (rawSp) { if (spBadStartMs == 0) spBadStartMs = now; } else spBadStartMs = 0;
    if (rawHr) { if (hrBadStartMs == 0) hrBadStartMs = now; } else hrBadStartMs = 0;
    if (rawTp) { if (tpBadStartMs == 0) tpBadStartMs = now; } else tpBadStartMs = 0;

    bool confSp = rawSp && (now - spBadStartMs >= holdMs);
    bool confHr = rawHr && (now - hrBadStartMs >= holdMs);
    bool confTp = rawTp && (now - tpBadStartMs >= holdMs);

    uint8_t pMask = (rawSp && !confSp ? 1 : 0) | (rawHr && !confHr ? 2 : 0) | (rawTp && !confTp ? 4 : 0);
    uint32_t pElap = 0;
    if (rawSp && !confSp) pElap = max(pElap, now - spBadStartMs);
    if (rawHr && !confHr) pElap = max(pElap, now - hrBadStartMs);
    if (rawTp && !confTp) pElap = max(pElap, now - tpBadStartMs);

    uint8_t cMask = (confSp ? 1 : 0) | (confHr ? 2 : 0) | (confTp ? 4 : 0);
    char mBuf[48] = "";
    if (cMask && !muted) {
      if (confSp) snprintf(mBuf, sizeof(mBuf), "LOW SpO2 %d%% (<%d%%)", (int)(spo2Val + 0.5f), cfg.spLo);
      if (confHr) {
        char hb[28];
        if (bpmVal < (float)cfg.hrLo) snprintf(hb, sizeof(hb), "LOW HR %d (<%d)", (int)(bpmVal + 0.5f), cfg.hrLo);
        else snprintf(hb, sizeof(hb), "HIGH HR %d (>%d)", (int)(bpmVal + 0.5f), cfg.hrHi);
        if (mBuf[0]) { strlcat(mBuf, " · ", sizeof(mBuf)); strlcat(mBuf, hb, sizeof(mBuf)); }
        else strlcpy(mBuf, hb, sizeof(mBuf));
      }
      if (confTp) {
        char tb[24];
        snprintf(tb, sizeof(tb), "HIGH TEMP %.1fC", dsTempC);
        if (mBuf[0]) { strlcat(mBuf, " · ", sizeof(mBuf)); strlcat(mBuf, tb, sizeof(mBuf)); }
        else strlcpy(mBuf, tb, sizeof(mBuf));
      }
    }
    portENTER_CRITICAL(&stateMux);
    vitAlertMask = muted ? 0 : cMask;
    strlcpy(vitAlertMsg, mBuf, sizeof(vitAlertMsg));
    vitPendingMask = muted ? 0 : pMask;
    vitPendingSec = (int)(pElap / 1000UL);
    portEXIT_CRITICAL(&stateMux);

    if (!muted && callState == CALL_IDLE && cMask != 0) {
      bool fireSp = confSp && (spAlertCdMs == 0 || (int32_t)(now - spAlertCdMs) >= 0);
      bool fireHr = confHr && (hrAlertCdMs == 0 || (int32_t)(now - hrAlertCdMs) >= 0);
      bool fireTp = confTp && (tpAlertCdMs == 0 || (int32_t)(now - tpAlertCdMs) >= 0);
      if (fireSp || fireHr || fireTp) {
        if (fireSp) spAlertCdMs = now + 30000UL;
        if (fireHr) hrAlertCdMs = now + 30000UL;
        if (fireTp) tpAlertCdMs = now + 30000UL;
        buzzError();
        char toast[24];
        if (fireSp) snprintf(toast, sizeof(toast), "LOW SpO2 %d%%!", (int)(spo2Val + 0.5f));
        else if (fireHr && bpmVal < cfg.hrLo) snprintf(toast, sizeof(toast), "LOW HR %d!", (int)(bpmVal + 0.5f));
        else if (fireHr) snprintf(toast, sizeof(toast), "HIGH HR %d!", (int)(bpmVal + 0.5f));
        else snprintf(toast, sizeof(toast), "TEMP %.1fC!", dsTempC);
        showToast(toast, C_RED, 2200);
        addEvent(2, mBuf);
        Serial.printf("[VITALS-ALERT] %s (delay=%ds)\n", mBuf, cfg.vitDelaySec);

        // Queue Telegram alert (max once per 60s per vital!)
        bool tgFire = (fireSp && (spTgCdMs == 0 || (int32_t)(now - spTgCdMs) >= 0)) ||
                      (fireHr && (hrTgCdMs == 0 || (int32_t)(now - hrTgCdMs) >= 0)) ||
                      (fireTp && (tpTgCdMs == 0 || (int32_t)(now - tpTgCdMs) >= 0));
        if (tgFire && cfg.tgEn && strlen(cfg.tgToken) > 10 && strlen(cfg.tgChatId) > 2) {
          if (fireSp) spTgCdMs = now + 60000UL;
          if (fireHr) hrTgCdMs = now + 60000UL;
          if (fireTp) tpTgCdMs = now + 60000UL;
          portENTER_CRITICAL(&stateMux); strlcpy(tgVitAlertBuf, mBuf, sizeof(tgVitAlertBuf)); portEXIT_CRITICAL(&stateMux);
          reqTgVitAlert = true;
        }
      }
    }
  }

  // Breadboard health watchdog (I2C silent brownout detection — ZERO visual flicker!)
  if (now - lastHealthMs >= 2000) { lastHealthMs = now; checkI2cHealth(); }
  if (now - lastTftWakeMs >= 2500) { lastTftWakeMs = now; tftKeepAliveTiny(); }
  if (tftRecoverDue && !btnDown) { tftRecoverDue = false; tftHardRecover(); }

  // Record 1 Hz history ring buffer for Web Dashboard charts
  if (now - lastHistMs >= 1000) {
    lastHistMs = now;
    portENTER_CRITICAL(&stateMux);
    histSpo2[histIdx] = (maxOk && fingerOn && spo2Valid) ? spo2Val : NAN;
    histHr[histIdx]   = (maxOk && fingerOn && bpmValid)  ? bpmVal  : NAN;
    histTemp[histIdx] = (dsOk && !isnan(dsTempC)) ? dsTempC : NAN;
    histAmag[histIdx] = winPeakG;
    histTilt[histIdx] = tiltDeg;
    histGyro[histIdx] = winPeakGyro;
    histIdx = (histIdx + 1) % HIST_N;
    if (histCnt < HIST_N) histCnt++;
    portEXIT_CRITICAL(&stateMux);
    winPeakG = aMag;
    winPeakGyro = gyroMag;
  }

  // Call/Fall overlay transitions
  if (callState != prevCallState) {
    prevCallState = callState;
    if (callState != CALL_IDLE) drawCallOverlay(true);
    else { tftRestoreRegs(); pageNeedsFrame = true; }
  }

  // Zero-flicker UI render (25 Hz on Vitals PPG monitor; 12.5 Hz elsewhere!)
  uint32_t uiInt = (curPage == PAGE_VITALS && callState == CALL_IDLE) ? 40UL : 80UL;
  if (now - lastUiMs >= uiInt) {
    lastUiMs = now;
    if (callState != CALL_IDLE) {
      drawCallOverlay(false);
    } else {
      if (pageNeedsFrame) drawPageFrame();
      drawStatusBar(false);
      Page p = curPage;
      if (p == PAGE_VITALS) updateVitalsPage();
      else if (p == PAGE_IMU) updateImuPage();
      else if (p == PAGE_GPS) updateGpsPage();
      else if (p == PAGE_GSM) updateGsmPage();
      else if (p == PAGE_SYS) updateSysPage();

      if (toastActive) {
        if (now < toastUntil) drawPill(16, 124, 96, 15, toastMsg.c_str(), C_CARD2, toastCol);
        else { toastActive = false; pageNeedsFrame = true; }
      }
    }
    publishSnapshot();
  }

  if (now - lastLogMs >= 3000) {
    lastLogMs = now;
    String simS, dnS;
    portENTER_CRITICAL(&stateMux); simS = gsmSim; dnS = gsmDataNote; portEXIT_CRITICAL(&stateMux);
    Serial.printf("[OS] p=%d MAX=%d MPU=%d(|A|=%.2fg tilt=%.0f) DS=%d(%.1fC) GPS=%d(%s ubx=%lu ack=%lu sv=%d) GSM=%d(%s/%s) FALL=%lu CALL=%d AP=%dcli\n",
                  (int)curPage, maxOk, mpuOk, aMag, tiltDeg, dsOk, dsTempC, gpsOk,
                  ubxActive ? "UBX" : (gpsOk ? "NMEA" : "NO"),
                  (unsigned long)ubxFrames, (unsigned long)ubxAckCnt, gpsSats(),
                  gsmOk, simS.c_str(), dnS.c_str(), (unsigned long)fallCount,
                  (int)callState, WiFi.softAPgetStationNum());
  }
}
