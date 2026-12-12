#include <Arduino.h>
#include "config.h"
#include "logging.h"
#include "ir_engine.h"
#include "ble_server.h"
#include "maintenance.h"

static void serialCmd(const char* c) {
  if (!strcmp(c, "help")) Serial.println("help status logs pair unpair 'maint on' 'maint off' reboot");
  else if (!strcmp(c, "status")) {
    uint8_t ip[4];
    maintIp(ip);
    Serial.printf("fw %s up %lus maint %u ip %u.%u.%u.%u bonds %d pairing %d queue %u heap %u\n", FW_VERSION,
                  millis() / 1000, maintState(), ip[0], ip[1], ip[2], ip[3], bleBondCount(), blePairingOpen(),
                  irQueueDepth(), (unsigned)ESP.getFreeHeap());
  } else if (!strcmp(c, "logs")) {
    char l[LOG_LINE_LEN];
    for (size_t i = 0; logGet(i, l, sizeof l); i++) Serial.println(l);
  } else if (!strcmp(c, "pair")) bleOpenPairing();
  else if (!strcmp(c, "unpair")) bleUnpair();
  else if (!strcmp(c, "maint on")) maintStart();
  else if (!strcmp(c, "maint off")) maintStop();
  else if (!strcmp(c, "reboot")) ESP.restart();
  else if (*c) Serial.println("unknown command (help)");
}

static void serialPoll() {
  static char buf[32];
  static size_t n = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { buf[n] = 0; n = 0; serialCmd(buf); }
    else if (n < sizeof(buf) - 1) buf[n++] = ch;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never block when no USB host is attached
  logInit();
  logf("ir_remote %s boot", FW_VERSION);
  maintInit();  // Wi-Fi off
  bleInit();    // also starts ir_engine
}

void loop() {
  irPoll();
  maintPoll();
  blePoll();
  serialPoll();
  delay(2);
}
