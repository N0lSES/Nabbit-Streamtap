// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - draws the plugin window in Nabbit's HUD style.
// Same grays, letters and shapes as Nabbit's dark theme (src/look.css): square corners,
// no colors, one block of dither where something ends.
#include "editor_paint.h"

#include <cmath>
#include <shlwapi.h>

namespace streamtap {

using namespace Gdiplus;

namespace {

// Nabbit's two grays and the light one
const Color kBtn (255, 0x2c, 0x2c, 0x2b);
const Color kText (255, 0xeb, 0xeb, 0xe6);
const Color kMuted (255, 0xbf, 0xbf, 0xba);

std::wstring wide (const std::string& s)
{
	if (s.empty ())
		return {};
	const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), nullptr, 0);
	std::wstring w ((size_t)n, L'\0');
	MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), w.data (), n);
	return w;
}

const StringFormat& typo ()
{
	static StringFormat* f = [] {
		auto* sf = StringFormat::GenericTypographic ()->Clone ();
		sf->SetFormatFlags (sf->GetFormatFlags () | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
		return sf;
	}();
	return *f;
}

float textWidth (Graphics& g, const std::wstring& s, const Font& font)
{
	if (s.empty ())
		return 0;
	RectF box;
	g.MeasureString (s.c_str (), (INT)s.size (), &font, PointF (0, 0), &typo (), &box);
	return box.Width;
}

// Cut text to fit, ending in "…".
std::wstring fit (Graphics& g, std::wstring s, const Font& font, float width)
{
	if (textWidth (g, s, font) <= width)
		return s;
	while (!s.empty () && textWidth (g, s + L"\u2026", font) > width)
		s.pop_back ();
	return s + L"\u2026";
}

void fillRect (Graphics& g, const Color& c, float x, float y, float w, float h)
{
	SolidBrush b (c);
	g.FillRectangle (&b, x, y, w, h);
}

// Words, in a line as high as h.
void text (Graphics& g, const Font& font, const std::wstring& s, const Color& c, float x, float y, float h = 16)
{
	SolidBrush brush (c);
	g.DrawString (s.c_str (), (INT)s.size (), &font, PointF (x, y + (h - 16) / 2), &typo (), &brush);
}

void meter (Graphics& g, float y, float level, float hold)
{
	const int segs = (kViewWidth - 16 - 32) / 4; // (the empty ones are in the picture behind)
	const int lit = (int)std::lround (level * segs), holdSeg = (int)std::lround (hold * segs);
	for (int i = 0; i < segs; ++i)
		if (i < lit || (holdSeg > 0 && i == holdSeg - 1))
			fillRect (g, i < lit ? kText : kMuted, 32 + i * 4.0f, y + 1, 3, 10);
}

} // namespace

// ---------------------------------------------------------------------------------------------
Theme::~Theme ()
{
	picture.reset ();
	if (pictureStream)
		pictureStream->Release ();
}

bool Theme::load (const std::vector<Blob>& fonts, Blob picturePng)
{
	for (const Blob& b : fonts)
	{
		if (!b.data || !b.size)
			continue;
		auto pfc = std::make_unique<PrivateFontCollection> ();
		const Status st = pfc->AddMemoryFont (b.data, (INT)b.size);
		FontFamily fam;
		INT found = 0;
		if (st == Ok && pfc->GetFamilyCount () > 0)
			pfc->GetFamilies (1, &fam, &found);
		WCHAR name[LF_FACESIZE] = {};
		if (found == 1)
			fam.GetFamilyName (name);
		const std::wstring n (name);
		report += L"font " + std::to_wstring (b.size) + L" bytes: status " + std::to_wstring ((int)st) + L", family \"" + n +
		          L"\"\n";
		if (found != 1)
			continue;
		letters.reset (fam.Clone ());
		collections.push_back (std::move (pfc));
	}
	fallback = std::make_unique<FontFamily> (L"Consolas");
	if (fallback->GetLastStatus () != Ok)
		fallback.reset (FontFamily::GenericMonospace ()->Clone ());

	if (picturePng.data && picturePng.size)
	{
		pictureStream = SHCreateMemStream ((const BYTE*)picturePng.data, (UINT)picturePng.size);
		if (pictureStream)
		{
			picture.reset (Bitmap::FromStream (pictureStream));
			if (picture && picture->GetLastStatus () != Ok)
				picture.reset ();
		}
	}
	return letters && picture;
}

const FontFamily& Theme::family () const { return letters ? *letters : *fallback; }

float meterPosition (float peak)
{
	if (peak <= 0.001f) // below -60 dB
		return 0;
	const float db = 20.0f * std::log10 (peak);
	return std::clamp ((db + 60.0f) / 60.0f, 0.0f, 1.0f);
}

RectF buttonRect () { return RectF ((REAL)kViewWidth - 16 - 104, 260, 104, 28); }

// ---------------------------------------------------------------------------------------------
void paint (Graphics& g, const Theme& th, const ViewModel& m)
{
	const float W = (float)kViewWidth;
	g.SetSmoothingMode (SmoothingModeNone);
	g.SetPixelOffsetMode (PixelOffsetModeHalf);
	g.SetTextRenderingHint (TextRenderingHintAntiAliasGridFit);
	g.SetInterpolationMode (InterpolationModeNearestNeighbor);

	// Everything that never changes is one picture: the background, the rabbit, the name, the lines and the empty meters.
	fillRect (g, Color (255, 0x14, 0x14, 0x14), 0, 0, W, (float)kViewHeight);
	if (th.picture)
		g.DrawImage (th.picture.get (), RectF (0, 0, W, (float)kViewHeight), 0, 0, (REAL)th.picture->GetWidth (),
		             (REAL)th.picture->GetHeight (), UnitPixel);

	const Font font (&th.family (), 16.0f, FontStyleRegular, UnitPixel);
	text (g, font, L"Nabbit Streamtap", kText, 30, 0, 26);
	text (g, font, L"Nabbit, DAW to Discord", kMuted, 62, 66);

	// ---- What it's doing (top right) ----
	{
		const wchar_t* label = L"Off";
		bool dot = false;
		switch (m.state)
		{
			case ViewState::Playing: label = L"Live"; dot = true; break;
			case ViewState::Waiting: label = L"Standby"; break;
			case ViewState::Starting: label = L"Searching"; break;
			case ViewState::NoDevice: label = L"No device"; dot = true; break;
			case ViewState::NotConnected: label = L"Not linked"; break;
			case ViewState::Off: break;
		}
		const bool live = m.state == ViewState::Playing;
		const float tw = textWidth (g, label, font), bw = tw + (dot ? 34 : 20), bx = W - 16 - bw;
		if (!live)
			fillRect (g, kBtn, bx, 44, bw, 24);
		if (dot && (!live || std::fmod (m.time, 1.2) < 0.8))
			fillRect (g, kText, bx + 10, 52, 8, 8);
		text (g, font, label, kText, bx + (dot ? 24 : 10), 44, 24);
	}

	// ---- Output ----
	text (g, font, L"Output", kMuted, 16, 102);
	{
		const std::wstring dev = m.device.empty () ? std::wstring (L"\u2014") : wide (m.device);
		text (g, font, fit (g, dev, font, W - 32), kText, 16, 125, 18);

		std::wstring detail;
		Color c = kMuted;
		if (!m.note.empty () && m.state == ViewState::NoDevice)
		{
			detail = wide (m.note);
			c = kText;
		}
		else if (m.state == ViewState::NotConnected)
		{
			detail = L"Reopen the plugin window to reconnect";
			c = kText;
		}
		else if (m.state == ViewState::Off)
			detail = L"Plugin switched off";
		else if (m.state == ViewState::Starting)
			detail = L"Looking for the output device\u2026";
		else if (m.rate)
			detail = std::to_wstring (m.rate) + L" Hz, about " + std::to_wstring (m.delayMs) + L" ms delay" +
			         (m.state == ViewState::Waiting ? L", no signal" : L"");
		text (g, font, fit (g, detail, font, W - 32), c, 16, 146, 18);
	}

	// ---- Signal ----
	text (g, font, L"Signal", kMuted, 16, 170);
	text (g, font, L"L", kMuted, 16, 197);
	text (g, font, L"R", kMuted, 16, 212);
	meter (g, 199, m.levelL, m.holdL);
	meter (g, 214, m.levelR, m.holdR);
	for (int db : {-48, -24, -12, -6, 0})
	{
		const std::wstring t = db == -48 ? L"-48 dB" : std::to_wstring (db);
		const float tw = textWidth (g, t, font), p = 32 + (db + 60.0f) / 60.0f * (W - 48);
		text (g, font, t, kMuted, std::floor (std::min (p - tw / 2, W - 16 - tw)), 230);
	}

	// ---- Along the bottom ----
	text (g, font, L"Discord: Go Live, your DAW, Sound on", kMuted, 16, 256);
	text (g, font, L"v" + wide (m.version), kMuted, 16, 276);
	{
		const RectF b = buttonRect ();
		const wchar_t* label = L"device.txt";
		const float tw = textWidth (g, label, font), x = std::floor (b.X + (b.Width - tw) / 2);
		text (g, font, label, kText, x, b.Y, b.Height - 2);
		if (!m.buttonHover)
			fillRect (g, kText, x, b.Y + 23, tw, 1);
		else // a stroke that breaks up, like Nabbit's
			for (int i = 0; i < (int)tw / 2; ++i)
				for (int j = 0; j < 2; ++j)
					if (i < (int)tw / 2 - 8 || ((i + j) % 2 == 0 && i < (int)tw / 2 - 1))
						fillRect (g, kText, x + i * 2.0f, b.Y + 22 + j * 2.0f, 2, 2);
	}
}

} // namespace streamtap
