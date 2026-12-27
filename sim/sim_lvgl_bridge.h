#pragma once

#include <cstdint>
#include <string>

namespace sim_bridge {

enum class Mode { Headless, Window };

// Init LVGL display, input, and (if mode==Window) an SDL window.
void init(Mode mode, int width, int height);

// Pump SDL events + lv_timer_handler. Returns false when the user closes the
// window. In headless mode this just runs LVGL timers and always returns true.
bool tick();

// Write the current framebuffer to a PNG file. Returns true on success.
bool dump_png(const std::string& path);

// Inject a synthetic touch click at the given DISPLAY coordinates (in
// device pixels, 0..width / 0..height). Returns after `down_ms` of press
// and a release event. Useful for scripted UI checks from sim_main.
void inject_click(int x, int y, int down_ms = 60);

// The finger: down or up, at a place on the screen. LVGL reads it in tick().
void touch(bool down, int x, int y);

// Changes when any pixel on the screen does.
uint32_t checksum();

// One run of pixels straight into the framebuffer (the boot logo).
void fill_run(int x, int y, int w, uint16_t color);

void shutdown();

}  // namespace sim_bridge
