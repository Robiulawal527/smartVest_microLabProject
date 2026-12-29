#pragma once
// Copy this file to "secrets.h" (gitignored) and set your real SOS number,
// Wi-Fi AP credentials, and Telegram Bot credentials before flashing.
#define DEFAULT_SOS_NUMBER "+8801XXXXXXXXX"
#define DEFAULT_AP_SSID    "HealthVest-OS"
#define DEFAULT_AP_PASS    "12345678"

// Telegram Bot & Alerts Channel (from @BotFather)
// Runs 100% directly over SIM800L 2G GPRS via ESP32 native mbedTLS TLS 1.2!
// (No Wi-Fi uplink or relay server required.)
#define DEFAULT_TG_TOKEN   ""
#define DEFAULT_TG_CHAT_ID ""

// Optional legacy relay/STA fields kept blank for AP-only + SIM800L mode
#define DEFAULT_TG_RELAY   ""
#define DEFAULT_STA_SSID   ""
#define DEFAULT_STA_PASS   ""
