// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - Windows output (WASAPI shared mode).
//
// Which device it plays to, with no setup:
//   1. the name in %APPDATA%\Nabbit\Streamtap\device.txt, if that file has one ("default" = Windows default);
//   2. otherwise the first device whose name contains "CABLE Input" (VB-CABLE), then "Voicemeeter Input";
//   3. otherwise the Windows default output.
// What it is doing is written to %APPDATA%\Nabbit\Streamtap\status.txt.
// If the device goes away (unplugged, Voicemeeter restarted), it retries every 2 seconds.
// device.txt is looked at once a second: change it (by hand, or in Nabbit's Apps page) and the sound moves over.
#include "output.h"
#include "paths.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <initguid.h> // defines PKEY_Device_FriendlyName here (selectany, so no clash with uuid.lib)
#include <functiondiscoverykeys_devpkey.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace streamtap {

namespace {

template <class T> struct Com
{
	T* p = nullptr;
	Com () = default;
	Com (const Com&) = delete;
	Com& operator= (const Com&) = delete;
	~Com () { reset (); }
	void reset ()
	{
		if (p)
			p->Release ();
		p = nullptr;
	}
	T* operator-> () const { return p; }
	T** operator& () { return &p; }
	explicit operator bool () const { return p != nullptr; }
};

std::string utf8 (const wchar_t* s)
{
	if (!s || !*s)
		return {};
	const int n = WideCharToMultiByte (CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
	std::string out (n > 0 ? n - 1 : 0, '\0');
	if (n > 1)
		WideCharToMultiByte (CP_UTF8, 0, s, -1, out.data (), n, nullptr, nullptr);
	return out;
}

} // namespace

std::wstring settingsFolder ()
{
	const wchar_t* appdata = _wgetenv (L"APPDATA");
	if (!appdata || !*appdata)
		return {};
	std::wstring dir = std::wstring (appdata) + L"\\Nabbit";
	CreateDirectoryW (dir.c_str (), nullptr); // fine if it already exists
	dir += L"\\Streamtap";
	CreateDirectoryW (dir.c_str (), nullptr);
	return dir;
}

namespace {

std::wstring folder () { return settingsFolder (); }

void writeStatus (const std::string& text)
{
	const std::wstring dir = folder ();
	if (dir.empty ())
		return;
	if (FILE* f = _wfopen ((dir + L"\\status.txt").c_str (), L"wb"))
	{
		fwrite (text.data (), 1, text.size (), f);
		fputs ("\r\n", f);
		fclose (f);
	}
}

} // namespace

std::wstring deviceFile ()
{
	const std::wstring dir = settingsFolder ();
	if (dir.empty ())
		return {};
	const std::wstring path = dir + L"\\device.txt";
	if (GetFileAttributesW (path.c_str ()) == INVALID_FILE_ATTRIBUTES)
		if (FILE* nf = _wfopen (path.c_str (), L"wb"))
		{
			fputs ("# Nabbit Streamtap output device.\r\n"
			       "# Leave every line commented to pick automatically:\r\n"
			       "#   \"CABLE Input\" (VB-CABLE), then \"Voicemeeter Input\", then the Windows default output.\r\n"
			       "# Or write part of a device name on a line without '#', for example:\r\n"
			       "#   Voicemeeter AUX Input\r\n"
			       "# or the word: default\r\n"
			       "# Changes apply within a second or two of saving this file.\r\n",
			      nf);
			fclose (nf);
		}
	return path;
}

namespace {

// When device.txt was last written (0 = it isn't there), to notice a new choice while playing.
uint64_t deviceFileTime ()
{
	const std::wstring path = deviceFile ();
	WIN32_FILE_ATTRIBUTE_DATA a {};
	if (path.empty () || !GetFileAttributesExW (path.c_str (), GetFileExInfoStandard, &a))
		return 0;
	return ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

// First line of device.txt that is not empty and does not start with '#'.
std::string wantedDevice ()
{
	const std::wstring path = deviceFile ();
	if (path.empty ())
		return {};
	FILE* f = _wfopen (path.c_str (), L"rb");
	if (!f)
		return {};
	std::string result;
	char line[512];
	while (result.empty () && fgets (line, sizeof (line), f))
	{
		std::string s (line);
		if (s.size () >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
			s.erase (0, 3); // UTF-8 BOM from Notepad
		while (!s.empty () && (s.back () == '\n' || s.back () == '\r' || s.back () == ' ' || s.back () == '\t'))
			s.pop_back ();
		size_t start = s.find_first_not_of (" \t");
		if (start == std::string::npos || s[start] == '#')
			continue;
		result = s.substr (start);
	}
	fclose (f);
	return result;
}

struct Found
{
	Com<IMMDevice> device;
	std::string name;
};

std::string friendlyName (IMMDevice* d)
{
	Com<IPropertyStore> ps;
	std::string name;
	PROPVARIANT v;
	PropVariantInit (&v);
	if (SUCCEEDED (d->OpenPropertyStore (STGM_READ, &ps)) && SUCCEEDED (ps->GetValue (PKEY_Device_FriendlyName, &v)) &&
	    v.vt == VT_LPWSTR)
		name = utf8 (v.pwszVal);
	PropVariantClear (&v);
	return name;
}

bool findByName (IMMDeviceEnumerator* en, const std::string& wanted, Found& out)
{
	Com<IMMDeviceCollection> col;
	UINT count = 0;
	if (FAILED (en->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &col)) || FAILED (col->GetCount (&count)))
		return false;
	for (UINT i = 0; i < count; ++i)
	{
		Com<IMMDevice> d;
		if (FAILED (col->Item (i, &d)))
			continue;
		const std::string name = friendlyName (d.p);
		if (nameMatches (name, wanted))
		{
			out.device.reset ();
			out.device.p = d.p;
			d.p = nullptr; // ownership moves to out
			out.name = name;
			return true;
		}
	}
	return false;
}

bool findDevice (IMMDeviceEnumerator* en, std::string& why, Found& out)
{
	const std::string wanted = wantedDevice ();
	const bool useDefault = nameMatches (wanted, "default") && wanted.size () == 7;
	if (!wanted.empty () && !useDefault)
	{
		if (findByName (en, wanted, out))
			return true;
		why = "No output device named \"" + wanted + "\" (from device.txt) is connected.";
		return false;
	}
	if (!useDefault)
		for (const char* name : {"CABLE Input", "Voicemeeter Input"})
			if (findByName (en, name, out))
				return true;
	if (SUCCEEDED (en->GetDefaultAudioEndpoint (eRender, eConsole, &out.device)))
	{
		out.name = friendlyName (out.device.p) + " (Windows default)";
		return true;
	}
	why = "No output device found.";
	return false;
}

} // namespace

void Output::run (unsigned sampleRate)
{
	const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
	HANDLE event = CreateEventW (nullptr, FALSE, FALSE, nullptr);
	std::vector<float> scratch;
	std::string lastStatus;
	auto report = [&] (const std::string& s) {
		if (s != lastStatus)
			writeStatus (s);
		lastStatus = s;
	};

	while (!quit)
	{
		bool played = false;
		bool moved = false; // device.txt changed: open the new choice right away
		const uint64_t chosenAt = deviceFileTime (); // before it is read, so no change is missed
		ULONGLONG nextLook = GetTickCount64 () + 1000;
		auto choiceChanged = [&] {
			const ULONGLONG now = GetTickCount64 ();
			if (now < nextLook)
				return false;
			nextLook = now + 1000;
			return deviceFileTime () != chosenAt;
		};
		{
			Com<IMMDeviceEnumerator> en;
			Found dev;
			Com<IAudioClient> client;
			Com<IAudioRenderClient> render;
			UINT32 bufferFrames = 0;
			std::string why;

			WAVEFORMATEX fmt {};
			fmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
			fmt.nChannels = 2;
			fmt.nSamplesPerSec = sampleRate;
			fmt.wBitsPerSample = 32;
			fmt.nBlockAlign = 8;
			fmt.nAvgBytesPerSec = sampleRate * 8;

			HRESULT hr = CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator),
			                               (void**)&en);
			if (SUCCEEDED (hr) && !findDevice (en.p, why, dev))
				hr = E_FAIL;
			if (SUCCEEDED (hr))
				hr = dev.device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, (void**)&client);
			// Windows converts our rate to the device's own rate and format.
			if (SUCCEEDED (hr))
				hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED,
				                         AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
				                             AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
				                         0, 0, &fmt, nullptr);
			if (SUCCEEDED (hr))
				hr = client->SetEventHandle (event);
			if (SUCCEEDED (hr))
				hr = client->GetBufferSize (&bufferFrames);
			if (SUCCEEDED (hr))
				hr = client->GetService (__uuidof (IAudioRenderClient), (void**)&render);

			if (SUCCEEDED (hr))
			{
				// Delay kept in the queue: the device buffer plus the DAW's largest block, plus 10 ms.
				const size_t target = bufferFrames + maxBlock.load () + sampleRate / 100;
				DriftReader reader (ring, target);
				scratch.assign ((size_t)bufferFrames * 2, 0.0f);
				hr = client->Start ();
				if (SUCCEEDED (hr))
				{
					played = true;
					const unsigned ms = (unsigned)(target * 1000 / sampleRate);
					status->setDevice (dev.name);
					status->rate = sampleRate;
					status->delayMs = ms;
					status->state = (int)State::Waiting;
					report ("Playing to: " + dev.name + " (" + std::to_string (sampleRate) + " Hz, about " +
					        std::to_string (ms) + " ms delay)");
				}
				while (SUCCEEDED (hr) && !quit)
				{
					if ((moved = choiceChanged ()))
						break;
					if (WaitForSingleObject (event, 200) != WAIT_OBJECT_0)
						continue;
					UINT32 padding = 0;
					if (FAILED (hr = client->GetCurrentPadding (&padding)))
						break; // device unplugged or reset
					if (padding >= bufferFrames)
						continue;
					const UINT32 n = bufferFrames - padding;
					BYTE* data = nullptr;
					if (FAILED (hr = render->GetBuffer (n, &data)))
						break;
					const size_t real = reader.render (reinterpret_cast<float*> (data), n);
					status->state = (int)(real ? State::Playing : State::Waiting);
					hr = render->ReleaseBuffer (n, 0);
				}
				client->Stop ();
			}

			if (!quit && !moved)
			{
				if (!played)
				{
					if (why.empty ())
					{
						char code[16];
						snprintf (code, sizeof (code), "0x%08lX", (unsigned long)hr);
						why = "Could not open " + (dev.name.empty () ? std::string ("the output device") : dev.name) +
						      " (error " + code + ").";
					}
					status->setDevice (dev.name, why);
					status->state = (int)State::NoDevice;
					report ("Not playing. " + why + " Retrying every 2 seconds.");
				}
				else
				{
					status->setDevice (dev.name, "The device stopped. Reconnecting...");
					status->state = (int)State::NoDevice;
					report ("The output device stopped (" + dev.name + "). Reconnecting...");
				}
			}
		}

		// Wait 2 seconds before trying again, but react to quit (or a new choice) quickly.
		for (int i = 0; i < 20 && !quit && !moved; ++i)
		{
			Sleep (100);
			moved = choiceChanged ();
		}
		ring.clear ();
	}

	if (!lastStatus.empty ())
		writeStatus ("Stopped (plugin switched off).");
	CloseHandle (event);
	if (SUCCEEDED (co))
		CoUninitialize ();
}

} // namespace streamtap
