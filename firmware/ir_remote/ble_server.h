#pragma once
#include <stdint.h>

void bleInit();
void blePoll();                 // call from loop(): BOOT button, timeouts, maint requests, status, advertising
void bleOpenPairing();          // open the pairing window
void bleUnpair();               // delete all bonds and open the window
int bleBondCount();
bool blePairingOpen();
