#include "Arduino.h"
#include "options.h"
#include "cpu_stats.h"

#ifdef ENABLE_CPU_STATISTIC

#include "esp_freertos_hooks.h"
#include "freertos/FreeRTOS.h"

static volatile uint32_t idleTicks[2] = {0, 0};
static TickType_t lastIdleTick[2] = {0, 0};
static uint32_t previousTicks[2] = {0, 0};
static int currentLoad[2] = {-1, -1};
static uint32_t lastSampleMs = 0;
static bool started = false;
static uint8_t activeCores = 1;

// Count at most once per FreeRTOS tick, even if another interrupt wakes the idle task.
static bool idleHook0() {
  TickType_t tick = xTaskGetTickCount();
  if (tick != lastIdleTick[0]) {
    lastIdleTick[0] = tick;
    __atomic_fetch_add(&idleTicks[0], 1, __ATOMIC_RELAXED);
  }
  return true;
}

#if !defined(CONFIG_FREERTOS_UNICORE) || !CONFIG_FREERTOS_UNICORE
static bool idleHook1() {
  TickType_t tick = xTaskGetTickCount();
  if (tick != lastIdleTick[1]) {
    lastIdleTick[1] = tick;
    __atomic_fetch_add(&idleTicks[1], 1, __ATOMIC_RELAXED);
  }
  return true;
}
#endif

void cpuStatsBegin() {
  if (started) return;

  lastIdleTick[0] = xTaskGetTickCount();
  lastIdleTick[1] = lastIdleTick[0];

  esp_err_t result0 = esp_register_freertos_idle_hook_for_cpu(idleHook0, 0);
  if (result0 != ESP_OK) {
    Serial.println("CPU stats: idle hook registration failed on core 0");
    return;
  }

#if !defined(CONFIG_FREERTOS_UNICORE) || !CONFIG_FREERTOS_UNICORE
  esp_err_t result1 = esp_register_freertos_idle_hook_for_cpu(idleHook1, 1);
  if (result1 == ESP_OK) {
    activeCores = 2;
  } else {
    Serial.println("CPU stats: idle hook registration failed on core 1");
  }
#endif

  previousTicks[0] = __atomic_load_n(&idleTicks[0], __ATOMIC_RELAXED);
  previousTicks[1] = __atomic_load_n(&idleTicks[1], __ATOMIC_RELAXED);
  lastSampleMs = millis();
  started = true;
}

void cpuStatsLoop() {
  if (!started) return;

  uint32_t now = millis();
  uint32_t elapsed = now - lastSampleMs;
  if (elapsed < 1000) return;

  uint64_t expectedTicks = ((uint64_t)elapsed * configTICK_RATE_HZ) / 1000ULL;
  if (expectedTicks == 0) expectedTicks = 1;

  for (uint8_t core = 0; core < activeCores; ++core) {
    uint32_t count = __atomic_load_n(&idleTicks[core], __ATOMIC_RELAXED);
    uint32_t idleDelta = count - previousTicks[core];
    previousTicks[core] = count;

    uint64_t idlePercent = ((uint64_t)idleDelta * 100ULL) / expectedTicks;
    if (idlePercent > 100) idlePercent = 100;
    currentLoad[core] = 100 - (int)idlePercent;
  }

  lastSampleMs = now;
}

int cpuStatsGetLoad(uint8_t core) {
  if (!started || core >= activeCores) return -1;
  return currentLoad[core];
}

uint8_t cpuStatsCoreCount() {
  return activeCores;
}

#else
void cpuStatsBegin() {}
void cpuStatsLoop() {}
#endif
