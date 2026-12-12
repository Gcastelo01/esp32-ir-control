#include <Arduino.h>
#include <NimBLEDevice.h>
#include <atomic>
#include "config.h"
#include "secrets.h"
#include "ir_codes.h"
#include "ir_engine.h"
#include "maintenance.h"
#include "logging.h"
#include "ble_server.h"

static_assert(BLE_PASSKEY >= 0 && BLE_PASSKEY <= 999999, "BLE_PASSKEY must be 0..999999");

#define MAX_CONN 3
#define NO_HANDLE 0xFFFF

static NimBLEServer* srv;
static NimBLECharacteristic* evChr;
static NimBLECharacteristic* stChr;

// ---- connection table (host task writes, loop reads) ----
struct Conn { uint16_t handle; bool authorized; uint32_t since; };
static Conn conns[MAX_CONN + 1];
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

static void connAdd(uint16_t h) {
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle == NO_HANDLE) { c = {h, false, millis()}; break; }
  portEXIT_CRITICAL(&mux);
}
static void connRemove(uint16_t h) {
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle == h) c.handle = NO_HANDLE;
  portEXIT_CRITICAL(&mux);
}
static bool connAuthorized(uint16_t h) {
  bool ok = false;
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle == h && c.authorized) ok = true;
  portEXIT_CRITICAL(&mux);
  return ok;
}
static void connAuthorize(uint16_t h) {
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle == h) c.authorized = true;
  portEXIT_CRITICAL(&mux);
}

// ---- pairing window ----
static std::atomic<uint32_t> windowEnd{0};
static std::atomic<bool> pairingLocked{false};  // set after repeated failures (passkey guessing)
static std::atomic<uint8_t> pairFails{0};
static void openWindow() {
  pairFails = 0;
  pairingLocked = false;
  windowEnd = millis() + BLE_PAIRING_WINDOW_MS;
  logf("Pairing window open");
}
static bool windowOpen() { return !pairingLocked && (int32_t)(windowEnd.load() - millis()) > 0; }
bool blePairingOpen() { return windowOpen() || (!pairingLocked && NimBLEDevice::getNumBonds() == 0); }
void bleOpenPairing() { openWindow(); }
int bleBondCount() { return NimBLEDevice::getNumBonds(); }
void bleUnpair() {
  NimBLEDevice::deleteAllBonds();
  logf("All bonds deleted");
  uint16_t hs[MAX_CONN + 1]; int n = 0;
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle != NO_HANDLE) hs[n++] = c.handle;
  portEXIT_CRITICAL(&mux);
  for (int i = 0; i < n; i++) srv->disconnect(hs[i]);  // a lost phone must not keep control
  openWindow();
}

// ---- events ----
static void notifyEvent(uint16_t conn, uint8_t seq, uint8_t status, uint8_t arg) {
  // Handles are reused: a queued result must not reach a different, unauthenticated peer.
  if (status != EV_ERR_NOT_AUTH && !connAuthorized(conn)) return;
  uint8_t v[3] = {seq, status, arg};
  if (!evChr->notify(v, 3, conn)) logf("event %02X to conn %u not delivered", status, conn);
}

static void onIrDone(uint8_t idx, uint8_t seq, uint16_t conn, bool ok) {
  notifyEvent(conn, seq, ok ? EV_DONE : EV_ERR_IR_FAILED, idx);
}

// ---- maintenance request (host task -> loop) ----
static struct { uint16_t conn; uint8_t seq; uint8_t op; } maintReq;
static std::atomic<bool> maintPending{false};

// ---- status ----
static uint8_t lastStatus[14];
static uint32_t lastStatusMs;

static void buildStatus(uint8_t s[14]) {
  s[0] = PROTO_VERSION;
  s[1] = maintState();
  maintIp(&s[2]);
  uint16_t left = maintSecondsLeft();
  s[6] = left & 0xFF; s[7] = left >> 8;
  uint32_t up = millis() / 1000;
  s[8] = up; s[9] = up >> 8; s[10] = up >> 16; s[11] = up >> 24;
  s[12] = irQueueDepth();
  s[13] = (blePairingOpen() ? STATUS_FLAG_PAIRING : 0) | (maintOtaInProgress() ? STATUS_FLAG_OTA : 0);
}

static void statusPoll() {
  static uint32_t lastPoll;
  if ((uint32_t)(millis() - lastPoll) < 100) return;  // no need to rebuild every loop pass
  lastPoll = millis();
  uint8_t s[14];
  buildStatus(s);
  stChr->setValue(s, 14);
  bool changed = memcmp(s + 1, lastStatus + 1, 5) != 0 || s[12] != lastStatus[12] || s[13] != lastStatus[13];
  bool periodic = s[1] != MAINT_OFF && (uint32_t)(millis() - lastStatusMs) >= 1000;
  if (!changed && !periodic) return;
  if (changed && (uint32_t)(millis() - lastStatusMs) < 200) return;  // rate limit
  memcpy(lastStatus, s, 14);
  lastStatusMs = millis();
  uint16_t hs[MAX_CONN + 1]; int n = 0;
  portENTER_CRITICAL(&mux);
  for (auto& c : conns) if (c.handle != NO_HANDLE && c.authorized) hs[n++] = c.handle;
  portEXIT_CRITICAL(&mux);
  for (int i = 0; i < n; i++) stChr->notify(s, 14, hs[i]);
}

// ---- callbacks ----
static bool secure(const NimBLEConnInfo& ci) { return ci.isEncrypted() && ci.isAuthenticated() && ci.isBonded(); }

class SrvCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& ci) override {
    connAdd(ci.getConnHandle());
    logf("BLE connect %u", ci.getConnHandle());
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo& ci, int reason) override {
    connRemove(ci.getConnHandle());
    logf("BLE disconnect %u (reason %d)", ci.getConnHandle(), reason);
  }
  uint32_t onPassKeyDisplay() override {
    if (blePairingOpen()) return BLE_PASSKEY;
    uint32_t r;
    do { r = esp_random() % 1000000; } while (r == (uint32_t)BLE_PASSKEY);
    logf("Pairing attempt refused: window closed");
    return r;
  }
  void onAuthenticationComplete(NimBLEConnInfo& ci) override {
    if (!secure(ci)) {
      logf("Auth incomplete on %u (enc=%d auth=%d bond=%d): disconnecting", ci.getConnHandle(),
           ci.isEncrypted(), ci.isAuthenticated(), ci.isBonded());
      // NimBLE (BLE_SM_LVL 0) stores Just Works bonds too: never keep an unauthenticated one.
      if (ci.isBonded() && !ci.isAuthenticated()) NimBLEDevice::deleteBond(ci.getIdAddress());
      if (!pairingLocked && ++pairFails >= 3) {
        pairingLocked = true;
        logf("3 failed pairings: pairing locked until BOOT press, 'pair' or reboot");
      }
      srv->disconnect(ci.getConnHandle());
      return;
    }
    connAuthorize(ci.getConnHandle());
    logf("Authorized %u", ci.getConnHandle());
  }
};

class CmdCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& ci) override {
    uint16_t conn = ci.getConnHandle();
    NimBLEAttValue v = chr->getValue();
    const uint8_t* d = v.data();
    size_t len = v.size();
    uint8_t seq = len >= 2 ? d[1] : 0, arg = len >= 3 ? d[2] : 0;
    if (!secure(ci)) { logf("Command from unauthorized %u", conn); notifyEvent(conn, seq, EV_ERR_NOT_AUTH, arg); return; }
    if (len != 3) { logf("Bad command length %u", (unsigned)len); notifyEvent(conn, seq, EV_ERR_BAD_REQUEST, arg); return; }
    switch (d[0]) {
      case OP_SEND_IR:
        if (arg >= IR_CODE_COUNT) { notifyEvent(conn, seq, EV_ERR_UNKNOWN_CODE, arg); return; }
        if (irEnqueue(arg, seq, conn)) notifyEvent(conn, seq, EV_ACCEPTED, arg);
        else { logf("IR queue full, dropped code %u", arg); notifyEvent(conn, seq, EV_ERR_BUSY, arg); }
        return;
      case OP_MAINT_ON:
      case OP_MAINT_OFF:
        if (maintPending.load()) { notifyEvent(conn, seq, EV_ERR_BUSY, arg); return; }
        maintReq = {conn, seq, d[0]};
        maintPending.store(true);
        notifyEvent(conn, seq, EV_ACCEPTED, arg);
        return;
      default:
        notifyEvent(conn, seq, EV_ERR_BAD_REQUEST, arg);
    }
  }
};

class StCb : public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo&) override {
    uint8_t s[14];
    buildStatus(s);
    chr->setValue(s, 14);
  }
};

// Bond store full: evict the oldest bond only for an authenticated pairing inside the window,
// otherwise refuse the write so a stranger cannot push the owner's phone out.
class DevCb : public NimBLEDeviceCallbacks {
  int onStoreStatus(ble_store_status_event* ev, void* arg) override {
    if (ev->event_code == BLE_STORE_EVENT_OVERFLOW &&
        (ev->overflow.obj_type == BLE_STORE_OBJ_TYPE_OUR_SEC || ev->overflow.obj_type == BLE_STORE_OBJ_TYPE_PEER_SEC) &&
        !(windowOpen() && ev->overflow.value->sec.authenticated)) {
      logf("Bond store full: new bond refused");
      return BLE_HS_ESTORE_CAP;
    }
    return ble_store_util_status_rr(ev, arg);
  }
};

static DevCb devCb;
static SrvCb srvCb;
static CmdCb cmdCb;
static StCb stCb;

void bleInit() {
  for (auto& c : conns) c.handle = NO_HANDLE;
  irInit(onIrDone);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  openWindow();

  NimBLEDevice::init(BLE_DEVICE_NAME);
  NimBLEDevice::setDeviceCallbacks(&devCb);
  ble_hs_cfg.sm_sc_only = 1;  // LE Secure Connections only: no crackable legacy pairing
  NimBLEDevice::setSecurityAuth(true, true, true);  // bonding, MITM, secure connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  // NOTE: setSecurityPasskey() is deliberately NOT called: NimBLE then ignores onPassKeyDisplay()
  // and the pairing window could not be enforced. BLE_PASSKEY is returned by the callback instead.

  srv = NimBLEDevice::createServer();
  srv->setCallbacks(&srvCb);
  NimBLEService* svc = srv->createService(BLE_SERVICE_UUID);
  NimBLECharacteristic* cmd = svc->createCharacteristic(
      BLE_CHR_COMMAND_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  cmd->setCallbacks(&cmdCb);
  evChr = svc->createCharacteristic(BLE_CHR_EVENT_UUID, NIMBLE_PROPERTY::NOTIFY);
  stChr = svc->createCharacteristic(BLE_CHR_STATUS_UUID,
      NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN | NIMBLE_PROPERTY::NOTIFY);
  stChr->setCallbacks(&stCb);
  uint8_t s[14];
  buildStatus(s);
  stChr->setValue(s, 14);
  memcpy(lastStatus, s, 14);
  srv->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(BLE_SERVICE_UUID);   // flags + 128-bit UUID = 21 bytes; name does not fit
  NimBLEAdvertisementData sr;
  sr.setName(BLE_DEVICE_NAME);
  adv->setScanResponseData(sr);
  adv->enableScanResponse(true);
  adv->start();
  logf("BLE up, %d bond(s)", NimBLEDevice::getNumBonds());
}

// ---- loop-side work ----
static void buttonPoll() {
  static bool down = false, longDone = false;
  static uint32_t t0 = 0, changed = 0;
  bool raw = digitalRead(BOOT_BUTTON_PIN) == LOW;
  uint32_t now = millis();
  if (raw != down && (uint32_t)(now - changed) > 30) {  // debounce
    changed = now;
    down = raw;
    if (down) { t0 = now; longDone = false; }
    else if (!longDone) { logf("BOOT short press"); openWindow(); }
  }
  if (down && !longDone && (uint32_t)(now - t0) >= BLE_BOOT_LONG_PRESS_MS) {
    longDone = true;
    bleUnpair();
  }
}

static void maintRequestPoll() {
  if (!maintPending.load()) return;
  auto r = maintReq;
  maintPending.store(false);
  if (r.op == OP_MAINT_ON) maintStart(); else maintStop();
  bool ok = r.op == OP_MAINT_ON ? maintState() != MAINT_OFF && maintState() != MAINT_FAILED : maintState() == MAINT_OFF;
  notifyEvent(r.conn, r.seq, ok ? EV_DONE : EV_ERR_MAINT, 0);
}

void blePoll() {
  buttonPoll();
  maintRequestPoll();

  uint16_t drop[MAX_CONN + 1]; int n = 0;
  portENTER_CRITICAL(&mux);
  for (auto& c : conns)
    if (c.handle != NO_HANDLE && !c.authorized && (uint32_t)(millis() - c.since) > BLE_UNAUTH_TIMEOUT_MS) drop[n++] = c.handle;
  portEXIT_CRITICAL(&mux);
  for (int i = 0; i < n; i++) { logf("Unauthenticated %u timed out", drop[i]); srv->disconnect(drop[i]); }

  statusPoll();

  static uint32_t lastAdv;
  if ((uint32_t)(millis() - lastAdv) > 1000) {
    lastAdv = millis();
    if (srv->getConnectedCount() < MAX_CONN && !NimBLEDevice::getAdvertising()->isAdvertising())
      NimBLEDevice::getAdvertising()->start();
  }
}
