// Maya - Android helpers (Java side: MayaActivity)
#pragma once
#include <string>

namespace maya::android {

std::string files_dir();        // app folder in shared storage: settings, saves, maps
std::string storage_root();     // the phone's shared storage, e.g. /storage/emulated/0
bool has_file_access();
bool from_launcher();           // RecompLauncher opened Maya (the intent's RECOMPLAUNCHER extra)         // may read the game folder anywhere in shared storage
void request_file_access();     // opens the system's "all files access" screen (or asks)
void haptic_tick();             // a short vibration (touch controls)
void haptic_event(int ms, int amplitude);  // a longer one for game events (amplitude 1..255)
// Copies a picture into the phone's gallery (Pictures/Maya). False if it failed.
bool publish_picture(const std::string& path, const std::string& name);

// Battery temperature in tenths of a degree Celsius (-1000 if unknown), and the
// system's thermal status (PowerManager: 0 none, 1 light, 2 moderate, 3 severe ...;
// -1 if unknown, before Android 10).
int battery_temp();
int thermal_status();

// In-app updates (Updater.java). update_status() is
// "state\nversion\nprogress\nmessage\nnotes"; states as in Updater.java.
void update_check(bool manual); // looks for a newer release on GitHub, in the background
std::string update_status();
void update_install();          // downloads the new APK and opens the system installer

}  // namespace maya::android
