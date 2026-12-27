#pragma once

class SettingsStore;

// How the ticker is set up. Changes are made on its web page; this screen shows
// the way there.
namespace settings_screen {

void show(SettingsStore* settings);
void tick();   // every UI poll

}  // namespace settings_screen
