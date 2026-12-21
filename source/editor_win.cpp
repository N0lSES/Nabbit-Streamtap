// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - the plugin window on Windows: a child window that redraws ~30 times a second
// from the shared Status, with one button that opens device.txt in Notepad.
#include "editor.h"
#include "editor_paint.h"
#include "paths.h"
#include "resource_ids.h"

#include "pluginterfaces/base/fstrdefs.h"

#include <shellapi.h>
#include <windowsx.h>

#include <atomic>
#include <cmath>
#include <mutex>

using namespace Steinberg;

namespace streamtap {

namespace {

// ---- GDI+ and the theme: started with the first window, kept for the life of the plugin DLL ----
std::mutex themeLock;
ULONG_PTR gdiplusToken = 0;
Theme* sharedTheme = nullptr;

HMODULE thisModule ()
{
	HMODULE m = nullptr;
	GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                    reinterpret_cast<LPCWSTR> (&thisModule), &m);
	return m;
}

Theme::Blob resourceBlob (int id)
{
	HMODULE m = thisModule ();
	HRSRC r = FindResourceW (m, MAKEINTRESOURCEW (id), MAKEINTRESOURCEW (10)); // RT_RCDATA
	if (!r)
		return {nullptr, 0};
	HGLOBAL h = LoadResource (m, r);
	return {h ? LockResource (h) : nullptr, h ? (size_t)SizeofResource (m, r) : 0};
}

Theme* theme ()
{
	std::lock_guard<std::mutex> g (themeLock);
	if (!sharedTheme)
	{
		Gdiplus::GdiplusStartupInput in;
		Gdiplus::GdiplusStartup (&gdiplusToken, &in, nullptr);
		sharedTheme = new Theme;
		sharedTheme->load ({resourceBlob (IDR_FONT_MONO), resourceBlob (IDR_FONT_MONO_BOLD), resourceBlob (IDR_FONT_DISPLAY),
		                    resourceBlob (IDR_FONT_PIXEL)},
		                   resourceBlob (IDR_LOGO));
	}
	return sharedTheme;
}

const wchar_t* kClassName = L"NabbitStreamtapView";

} // namespace

// ---------------------------------------------------------------------------------------------
class EditorWindow
{
public:
	EditorWindow (HWND parent, Editor& owner, float scale) : owner (owner), scale (scale)
	{
		static std::once_flag registered;
		std::call_once (registered, [] {
			WNDCLASSEXW wc {};
			wc.cbSize = sizeof (wc);
			wc.style = CS_DBLCLKS;
			wc.lpfnWndProc = &EditorWindow::proc;
			wc.hInstance = thisModule ();
			wc.hCursor = LoadCursor (nullptr, IDC_ARROW);
			wc.lpszClassName = kClassName;
			RegisterClassExW (&wc);
		});
		hwnd = CreateWindowExW (0, kClassName, L"Nabbit Streamtap", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0,
		                        pixels (kViewWidth), pixels (kViewHeight), parent, nullptr, thisModule (), this);
		start = GetTickCount64 ();
		SetTimer (hwnd, 1, 33, nullptr);
	}

	~EditorWindow ()
	{
		if (hwnd)
		{
			KillTimer (hwnd, 1);
			SetWindowLongPtrW (hwnd, GWLP_USERDATA, 0);
			DestroyWindow (hwnd);
		}
		freeBuffer ();
	}

	void setScale (float s)
	{
		scale = s;
		if (hwnd)
			SetWindowPos (hwnd, nullptr, 0, 0, pixels (kViewWidth), pixels (kViewHeight), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
	}

private:
	int pixels (int logical) const { return (int)std::lround (logical * scale); }

	static LRESULT CALLBACK proc (HWND h, UINT msg, WPARAM wp, LPARAM lp)
	{
		if (msg == WM_NCCREATE)
			SetWindowLongPtrW (h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lp)->lpCreateParams);
		auto* self = (EditorWindow*)GetWindowLongPtrW (h, GWLP_USERDATA);
		if (self)
			switch (msg)
			{
				case WM_ERASEBKGND: return 1;
				case WM_PAINT: self->onPaint (); return 0;
				case WM_TIMER: self->onTimer (); return 0;
				case WM_MOUSEMOVE: self->onMouse (GET_X_LPARAM (lp), GET_Y_LPARAM (lp)); return 0;
				case WM_MOUSELEAVE: self->tracking = false; self->setHover (false); return 0;
				case WM_SETCURSOR:
					if (LOWORD (lp) == HTCLIENT)
					{
						SetCursor (LoadCursor (nullptr, self->hover ? IDC_HAND : IDC_ARROW));
						return TRUE;
					}
					break;
				case WM_LBUTTONUP:
					if (self->hit (GET_X_LPARAM (lp), GET_Y_LPARAM (lp)))
						self->openDeviceFile ();
					return 0;
			}
		return DefWindowProcW (h, msg, wp, lp);
	}

	bool hit (int x, int y) const
	{
		const Gdiplus::RectF b = buttonRect ();
		const float lx = x / scale, ly = y / scale;
		return lx >= b.X && lx < b.X + b.Width && ly >= b.Y && ly < b.Y + b.Height;
	}

	void setHover (bool on)
	{
		if (hover != on)
		{
			hover = on;
			InvalidateRect (hwnd, nullptr, FALSE);
		}
	}

	void onMouse (int x, int y)
	{
		if (!tracking)
		{
			TRACKMOUSEEVENT t {};
			t.cbSize = sizeof (t);
			t.dwFlags = TME_LEAVE;
			t.hwndTrack = hwnd;
			tracking = TrackMouseEvent (&t) != 0;
		}
		setHover (hit (x, y));
	}

	void openDeviceFile ()
	{
		const std::wstring path = deviceFile ();
		if (!path.empty ())
			ShellExecuteW (hwnd, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str (), nullptr, SW_SHOWNORMAL);
	}

	void onTimer ()
	{
		// Meters: fast attack, ~20 dB/s fall, peak hold for 1.5 s.
		const double now = (GetTickCount64 () - start) / 1000.0;
		const float dt = (float)std::min (0.25, now - lastTick);
		lastTick = now;
		float pl = 0, pr = 0;
		if (auto s = owner.status ())
			s->takePeaks (pl, pr);
		auto follow = [&] (float& level, float& hold, double& holdTime, float peak) {
			const float target = meterPosition (peak);
			level = target > level ? target : std::max (target, level - dt * 20.0f / 60.0f);
			if (target >= hold || now - holdTime > 1.5)
			{
				hold = target;
				holdTime = now;
			}
		};
		follow (levelL, holdL, holdTimeL, pl);
		follow (levelR, holdR, holdTimeR, pr);
		InvalidateRect (hwnd, nullptr, FALSE);
	}

	ViewModel model () const
	{
		ViewModel m;
		m.time = lastTick;
		m.levelL = levelL;
		m.levelR = levelR;
		m.holdL = holdL;
		m.holdR = holdR;
		m.buttonHover = hover;
		m.version = STREAMTAP_VERSION;
		auto s = owner.status ();
		if (!s)
		{
			m.state = ViewState::NotConnected;
			return m;
		}
		switch ((State)s->state.load ())
		{
			case State::Off: m.state = ViewState::Off; break;
			case State::Starting: m.state = ViewState::Starting; break;
			case State::Playing: m.state = ViewState::Playing; break;
			case State::Waiting: m.state = ViewState::Waiting; break;
			case State::NoDevice: m.state = ViewState::NoDevice; break;
		}
		s->getDevice (m.device, m.note);
		m.rate = s->rate;
		m.delayMs = s->delayMs;
		return m;
	}

	void freeBuffer ()
	{
		if (memDC)
		{
			SelectObject (memDC, oldBitmap);
			DeleteObject (bitmap);
			DeleteDC (memDC);
		}
		memDC = nullptr;
		bitmap = nullptr;
	}

	void onPaint ()
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint (hwnd, &ps);
		RECT rc;
		GetClientRect (hwnd, &rc);
		const int w = rc.right, h = rc.bottom;
		if (w > 0 && h > 0)
		{
			if (!memDC || w != bufW || h != bufH)
			{
				freeBuffer ();
				memDC = CreateCompatibleDC (dc);
				bitmap = CreateCompatibleBitmap (dc, w, h);
				oldBitmap = (HBITMAP)SelectObject (memDC, bitmap);
				bufW = w;
				bufH = h;
			}
			{
				Gdiplus::Graphics g (memDC);
				g.ScaleTransform (scale, scale);
				paint (g, *theme (), model ());
			}
			BitBlt (dc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
		}
		EndPaint (hwnd, &ps);
	}

	Editor& owner;
	float scale;
	HWND hwnd = nullptr;
	HDC memDC = nullptr;
	HBITMAP bitmap = nullptr, oldBitmap = nullptr;
	int bufW = 0, bufH = 0;
	ULONGLONG start = 0;
	double lastTick = 0, holdTimeL = 0, holdTimeR = 0;
	float levelL = 0, levelR = 0, holdL = 0, holdR = 0;
	bool hover = false, tracking = false;
};

// ---------------------------------------------------------------------------------------------
Editor::Editor (std::function<std::shared_ptr<Status> ()> find) : findStatus (std::move (find))
{
	ViewRect r (0, 0, kViewWidth, kViewHeight);
	setRect (r);
}

Editor::~Editor () { window.reset (); }

std::shared_ptr<Status> Editor::status () { return findStatus ? findStatus () : nullptr; }

tresult PLUGIN_API Editor::isPlatformTypeSupported (FIDString type)
{
	return FIDStringsEqual (type, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
}

void Editor::attachedToParent ()
{
	theme ();
	window = std::make_unique<EditorWindow> ((HWND)systemWindow, *this, scale);
}

void Editor::removedFromParent () { window.reset (); }

tresult PLUGIN_API Editor::setContentScaleFactor (ScaleFactor factor)
{
	if (factor <= 0 || std::fabs (factor - scale) < 0.001f)
		return kResultTrue;
	scale = factor;
	ViewRect r (0, 0, (int32)std::lround (kViewWidth * scale), (int32)std::lround (kViewHeight * scale));
	setRect (r);
	if (window)
		window->setScale (scale);
	if (plugFrame)
		plugFrame->resizeView (this, &r);
	return kResultTrue;
}

} // namespace streamtap
