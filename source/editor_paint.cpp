// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - draws the plugin window in Nabbit's HUD style.
// Same palette, fonts and shapes as Nabbit's dark theme (src/styles.css): square corners,
// 1 px rules, uppercase labels with wide letter spacing, tick strips and the red rabbit.
#include "editor_paint.h"

#include <cmath>
#include <shlwapi.h>

namespace streamtap {

using namespace Gdiplus;

namespace {

// Nabbit's dark palette
const Color kBg (255, 0x0c, 0x0c, 0x0c);
const Color kPanel (255, 0x15, 0x15, 0x14);
const Color kLine (255, 0x3a, 0x3a, 0x38);
const Color kSegOff (255, 0x24, 0x24, 0x22);
const Color kText (255, 0xe9, 0xe9, 0xe6);
const Color kMuted (255, 0x9c, 0x9c, 0x98);
const Color kHover (255, 0x20, 0x20, 0x1f);
const Color kRed (255, 0xff, 0x2a, 0x1f);

Color withAlpha (const Color& c, double a)
{
	return Color ((BYTE)std::clamp (a * 255.0, 0.0, 255.0), c.GetR (), c.GetG (), c.GetB ());
}

std::wstring wide (const std::string& s)
{
	if (s.empty ())
		return {};
	const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), nullptr, 0);
	std::wstring w ((size_t)n, L'\0');
	MultiByteToWideChar (CP_UTF8, 0, s.c_str (), (int)s.size (), w.data (), n);
	return w;
}

std::wstring upper (std::wstring s)
{
	if (!s.empty ())
		CharUpperBuffW (s.data (), (DWORD)s.size ());
	return s;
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

// Text with extra space between letters (CSS letter-spacing), as Nabbit's labels use.
float tracked (Graphics& g, const std::wstring& s, const Font& font, const Color& c, float x, float y, float spacing,
               bool draw = true)
{
	SolidBrush brush (c);
	for (wchar_t ch : s)
	{
		const wchar_t one[2] = {ch, 0};
		if (draw)
			g.DrawString (one, 1, &font, PointF (x, y), &typo (), &brush);
		x += textWidth (g, std::wstring (1, ch), font) + spacing;
	}
	return x - (s.empty () ? 0 : spacing);
}

float trackedWidth (Graphics& g, const std::wstring& s, const Font& font, float spacing)
{
	return tracked (g, s, font, kText, 0, 0, spacing, false);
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

// Same, for letter-spaced text.
std::wstring fitTracked (Graphics& g, std::wstring s, const Font& font, float spacing, float width)
{
	if (trackedWidth (g, s, font, spacing) <= width)
		return s;
	while (!s.empty () && trackedWidth (g, s + L"\u2026", font, spacing) > width)
		s.pop_back ();
	while (!s.empty () && s.back () == L' ')
		s.pop_back ();
	return s + L"\u2026";
}

void fillRect (Graphics& g, const Color& c, float x, float y, float w, float h)
{
	SolidBrush b (c);
	g.FillRectangle (&b, x, y, w, h);
}

// 1 px rule, crisp: drawn as a filled rectangle.
void hline (Graphics& g, const Color& c, float x0, float x1, float y) { fillRect (g, c, x0, y, x1 - x0, 1); }

void frame (Graphics& g, const Color& c, float x, float y, float w, float h)
{
	fillRect (g, c, x, y, w, 1);
	fillRect (g, c, x, y + h - 1, w, 1);
	fillRect (g, c, x, y, 1, h);
	fillRect (g, c, x + w - 1, y, 1, h);
}

// Nabbit's ".ticks": a 1 px line every 8 px, sliding left.
void ticks (Graphics& g, float x0, float x1, float y, float h, double time, const Color& c)
{
	const float shift = (float)std::fmod (time * 40.0, 8.0);
	for (float x = x0 - shift; x < x1; x += 8)
		if (x >= x0)
			fillRect (g, c, std::floor (x), y, 1, h);
}

// Nabbit's ".bars": the repeating 15 px pattern of 3, 1 and 4 px bars, sliding left.
void bars (Graphics& g, float x0, float x1, float y, float h, double time, const Color& c)
{
	static const float parts[][2] = {{0, 3}, {5, 1}, {9, 4}};
	const float shift = (float)std::fmod (time * 15.0 / 4.0 * 4.0, 15.0); // one tile every 4 s, like .bars.run
	g.SetClip (RectF (x0, y, x1 - x0, h));
	for (float t = x0 - shift; t < x1; t += 15)
		for (auto& p : parts)
			fillRect (g, c, std::floor (t + p[0]), y, p[1], h);
	g.ResetClip ();
}

// "■ LABEL ———" section heading with a code number on the right and a rule under it.
void section (Graphics& g, const Theme& th, const wchar_t* label, const wchar_t* code, float y)
{
	Font mono (&th.monoFamily (), 9.5f, FontStyleRegular, UnitPixel);
	Font pixel (&th.pixelFamily (), 8.0f, FontStyleRegular, UnitPixel);
	fillRect (g, kText, 16, y + 4, 5, 5);
	tracked (g, label, mono, kText, 28, y, 2.2f);
	const float cw = trackedWidth (g, code, pixel, 1.0f);
	tracked (g, code, pixel, kMuted, kViewWidth - 16 - cw, y + 1, 1.0f);
	hline (g, kLine, 16, kViewWidth - 16, y + 17);
}

void meter (Graphics& g, const Theme& th, const wchar_t* name, float y, float level, float hold)
{
	Font pixel (&th.pixelFamily (), 8.0f, FontStyleRegular, UnitPixel);
	tracked (g, name, pixel, kMuted, 16, y, 0);
	const float x0 = 32, x1 = kViewWidth - 16, h = 10;
	const int segs = (int)((x1 - x0) / 4);
	const int lit = (int)std::lround (level * segs);
	const int holdSeg = (int)std::lround (hold * segs);
	for (int i = 0; i < segs; ++i)
	{
		const float x = x0 + i * 4.0f;
		const bool hot = i >= (int)(segs * meterPosition (std::pow (10.0f, -3.0f / 20.0f))); // above -3 dB
		Color c = kSegOff;
		if (i < lit)
			c = hot ? kRed : kText;
		else if (holdSeg > 0 && i == holdSeg - 1)
			c = hot ? kRed : kMuted;
		fillRect (g, c, x, y + 1, 3, h);
	}
}

} // namespace

// ---------------------------------------------------------------------------------------------
Theme::~Theme ()
{
	logo.reset ();
	if (logoStream)
		logoStream->Release ();
}

bool Theme::load (const std::vector<Blob>& fonts, Blob logoPng)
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
		std::unique_ptr<FontFamily>* slot = nullptr;
		if (n == L"Space Mono")
			slot = fam.IsStyleAvailable (FontStyleRegular) && !mono ? &mono : &monoBold;
		else if (n == L"Michroma")
			slot = &display;
		else if (n == L"Silkscreen")
			slot = &pixel;
		if (slot)
			slot->reset (fam.Clone ());
		collections.push_back (std::move (pfc));
	}
	fallbackMono = std::make_unique<FontFamily> (L"Consolas");
	if (fallbackMono->GetLastStatus () != Ok)
		fallbackMono.reset (FontFamily::GenericMonospace ()->Clone ());
	fallbackSans = std::make_unique<FontFamily> (L"Segoe UI");
	if (fallbackSans->GetLastStatus () != Ok)
		fallbackSans.reset (FontFamily::GenericSansSerif ()->Clone ());

	if (logoPng.data && logoPng.size)
	{
		logoStream = SHCreateMemStream ((const BYTE*)logoPng.data, (UINT)logoPng.size);
		if (logoStream)
		{
			logo.reset (Bitmap::FromStream (logoStream));
			if (logo && logo->GetLastStatus () != Ok)
				logo.reset ();
		}
	}
	return mono && monoBold && display && pixel && logo;
}

const FontFamily& Theme::monoFamily () const { return mono ? *mono : *fallbackMono; }
const FontFamily& Theme::monoBoldFamily () const { return monoBold ? *monoBold : monoFamily (); }
const FontFamily& Theme::displayFamily () const { return display ? *display : *fallbackSans; }
const FontFamily& Theme::pixelFamily () const { return pixel ? *pixel : (mono ? *mono : *fallbackMono); }

float meterPosition (float peak)
{
	if (peak <= 0.001f) // below -60 dB
		return 0;
	const float db = 20.0f * std::log10 (peak);
	return std::clamp ((db + 60.0f) / 60.0f, 0.0f, 1.0f);
}

RectF buttonRect () { return RectF ((REAL)kViewWidth - 16 - 104, 260, 104, 26); }

// ---------------------------------------------------------------------------------------------
void paint (Graphics& g, const Theme& th, const ViewModel& m)
{
	const float W = (float)kViewWidth;
	g.SetSmoothingMode (SmoothingModeNone);
	g.SetPixelOffsetMode (PixelOffsetModeHalf);
	g.SetTextRenderingHint (TextRenderingHintAntiAliasGridFit);
	g.SetInterpolationMode (InterpolationModeHighQualityBicubic);

	fillRect (g, kBg, 0, 0, W, (float)kViewHeight);

	Font mono9 (&th.monoFamily (), 9.5f, FontStyleRegular, UnitPixel);
	Font mono8 (&th.monoFamily (), 8.5f, FontStyleRegular, UnitPixel);
	Font monoBold (&th.monoBoldFamily (), 13.0f, FontStyleBold, UnitPixel);
	Font display (&th.displayFamily (), 15.0f, FontStyleRegular, UnitPixel);
	Font pixel (&th.pixelFamily (), 8.0f, FontStyleRegular, UnitPixel);

	// ---- Title bar: "NABBIT // _ST1;" and running ticks (like Nabbit's own title bar) ----
	fillRect (g, kPanel, 0, 0, W, 26);
	hline (g, kText, 0, W, 25);
	if (th.logo)
		g.DrawImage (th.logo.get (), RectF (10, 6, 14, 14));
	float x = tracked (g, L"NABBIT", mono8, kText, 30, 7.5f, 1.3f);
	x = tracked (g, L" // _ST1;", mono8, kMuted, x + 1.3f, 7.5f, 1.3f);
	ticks (g, x + 14, W - 12, 9, 8, m.time, withAlpha (kText, 0.3));

	// ---- Brand: the rabbit, STREAMTAP, subtitle ----
	if (th.logo)
	{
		const float pulse = 0.85f + 0.15f * (float)(0.5 + 0.5 * std::sin (m.time * 2.0 * 3.14159265 / 2.6)); // hud-pulse
		ImageAttributes ia;
		ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, pulse, 0}, {0, 0, 0, 0, 1}}};
		ia.SetColorMatrix (&cm);
		g.SetSmoothingMode (SmoothingModeHighQuality);
		g.DrawImage (th.logo.get (), RectF (16, 38, 36, 36), 0, 0, (REAL)th.logo->GetWidth (), (REAL)th.logo->GetHeight (),
		             UnitPixel, &ia);
		g.SetSmoothingMode (SmoothingModeNone);
	}
	tracked (g, L"STREAMTAP", display, kText, 62, 40, 1.2f);
	tracked (g, L"NABBIT \u00B7 DAW TO DISCORD", mono8, kMuted, 63, 61, 1.6f);

	// ---- Status badge (top right) ----
	{
		const wchar_t* label = L"OFF";
		Color edge = kLine, ink = kMuted, fill = kBg;
		bool dot = false, blink = false;
		switch (m.state)
		{
			case ViewState::Playing: label = L"LIVE"; edge = kText; ink = kBg; fill = kText; dot = true; blink = true; break;
			case ViewState::Waiting: label = L"STANDBY"; edge = kText; ink = kText; break;
			case ViewState::Starting: label = L"SEARCHING"; edge = kMuted; ink = kMuted; break;
			case ViewState::NoDevice: label = L"NO DEVICE"; edge = kRed; ink = kRed; dot = true; break;
			case ViewState::NotConnected: label = L"NOT LINKED"; edge = kRed; ink = kRed; break;
			case ViewState::Off: break;
		}
		const float tw = trackedWidth (g, label, pixel, 1.5f);
		const float bw = tw + (dot ? 30 : 20), bh = 22, bx = W - 16 - bw, by = 44;
		fillRect (g, fill, bx, by, bw, bh);
		frame (g, edge, bx, by, bw, bh);
		float tx = bx + 10;
		if (dot)
		{
			const bool on = !blink || std::fmod (m.time, 1.2) < 0.8;
			if (on)
				fillRect (g, kRed, tx, by + 8, 6, 6);
			tx += 10;
		}
		tracked (g, label, pixel, ink, tx, by + 6.5f, 1.5f);
	}

	bars (g, 16, W - 16, 86, 8, m.time, withAlpha (kText, 0.55));

	// ---- OUTPUT ----
	section (g, th, L"OUTPUT", L"01", 104);
	{
		const std::wstring dev = m.device.empty () ? std::wstring (L"\u2014") : wide (m.device);
		SolidBrush ink (m.device.empty () ? kMuted : kText);
		const std::wstring shown = fit (g, dev, monoBold, W - 32);
		g.DrawString (shown.c_str (), (INT)shown.size (), &monoBold, PointF (16, 128), &typo (), &ink);

		std::wstring detail;
		Color dc = kMuted;
		if (!m.note.empty () && (m.state == ViewState::NoDevice))
		{
			detail = upper (wide (m.note));
			dc = kRed;
		}
		else if (m.state == ViewState::NotConnected)
			detail = L"REOPEN THE PLUGIN WINDOW TO RECONNECT";
		else if (m.state == ViewState::Off)
			detail = L"PLUGIN SWITCHED OFF";
		else if (m.state == ViewState::Starting)
			detail = L"LOOKING FOR THE OUTPUT DEVICE\u2026";
		else if (m.rate)
			detail = std::to_wstring (m.rate) + L" HZ  \u00B7  ~" + std::to_wstring (m.delayMs) + L" MS DELAY" +
			         (m.state == ViewState::Waiting ? L"  \u00B7  NO SIGNAL" : L"");
		detail = fitTracked (g, detail, mono8, 1.4f, W - 32);
		tracked (g, detail, mono8, dc, 16, 150, 1.4f);
	}

	// ---- SIGNAL ----
	section (g, th, L"SIGNAL", L"02", 172);
	meter (g, th, L"L", 199, m.levelL, m.holdL);
	meter (g, th, L"R", 214, m.levelR, m.holdR);
	{
		// dB scale under the meters
		const float x0 = 32, x1 = W - 16;
		for (int db : {-48, -24, -12, -6, 0})
		{
			const float pos = (db + 60.0f) / 60.0f;
			const std::wstring t = db == 0 ? L"0 DB" : std::to_wstring (db);
			const float tw = trackedWidth (g, t, pixel, 0.5f);
			float tx = x0 + pos * (x1 - x0) - tw / 2;
			tx = std::min (tx, x1 - tw);
			fillRect (g, kLine, std::floor (x0 + pos * (x1 - x0)) - (db == 0 ? 1 : 0), 227, 1, 3);
			tracked (g, t, pixel, kMuted, tx, 231, 0.5f);
		}
	}

	// ---- Footer: hint, version, DEVICE.TXT button ----
	hline (g, kLine, 0, W, 250);
	tracked (g, L"DISCORD: GO LIVE \u2192 YOUR DAW \u2192 SOUND ON", mono8, kMuted, 16, 262, 1.0f);
	tracked (g, std::wstring (L"V") + wide (m.version), pixel, kMuted, 16, 278, 1.0f);
	{
		const RectF b = buttonRect ();
		if (m.buttonHover)
			fillRect (g, kText, b.X, b.Y, b.Width, b.Height);
		frame (g, m.buttonHover ? kText : kLine, b.X, b.Y, b.Width, b.Height);
		const wchar_t* label = L"DEVICE.TXT";
		const float tw = trackedWidth (g, label, mono8, 1.6f);
		tracked (g, label, mono8, m.buttonHover ? kBg : kText, b.X + (b.Width - tw) / 2, b.Y + 7.5f, 1.6f);
	}
}

} // namespace streamtap
