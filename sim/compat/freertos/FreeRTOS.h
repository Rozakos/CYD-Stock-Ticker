#pragma once
// Empty stub — semphr.h pulls in everything needed for the sim.

#include <cstdint>

#define portMAX_DELAY  ((uint32_t)0xFFFFFFFF)
#define pdMS_TO_TICKS(ms) (ms)

void sim_skip(uint32_t ms);
inline void vTaskDelay(uint32_t ms) { sim_skip(ms); }   // only the clock moves
inline void vTaskDelete(void*) {}
