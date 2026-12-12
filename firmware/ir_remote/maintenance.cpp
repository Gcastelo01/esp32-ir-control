#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <atomic>
#include "config.h"
#include "secrets.h"
#include "ir_codes.h"
#include "ir_engine.h"
#include "ble_server.h"
#include "logging.h"
#include "maintenance.h"

static WebServer server(80);
static std::atomic<uint8_t> state{MAINT_OFF};
static std::atomic<bool> ota{false};
static bool otaOk = false;
static uint32_t stateSince = 0;  // connect start
static uint32_t lastActivity = 0;
static bool routesDone = false;

static void setState(uint8_t s) { state = s; }

// ---- helpers ----
static void esc(String& o, const char* s, bool json) {
  for (; *s; s++) {
    char c = *s;
    if (json) {
      if (c == '"' || c == '\\') { o += '\\'; o += c; }
      else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04X", c); o += b; }
      else o += c;
    } else {
      switch (c) {
        case '&': o += F("&amp;"); break;
        case '<': o += F("&lt;"); break;
        case '>': o += F("&gt;"); break;
        case '"': o += F("&quot;"); break;
        case '\'': o += F("&#39;"); break;
        default: o += c;
      }
    }
  }
}

static bool auth() {
  if (server.authenticate(MAINT_USER, MAINT_PASS)) { lastActivity = millis(); return true; }
  server.requestAuthentication(BASIC_AUTH, "ESP32 IR", "Auth required");
  return false;
}

static void sendPage(const String& body, uint8_t refresh = 0) {
  String h = F("<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  if (refresh) { h += F("<meta http-equiv='refresh' content='"); h += refresh; h += F("'>"); }
  h += F("<title>ESP32 IR</title><style>body{font-family:system-ui,sans-serif;background:#0f1115;color:#f2f4f8;padding:20px}a{color:#4da3ff}pre{background:#171a21;padding:12px;border-radius:8px;white-space:pre-wrap;font-size:.85rem}</style></head><body>");
  h += body;
  h += F("</body></html>");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html; charset=utf-8", h);
}

// ---- routes ----
static void hIndex() {
  if (!auth()) return;
  String b = F("<h1>ESP32 IR Remote</h1><p>FW ");
  b += FW_VERSION;
  b += F("<br>Uptime ");
  b += millis() / 1000;
  b += F(" s<br>Maintenance state ");
  b += state.load();
  b += F("<br>Bonds ");
  b += bleBondCount();
  b += F("<br>Free heap ");
  b += ESP.getFreeHeap();
  b += F("</p><p><a href='/health'>/health</a> | <a href='/logs'>/logs</a> | <a href='/api/logs'>/api/logs</a> | <a href='/ota'>/ota</a></p>");
  sendPage(b);
}

static void hHealth() {
  if (!auth()) return;
  String j = F("{\"fw\":\"");
  j += FW_VERSION;
  j += F("\",\"build\":\"");
  j += __DATE__ " " __TIME__;
  j += F("\",\"uptime_s\":");
  j += millis() / 1000;
  j += F(",\"ip\":\"");
  j += WiFi.localIP().toString();
  j += F("\",\"rssi\":");
  j += WiFi.RSSI();
  j += F(",\"free_heap\":");
  j += ESP.getFreeHeap();
  j += F(",\"min_free_heap\":");
  j += ESP.getMinFreeHeap();
  j += F(",\"bonds\":");
  j += bleBondCount();
  j += F(",\"queue_depth\":");
  j += irQueueDepth();
  j += F(",\"ir_codes\":");
  j += (unsigned)IR_CODE_COUNT;
  j += F(",\"ir_pin\":");
  j += IR_SEND_PIN;
  j += '}';
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static void hLogs() {
  if (!auth()) return;
  String b = F("<h1>Logs</h1><p><a href='/'>Back</a> | <a href='/api/logs'>JSON</a></p><pre>");
  char l[LOG_LINE_LEN];
  for (size_t i = 0; logGet(i, l, sizeof l); i++) { esc(b, l, false); b += '\n'; }
  b += F("</pre>");
  sendPage(b, 3);
}

static void hApiLogs() {
  if (!auth()) return;
  String j = F("{\"logs\":[");
  char l[LOG_LINE_LEN];
  for (size_t i = 0; logGet(i, l, sizeof l); i++) {
    if (i) j += ',';
    j += '"'; esc(j, l, true); j += '"';
  }
  j += F("]}");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static void hOtaPage() {
  if (!auth()) return;
  sendPage(F("<h1>OTA update</h1><form method='POST' action='/update' enctype='multipart/form-data'>"
             "<input type='file' name='firmware' accept='.bin' required><br><br><button type='submit'>Update</button></form>"
             "<p><a href='/'>Back</a></p>"));
}

static void hUpdateDone() {
  if (!auth()) return;
  server.sendHeader("Connection", "close");
  if (otaOk && !Update.hasError()) {
    server.send(200, "text/plain", "Update OK. Rebooting...");
    logf("OTA done, rebooting");
    server.client().flush();
    delay(500);
    ESP.restart();
  } else {
    String m = "Update FAILED: ";
    m += Update.errorString();
    server.send(500, "text/plain", m);
    logf("%s", m.c_str());
  }
}

static void hUpdateUpload() {
  if (!server.authenticate(MAINT_USER, MAINT_PASS)) return;
  lastActivity = millis();
  HTTPUpload& u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    otaOk = false;
    ota = true;
    logf("OTA start: %s", u.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) logf("OTA begin: %s", Update.errorString());
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (Update.write(u.buf, u.currentSize) != u.currentSize) logf("OTA write: %s", Update.errorString());
  } else if (u.status == UPLOAD_FILE_END) {
    otaOk = Update.end(true);
    ota = false;
    if (otaOk) logf("OTA received %u bytes", (unsigned)u.totalSize);
    else logf("OTA end: %s", Update.errorString());
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaOk = false;
    ota = false;
    logf("OTA aborted");
  }
}

// ---- lifecycle ----
void maintInit() {
  WiFi.mode(WIFI_OFF);
  state = MAINT_OFF;
}

bool maintStart() {
  lastActivity = millis();
  if (state != MAINT_OFF && state != MAINT_FAILED) return true;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(MAINT_HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  stateSince = millis();
  setState(MAINT_CONNECTING);
  logf("Maintenance: connecting to Wi-Fi");
  return true;
}

void maintStop() {
  if (state == MAINT_OFF) return;
  if (ota) { logf("Maintenance: OTA in progress, not stopping"); return; }
  if (state == MAINT_ON) {
    server.stop();
    MDNS.end();
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  ota = false;
  setState(MAINT_OFF);
  logf("Maintenance: off");
}

void maintPoll() {
  uint8_t s = state;
  if (s == MAINT_CONNECTING) {
    if (WiFi.status() == WL_CONNECTED) {
      if (!routesDone) {
        server.on("/", HTTP_GET, hIndex);
        server.on("/health", HTTP_GET, hHealth);
        server.on("/logs", HTTP_GET, hLogs);
        server.on("/api/logs", HTTP_GET, hApiLogs);
        server.on("/ota", HTTP_GET, hOtaPage);
        server.on("/update", HTTP_POST, hUpdateDone, hUpdateUpload);
        routesDone = true;
      }
      server.begin();
      MDNS.begin(MAINT_HOSTNAME);
      lastActivity = millis();
      setState(MAINT_ON);
      logf("Maintenance: on, IP %s", WiFi.localIP().toString().c_str());
    } else if ((uint32_t)(millis() - stateSince) > MAINT_CONNECT_TIMEOUT_MS) {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      setState(MAINT_FAILED);
      logf("Maintenance: Wi-Fi connect timeout");
    }
  } else if (s == MAINT_ON) {
    server.handleClient();
    if (ota && (uint32_t)(millis() - lastActivity) > 60000) {  // upload died without ABORTED
      Update.abort();
      ota = false;
      logf("OTA stalled 60 s: aborted");
    }
    if (!ota && (uint32_t)(millis() - lastActivity) > MAINT_IDLE_TIMEOUT_MS) {
      logf("Maintenance: idle timeout");
      maintStop();
    }
  }
}

uint8_t maintState() { return state; }

void maintIp(uint8_t out[4]) {
  IPAddress ip = (state == MAINT_ON) ? WiFi.localIP() : IPAddress(0, 0, 0, 0);
  for (int i = 0; i < 4; i++) out[i] = ip[i];
}

uint16_t maintSecondsLeft() {
  if (state != MAINT_ON) return 0;
  uint32_t el = millis() - lastActivity;
  return el >= MAINT_IDLE_TIMEOUT_MS ? 0 : (MAINT_IDLE_TIMEOUT_MS - el) / 1000;
}

bool maintOtaInProgress() { return ota; }
