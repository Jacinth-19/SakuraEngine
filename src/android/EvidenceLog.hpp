#pragma once
// One place for a diagnostic from anywhere in the Android layer.
//
// It goes to logcat *and* to the app's own sakura-boot.log, because logcat is the channel that has
// repeatedly lost messages here: an emulator run once had the process alive and not a single SakuraEngine
// line in the buffer, which is why the file exists. A crash worth debugging has to leave a record somewhere
// that survives the crash, and the smoke test reads the file back.
//
// Defined in AndroidApp.cpp, where the boot log path is known.

#include <string>

namespace sakura::android {

void logEvidence(const std::string& message);

} // namespace sakura::android
