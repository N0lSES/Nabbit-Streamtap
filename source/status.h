// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - what the output is doing, shared between the audio side and the plugin window.
// The two halves of a VST3 plugin are separate objects; the audio side registers its Status under a
// number and sends that number to the window side in a message.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace streamtap {

enum class State : int
{
	Off = 0,      // plugin not active (or the DAW is exporting)
	Starting = 1, // looking for the device
	Playing = 2,  // sound is going out
	Waiting = 3,  // device open, but the DAW sends nothing
	NoDevice = 4, // the device cannot be opened; retrying
};

class Status
{
public:
	std::atomic<int> state {(int)State::Off};
	std::atomic<unsigned> rate {0}, delayMs {0};

	void setDevice (const std::string& name, const std::string& note = {})
	{
		std::lock_guard<std::mutex> g (m);
		device = name;
		message = note;
	}
	void getDevice (std::string& name, std::string& note) const
	{
		std::lock_guard<std::mutex> g (m);
		name = device;
		note = message;
	}

	// Audio thread: remember the loudest sample since the window last looked.
	void addPeaks (float l, float r)
	{
		raise (peakL, l);
		raise (peakR, r);
	}
	// Window: read and reset.
	void takePeaks (float& l, float& r)
	{
		l = peakL.exchange (0.0f);
		r = peakR.exchange (0.0f);
	}

private:
	static void raise (std::atomic<float>& a, float v)
	{
		float old = a.load (std::memory_order_relaxed);
		while (v > old && !a.compare_exchange_weak (old, v, std::memory_order_relaxed))
		{
		}
	}

	mutable std::mutex m;
	std::string device, message;
	std::atomic<float> peakL {0.0f}, peakR {0.0f};
};

// Registry, so the window can find the Status of its own plugin instance.
int64_t registerStatus (const std::shared_ptr<Status>& s);
void unregisterStatus (int64_t id);
std::shared_ptr<Status> findStatus (int64_t id);
std::shared_ptr<Status> onlyStatus (); // the single registered one, or null if there are 0 or several

} // namespace streamtap
