// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - where the settings live (Windows): %APPDATA%\Nabbit\Streamtap, created if missing.
#pragma once
#include <string>

namespace streamtap {
std::wstring settingsFolder ();
std::wstring deviceFile (); // %APPDATA%\Nabbit\Streamtap\device.txt, created with instructions if missing
}
