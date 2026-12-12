#include <Arduino.h>
#include <stdarg.h>
#include "config.h"
#include "logging.h"

static char lines[LOG_LINES][LOG_LINE_LEN];
static size_t head = 0;   // next slot to write
static size_t count = 0;
static SemaphoreHandle_t mtx = nullptr;

void logInit() { mtx = xSemaphoreCreateMutex(); }

void logf(const char* fmt, ...) {
  char msg[LOG_LINE_LEN];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);

  if (mtx) xSemaphoreTake(mtx, portMAX_DELAY);
  snprintf(lines[head], LOG_LINE_LEN, "[%lu ms] %s", (unsigned long)millis(), msg);
  Serial.println(lines[head]);
  head = (head + 1) % LOG_LINES;
  if (count < LOG_LINES) count++;
  if (mtx) xSemaphoreGive(mtx);
}

size_t logCount() { return count; }

bool logGet(size_t i, char* out, size_t outLen) {
  if (mtx) xSemaphoreTake(mtx, portMAX_DELAY);
  bool ok = i < count;
  if (ok) {
    size_t start = (head + LOG_LINES - count) % LOG_LINES;
    strlcpy(out, lines[(start + i) % LOG_LINES], outLen);
  }
  if (mtx) xSemaphoreGive(mtx);
  return ok;
}
