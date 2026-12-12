#pragma once
// Captured codes of the projector remote. The array ORDER is the BLE command
// index (see README "Protocolo BLE"); docs/app.js mirrors it. Append only.

#include <stdint.h>
#include <stddef.h>
#include <IRProtocol.h>  // decode_type_t only (declarations); IRremote.hpp lives in ir_engine.cpp

struct IRCode {
  const char* name;
  const char* protocol_name;
  decode_type_t protocol;
  uint16_t address;
  uint16_t command;
  uint64_t raw;
  uint16_t bits;
};

const IRCode IR_CODES[] = {
  {"power", "NEC", NEC, 0x57B8, 0xC, 0xF30C57B8ULL, 32},       // 0
  {"mute", "NEC", NEC, 0x57B8, 0xD, 0xF20D57B8ULL, 32},        // 1
  {"back", "NEC", NEC, 0x57B8, 0x1C, 0xE31C57B8ULL, 32},       // 2
  {"play_pause", "NEC", NEC, 0x57B8, 0x18, 0xE71857B8ULL, 32}, // 3
  {"forward", "NEC", NEC, 0x57B8, 0x1D, 0xE21D57B8ULL, 32},    // 4
  {"select", "NEC", NEC, 0x57B8, 0x12, 0xED1257B8ULL, 32},     // 5
  {"up", "NEC", NEC, 0x57B8, 0x10, 0xEF1057B8ULL, 32},         // 6
  {"down", "NEC", NEC, 0x57B8, 0x14, 0xEB1457B8ULL, 32},       // 7
  {"left", "NEC", NEC, 0x57B8, 0x11, 0xEE1157B8ULL, 32},       // 8
  {"right", "NEC", NEC, 0x57B8, 0x13, 0xEC1357B8ULL, 32},      // 9
  {"source", "NEC", NEC, 0x57B8, 0xE, 0xF10E57B8ULL, 32},      // 10
  {"menu", "NEC", NEC, 0x57B8, 0x16, 0xE91657B8ULL, 32},       // 11
  {"exit", "NEC", NEC, 0x57B8, 0x17, 0xE81757B8ULL, 32},       // 12
  {"vol_up", "NEC", NEC, 0x57B8, 0x1F, 0xE01F57B8ULL, 32},     // 13
  {"vol_down", "NEC", NEC, 0x57B8, 0x1E, 0xE11E57B8ULL, 32},   // 14
};

const size_t IR_CODE_COUNT = sizeof(IR_CODES) / sizeof(IR_CODES[0]);
