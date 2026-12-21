// SPDX-License-Identifier: GPL-3.0-or-later
// Renders the plugin window in each state to PNG files, to check the drawing without a DAW.
// Usage: paint_test <fonts folder> <logo.png> <output folder> [scale]
#include "editor_paint.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace Gdiplus;
using namespace streamtap;

static std::vector<char> readFile (const std::wstring& path)
{
	std::ifstream f (path.c_str (), std::ios::binary);
	return std::vector<char> ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char> ());
}

static bool pngClsid (CLSID& out)
{
	UINT n = 0, size = 0;
	GetImageEncodersSize (&n, &size);
	std::vector<BYTE> buf (size);
	auto* enc = (ImageCodecInfo*)buf.data ();
	GetImageEncoders (n, size, enc);
	for (UINT i = 0; i < n; ++i)
		if (std::wstring (enc[i].MimeType) == L"image/png")
		{
			out = enc[i].Clsid;
			return true;
		}
	return false;
}

int wmain (int argc, wchar_t** argv)
{
	if (argc < 4)
	{
		std::printf ("usage: paint_test <fonts folder> <logo.png> <output folder> [scale]\n");
		return 2;
	}
	const std::wstring fonts = argv[1], out = argv[3];
	const float scale = argc > 4 ? (float)_wtof (argv[4]) : 1.0f;

	ULONG_PTR token = 0;
	GdiplusStartupInput in;
	GdiplusStartup (&token, &in, nullptr);
	int rc = 0;
	{
		std::vector<std::vector<char>> data;
		for (const wchar_t* f : {L"SpaceMono-Regular.ttf", L"SpaceMono-Bold.ttf", L"Michroma-Regular.ttf", L"Silkscreen-Regular.ttf"})
			data.push_back (readFile (fonts + L"\\" + f));
		const std::vector<char> logo = readFile (argv[2]);
		std::vector<Theme::Blob> blobs;
		for (auto& d : data)
			blobs.push_back ({d.data (), d.size ()});

		Theme theme;
		const bool all = theme.load (blobs, {logo.data (), logo.size ()});
		for (size_t i = 0; i < data.size (); ++i)
			std::printf ("font file %zu: %zu bytes\n", i, data[i].size ());
		std::printf ("%ls", theme.report.c_str ());
		std::printf ("fonts and logo loaded: %s (mono %d, bold %d, display %d, pixel %d, logo %d)\n", all ? "yes" : "NO", !!theme.mono, !!theme.monoBold,
		             !!theme.display, !!theme.pixel, !!theme.logo);
		if (!all)
			rc = 1;

		CLSID png;
		pngClsid (png);

		struct Case
		{
			const wchar_t* name;
			ViewModel m;
		};
		std::vector<Case> cases;
		ViewModel live;
		live.state = ViewState::Playing;
		live.device = "CABLE Input (VB-Audio Virtual Cable)";
		live.rate = 48000;
		live.delayMs = 42;
		live.levelL = meterPosition (0.42f);
		live.levelR = meterPosition (0.80f);
		live.holdL = meterPosition (0.55f);
		live.holdR = meterPosition (0.93f);
		live.time = 0.3;
		cases.push_back ({L"live", live});

		ViewModel waiting = live;
		waiting.state = ViewState::Waiting;
		waiting.device = "Voicemeeter Input (VB-Audio Voicemeeter VAIO)";
		waiting.levelL = waiting.levelR = waiting.holdL = waiting.holdR = 0;
		waiting.buttonHover = true;
		cases.push_back ({L"standby", waiting});

		ViewModel none;
		none.state = ViewState::NoDevice;
		none.device = "Voicemeeter Input";
		none.note = "No output device named \"Voicemeeter AUX\" (from device.txt) is connected.";
		cases.push_back ({L"nodevice", none});

		ViewModel off;
		off.state = ViewState::Off;
		cases.push_back ({L"off", off});

		for (auto& c : cases)
		{
			const int w = (int)(kViewWidth * scale + 0.5f), h = (int)(kViewHeight * scale + 0.5f);
			Bitmap bmp (w, h, PixelFormat32bppPARGB);
			{
				Graphics g (&bmp);
				g.ScaleTransform (scale, scale);
				paint (g, theme, c.m);
			}
			const std::wstring file = out + L"\\" + c.name + L".png";
			if (bmp.Save (file.c_str (), &png, nullptr) != Ok)
			{
				std::printf ("could not save %ls\n", file.c_str ());
				rc = 1;
			}
		}
	}
	GdiplusShutdown (token);
	return rc;
}
