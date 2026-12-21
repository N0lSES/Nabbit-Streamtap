// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - platform-independent part of the output, and the status registry.
#include "output.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace streamtap {

// 65536 frames is about 1.4 seconds at 48 kHz: plenty of room, while the reader keeps the
// actual delay small.
Output::Output (std::shared_ptr<Status> s) : status (std::move (s)), ring (1 << 16) {}

Output::~Output () { stop (); }

void Output::start (double sampleRate, int block)
{
	stop ();
	ring.clear ();
	quit = false;
	maxBlock = (size_t)std::clamp (block, 32, 8192);
	status->state = (int)State::Starting;
	const unsigned sr = sampleRate > 0 ? (unsigned)(sampleRate + 0.5) : 48000;
	worker = std::thread ([this, sr] { run (sr); });
}

void Output::stop ()
{
	quit = true;
	if (worker.joinable ())
		worker.join ();
	status->state = (int)State::Off;
}

bool nameMatches (const std::string& deviceName, const std::string& wanted)
{
	if (wanted.empty ())
		return false;
	auto low = [] (std::string s) {
		for (char& c : s)
			c = (char)std::tolower ((unsigned char)c);
		return s;
	};
	return low (deviceName).find (low (wanted)) != std::string::npos;
}

namespace {
std::mutex registryLock;
std::map<int64_t, std::weak_ptr<Status>>& registry ()
{
	static std::map<int64_t, std::weak_ptr<Status>> r;
	return r;
}
int64_t nextId = 1;
} // namespace

int64_t registerStatus (const std::shared_ptr<Status>& s)
{
	std::lock_guard<std::mutex> g (registryLock);
	const int64_t id = nextId++;
	registry ()[id] = s;
	return id;
}

void unregisterStatus (int64_t id)
{
	std::lock_guard<std::mutex> g (registryLock);
	registry ().erase (id);
}

std::shared_ptr<Status> findStatus (int64_t id)
{
	std::lock_guard<std::mutex> g (registryLock);
	auto it = registry ().find (id);
	return it == registry ().end () ? nullptr : it->second.lock ();
}

std::shared_ptr<Status> onlyStatus ()
{
	std::lock_guard<std::mutex> g (registryLock);
	std::shared_ptr<Status> found;
	for (auto& [id, weak] : registry ())
		if (auto s = weak.lock ())
		{
			if (found)
				return nullptr;
			found = s;
		}
	return found;
}

} // namespace streamtap
