#pragma once
// Copy to secrets.h (git-ignored) and replace every CHANGE_ME.
// scripts/build.sh refuses to build while CHANGE_ME is present.

// Home Wi-Fi, used only in maintenance mode (Station, never Access Point).
#define WIFI_SSID "CHANGE_ME"
#define WIFI_PASS "CHANGE_ME"

// HTTP Basic Auth for the maintenance pages (/logs, /health, /ota, /update).
#define MAINT_USER "admin"
#define MAINT_PASS "CHANGE_ME"

// Six-digit BLE pairing PIN typed on the phone (000000-999999; avoid trivial ones).
// Replace CHANGE_ME with digits only, no quotes, no leading zeros in the literal
// (e.g. 482913). A PIN like 012345 must be written as 12345.
#define BLE_PASSKEY CHANGE_ME
