// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - draws the plugin window in Nabbit's HUD style (Windows, GDI+).
// Kept apart from the window code so a test program can render it to a PNG.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h> // GDI+ needs it, and WIN32_LEAN_AND_MEAN leaves it out
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

#include <memory>
#include <string>
#include <vector>

namespace streamtap {

// Window size in logical pixels (at 100 % scaling).
constexpr int kViewWidth = 460;
constexpr int kViewHeight = 300;

// The letters and the picture behind them, loaded once from memory (the plugin's resources, or files in the test).
class Theme
{
public:
	struct Blob
	{
		const void* data;
		size_t size;
	};
	// fonts: IBM VGA. picture: what's behind everything (assets/window.png).
	bool load (const std::vector<Blob>& fonts, Blob picturePng);
	~Theme ();

	// One collection per font file: GDI+ keeps only the first family added from memory to a collection.
	std::vector<std::unique_ptr<Gdiplus::PrivateFontCollection>> collections;
	std::unique_ptr<Gdiplus::FontFamily> letters; // null = fall back to Consolas
	std::unique_ptr<Gdiplus::Bitmap> picture;
	IStream* pictureStream = nullptr;
	std::wstring report; // what loading found, for the test program

	const Gdiplus::FontFamily& family () const;

private:
	std::unique_ptr<Gdiplus::FontFamily> fallback;
};

enum class ViewState
{
	Off,
	Starting,
	Playing,
	Waiting,
	NoDevice,
	NotConnected, // the window could not find its plugin instance
};

struct ViewModel
{
	ViewState state = ViewState::Off;
	std::string device;   // UTF-8
	std::string note;     // UTF-8, shown instead of the details when there is a problem
	unsigned rate = 0, delayMs = 0;
	float levelL = 0, levelR = 0; // 0..1 on the meter scale (already smoothed)
	float holdL = 0, holdR = 0;   // peak hold, 0..1
	double time = 0;              // seconds, drives the animations
	bool buttonHover = false;
	const char* version = "1.0.0";
};

// Draws everything in logical pixels; set a scale transform on g for high-DPI.
void paint (Gdiplus::Graphics& g, const Theme& theme, const ViewModel& m);

// Where the "device.txt" button is, in logical pixels.
Gdiplus::RectF buttonRect ();

// Meter scale: decibels from -60 to 0 mapped to 0..1.
float meterPosition (float linearPeak);

} // namespace streamtap
