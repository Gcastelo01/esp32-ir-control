#pragma once
// Non-secret configuration and the BLE protocol contract (mirrored in docs/app.js
// and documented in README "Protocolo BLE"). Secrets live in secrets.h.
#include <stdint.h>

#define FW_VERSION "2.0.0"

// ---- Hardware (ESP32-C3 SuperMini) ----
#define IR_SEND_PIN 4        // IR LED via 220 ohm, no driver transistor
#define BOOT_BUTTON_PIN 9    // BOOT button; read only after boot, never at reset

// ---- IR ----
#define IR_REPEATS 0
#define IR_QUEUE_LENGTH 4            // short: stale commands are refused, not piled up
#define NEC_FRAME_PERIOD_MS 110      // NEC frame-to-frame period (108 ms + margin)

// ---- BLE ----
#define BLE_DEVICE_NAME "ESP32-IR-Remote"
#define BLE_SERVICE_UUID "e34217b6-9628-4e1f-8628-75432bd1ed25"
#define BLE_CHR_COMMAND_UUID "c6cdc29b-c6c1-4d87-a851-f03bf767bf07"  // write (with response), auth
#define BLE_CHR_EVENT_UUID "625f328c-38af-4185-b255-28cd7f77bf48"    // notify
#define BLE_CHR_STATUS_UUID "f5a4da14-53a8-4b71-976d-b5926be0c320"   // read (auth) + notify
#define BLE_PAIRING_WINDOW_MS (120UL * 1000)  // after boot / BOOT press; always open with 0 bonds
#define BLE_BOOT_LONG_PRESS_MS 5000           // hold BOOT 5 s: erase all bonds
#define BLE_UNAUTH_TIMEOUT_MS (30UL * 1000)   // drop links that do not authenticate

#define PROTO_VERSION 1

// Command write: [op, seq, arg]  (3 bytes)
enum : uint8_t {
  OP_SEND_IR = 0x01,    // arg = IR_CODES index
  OP_MAINT_ON = 0x02,   // arg ignored
  OP_MAINT_OFF = 0x03,  // arg ignored
};

// Event notify: [seq, status, arg]  (3 bytes; arg echoes the command arg)
enum : uint8_t {
  EV_ACCEPTED = 0x00,        // queued / request taken; NOT yet transmitted
  EV_DONE = 0x01,            // IR frame emitted by the LED (projector reception unknown)
  EV_ERR_BAD_REQUEST = 0x80,
  EV_ERR_UNKNOWN_CODE = 0x81,
  EV_ERR_BUSY = 0x82,        // IR queue full; command dropped, client must not auto-retry
  EV_ERR_NOT_AUTH = 0x83,
  EV_ERR_IR_FAILED = 0x84,
  EV_ERR_MAINT = 0x85,
};

// Status value (14 bytes, little-endian):
//  0 u8  PROTO_VERSION
//  1 u8  maint state (MaintState)
//  2 u8[4] IPv4 (0.0.0.0 when none)
//  6 u16 maintenance seconds left before auto-off
//  8 u32 uptime seconds
// 12 u8  IR queue depth
// 13 u8  flags: bit0 pairing window open, bit1 OTA in progress
enum MaintState : uint8_t { MAINT_OFF = 0, MAINT_CONNECTING = 1, MAINT_ON = 2, MAINT_FAILED = 3 };
#define STATUS_FLAG_PAIRING 0x01
#define STATUS_FLAG_OTA 0x02

// ---- Maintenance (Wi-Fi STA + HTTP) ----
#define MAINT_HOSTNAME "esp32-ir"
#define MAINT_CONNECT_TIMEOUT_MS (30UL * 1000)
#define MAINT_IDLE_TIMEOUT_MS (10UL * 60 * 1000)

// ---- Logs ----
#define LOG_LINES 48
#define LOG_LINE_LEN 96
