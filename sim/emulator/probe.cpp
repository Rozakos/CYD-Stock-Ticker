// Lets emulator.py look at the emulated board and touch it, over the serial
// line. One letter per command:
//   M  memory and stack left     S  picture of the screen
//   T x y  finger down   U  finger up     R  restart
#include <Arduino.h>
#include <lvgl.h>
#include <mbedtls/base64.h>

namespace {

SemaphoreHandle_t g_uiLock = nullptr;
bool              g_shot   = false;
int               g_x = -1, g_y = -1;   // of the finger, -1 when there is none

// The panel is not emulated. While a picture is wanted, its pixels go out here.
void flush(lv_display_t* display, const lv_area_t* a, uint8_t* pixels) {
  static uint8_t line[320 * 2 * 4 / 3 + 8];
  const int w = a->x2 - a->x1 + 1;
  for (int y = a->y1; g_shot && y <= a->y2; ++y) {
    size_t n = 0;
    mbedtls_base64_encode(line, sizeof(line), &n, pixels + (y - a->y1) * w * 2, w * 2);
    Serial.printf("@P %d %d %d ", (int)a->x1, y, w);
    Serial.write(line, n);
    Serial.println();
  }
  lv_display_flush_ready(display);
}

void touch(lv_indev_t*, lv_indev_data_t* data) {
  data->state = g_x >= 0 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (g_x < 0) return;
  data->point.x = g_x;
  data->point.y = g_y;
}

void report() {
  Serial.printf("@M free=%u largest=%u lowest=%u", (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());
  for (const char* task : {"ui", "net", "async_tcp"}) {
    if (TaskHandle_t t = xTaskGetHandle(task)) {
      Serial.printf(" %s=%u", task, (unsigned)uxTaskGetStackHighWaterMark(t));
    }
  }
  Serial.println();
}

void picture() {
  xSemaphoreTake(g_uiLock, portMAX_DELAY);
  g_shot = true;
  lv_obj_invalidate(lv_screen_active());
  lv_obj_invalidate(lv_layer_top());
  lv_refr_now(nullptr);
  g_shot = false;
  xSemaphoreGive(g_uiLock);
  Serial.println("@E");
}

void probe(void*) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(20));
    while (Serial.available()) {
      const String line = Serial.readStringUntil('\n');
      switch (line[0]) {
        case 'M': report(); break;
        case 'S': picture(); break;
        case 'T': sscanf(line.c_str() + 1, "%d %d", &g_x, &g_y); break;
        case 'U': g_x = g_y = -1; break;
        case 'R': ESP.restart();
      }
    }
  }
}

}  // namespace

// platformio.ini puts this in front of icon_store::begin(), the one place that
// is given the UI's lock and runs once the display exists.
extern "C" void __real__ZN10icon_store5beginEP15QueueDefinition(SemaphoreHandle_t);
extern "C" void __wrap__ZN10icon_store5beginEP15QueueDefinition(SemaphoreHandle_t uiLock) {
  __real__ZN10icon_store5beginEP15QueueDefinition(uiLock);
  g_uiLock = uiLock;
  lv_display_set_flush_cb(lv_display_get_default(), flush);
  lv_indev_set_read_cb(lv_indev_get_next(nullptr), touch);
  xTaskCreatePinnedToCore(probe, "probe", 8192, nullptr, 1, nullptr, 1);
}
