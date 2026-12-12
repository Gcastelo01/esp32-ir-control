#define DISABLE_CODE_FOR_RECEIVER
#include <Arduino.h>
#include "config.h"   // IR_SEND_PIN
#include <IRremote.hpp>
#include "ir_codes.h"
#include "ir_engine.h"
#include "logging.h"

struct IrItem { uint8_t idx; uint8_t seq; uint16_t connHandle; };

static QueueHandle_t q;
static IrDoneCb done;
static uint32_t lastFrameMs;
static bool haveLast = false;

void irInit(IrDoneCb cb) {
  done = cb;
  q = xQueueCreate(IR_QUEUE_LENGTH, sizeof(IrItem));
  IrSender.begin();  // pin fixed at compile time by IR_SEND_PIN
  logf("IR ready on GPIO %d, %u codes", IR_SEND_PIN, (unsigned)IR_CODE_COUNT);
}

bool irEnqueue(uint8_t idx, uint8_t seq, uint16_t connHandle) {
  IrItem it = {idx, seq, connHandle};
  return xQueueSend(q, &it, 0) == pdTRUE;
}

uint8_t irQueueDepth() { return (uint8_t)uxQueueMessagesWaiting(q); }

void irPoll() {
  if (uxQueueMessagesWaiting(q) == 0) return;
  // Protocol frame spacing; leave the item queued (non-blocking) until it elapses.
  if (haveLast && (uint32_t)(millis() - lastFrameMs) < NEC_FRAME_PERIOD_MS) return;
  IrItem it;
  if (xQueueReceive(q, &it, 0) != pdTRUE) return;
  const IRCode& c = IR_CODES[it.idx];
  lastFrameMs = millis();
  haveLast = true;
  bool ok = IrSender.write(c.protocol, c.address, c.command, IR_REPEATS) > 0;
  logf("IR %s %s", c.name, ok ? "sent" : "FAILED");
  if (done) done(it.idx, it.seq, it.connHandle, ok);
}
