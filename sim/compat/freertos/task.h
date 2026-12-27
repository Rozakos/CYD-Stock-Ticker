#pragma once
#include "FreeRTOS.h"

using TaskHandle_t = void*;
inline TaskHandle_t xTaskGetHandle(const char*) { return nullptr; }
inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 4096; }
