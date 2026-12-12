#pragma once
#include <stdint.h>

void maintInit();                 // Wi-Fi stays off
bool maintStart();                // non-blocking; no-op if already running
void maintStop();
void maintPoll();                 // call from loop()
uint8_t maintState();             // MaintState
void maintIp(uint8_t out[4]);
uint16_t maintSecondsLeft();
bool maintOtaInProgress();
