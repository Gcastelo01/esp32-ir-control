#pragma once
#include <stdint.h>

typedef void (*IrDoneCb)(uint8_t idx, uint8_t seq, uint16_t connHandle, bool ok);

void irInit(IrDoneCb cb);
bool irEnqueue(uint8_t idx, uint8_t seq, uint16_t connHandle);  // non-blocking; false when full
void irPoll();                                                  // call from loop()
uint8_t irQueueDepth();
