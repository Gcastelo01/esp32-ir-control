#pragma once
#include <stddef.h>

void logInit();
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
size_t logCount();
// Copies line i (0 = oldest) into out; returns false when i is out of range.
bool logGet(size_t i, char* out, size_t outLen);
