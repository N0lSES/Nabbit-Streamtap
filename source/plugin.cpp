// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - VST3 plugin. Audio passes through unchanged; while the plugin is active, a copy
// plays on a Windows output device, so Discord (Go Live) or OBS can pick it up even when the DAW
// itself uses ASIO. Nothing to set up: it starts when it loads. The window only shows what it does.
#include "output.h"
#include "status.h"
#ifdef _WIN32
#include "editor.h"
#endif

#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#ifndef STREAMTAP_VERSION
#define STREAMTAP_VERSION "1.0.0"
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace streamtap {

static const FUID processorUID (0x0F112FCD, 0x981742CD, 0xB6958E80, 0x4008B711);
static const FUID controllerUID (0xDD597B43, 0x810443D4, 0x9479D934, 0x84E3FBFE);
static const char* kLinkMessage = "NabbitStreamtapLink";

class Processor : public AudioEffect
{
public:
	Processor () : status (std::make_shared<Status> ()), output (status), statusId (registerStatus (status))
	{
		setControllerClass (controllerUID);
	}
	~Processor () override { unregisterStatus (statusId); }

	static FUnknown* create (void*) { return (IAudioProcessor*)new Processor; }

	tresult PLUGIN_API initialize (FUnknown* context) override
	{
		const tresult r = AudioEffect::initialize (context);
		if (r != kResultOk)
			return r;
		addAudioInput (STR16 ("Input"), SpeakerArr::kStereo);
		addAudioOutput (STR16 ("Output"), SpeakerArr::kStereo);
		return kResultOk;
	}

	// Tell the window side which Status is ours.
	tresult PLUGIN_API connect (IConnectionPoint* other) override
	{
		const tresult r = AudioEffect::connect (other);
		if (r == kResultOk)
			if (IPtr<IMessage> msg = owned (allocateMessage ()))
			{
				msg->setMessageID (kLinkMessage);
				msg->getAttributes ()->setInt ("id", statusId);
				sendMessage (msg);
			}
		return r;
	}

	tresult PLUGIN_API setBusArrangements (SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs,
	                                       int32 numOuts) override
	{
		// Stereo or mono, the same on both sides.
		if (numIns == 1 && numOuts == 1 && inputs[0] == outputs[0] &&
		    (inputs[0] == SpeakerArr::kStereo || inputs[0] == SpeakerArr::kMono))
			return AudioEffect::setBusArrangements (inputs, numIns, outputs, numOuts);
		return kResultFalse;
	}

	tresult PLUGIN_API canProcessSampleSize (int32 size) override
	{
		return size == kSample32 || size == kSample64 ? kResultTrue : kResultFalse;
	}

	tresult PLUGIN_API setupProcessing (ProcessSetup& setup) override
	{
		offline = setup.processMode == kOffline;
		maxBlock = setup.maxSamplesPerBlock;
		left.assign ((size_t)std::max (maxBlock, 1), 0.0f);
		right.assign ((size_t)std::max (maxBlock, 1), 0.0f);
		return AudioEffect::setupProcessing (setup);
	}

	tresult PLUGIN_API setActive (TBool state) override
	{
		// Exporting a song (offline) must not play anything.
		if (state && !offline)
			output.start (processSetup.sampleRate, maxBlock);
		else
			output.stop ();
		return AudioEffect::setActive (state);
	}

	tresult PLUGIN_API terminate () override
	{
		output.stop ();
		return AudioEffect::terminate ();
	}

	tresult PLUGIN_API process (ProcessData& data) override
	{
		if (data.numInputs < 1 || data.numOutputs < 1 || data.numSamples <= 0)
			return kResultOk;
		AudioBusBuffers& in = data.inputs[0];
		AudioBusBuffers& out = data.outputs[0];
		const int32 n = data.numSamples;
		const int32 channels = std::min (in.numChannels, out.numChannels);

		if (data.symbolicSampleSize == kSample32)
		{
			for (int32 c = 0; c < channels; ++c)
				if (in.channelBuffers32[c] != out.channelBuffers32[c])
					std::memcpy (out.channelBuffers32[c], in.channelBuffers32[c], sizeof (float) * (size_t)n);
		}
		else
		{
			for (int32 c = 0; c < channels; ++c)
				if (in.channelBuffers64[c] != out.channelBuffers64[c])
					std::memcpy (out.channelBuffers64[c], in.channelBuffers64[c], sizeof (double) * (size_t)n);
		}
		out.silenceFlags = in.silenceFlags;

		if (offline || channels < 1 || data.processMode == kOffline)
			return kResultOk;

		// Copy to the output queue (in pieces no larger than the scratch buffers), noting the peaks.
		const int32 rc = channels > 1 ? 1 : 0;
		float peakL = 0, peakR = 0;
		for (int32 done = 0; done < n;)
		{
			const int32 count = std::min<int32> (n - done, (int32)left.size ());
			const float* L;
			const float* R;
			if (data.symbolicSampleSize == kSample32)
			{
				L = in.channelBuffers32[0] + done;
				R = in.channelBuffers32[rc] + done;
			}
			else
			{
				const double* dl = in.channelBuffers64[0] + done;
				const double* dr = in.channelBuffers64[rc] + done;
				for (int32 i = 0; i < count; ++i)
				{
					left[(size_t)i] = (float)dl[i];
					right[(size_t)i] = (float)dr[i];
				}
				L = left.data ();
				R = right.data ();
			}
			for (int32 i = 0; i < count; ++i)
			{
				peakL = std::max (peakL, std::fabs (L[i]));
				peakR = std::max (peakR, std::fabs (R[i]));
			}
			output.push (L, R, (size_t)count);
			done += count;
		}
		status->addPeaks (peakL, peakR);
		return kResultOk;
	}

	// No settings to save, but hosts like to be able to call these.
	tresult PLUGIN_API setState (IBStream*) override { return kResultOk; }
	tresult PLUGIN_API getState (IBStream*) override { return kResultOk; }

private:
	std::shared_ptr<Status> status;
	Output output;
	const int64_t statusId;
	std::vector<float> left, right;
	int32 maxBlock = 1024;
	bool offline = false;
};

class Controller : public EditController
{
public:
	static FUnknown* create (void*) { return (IEditController*)new Controller; }

	tresult PLUGIN_API setComponentState (IBStream*) override { return kResultOk; }
	tresult PLUGIN_API setState (IBStream*) override { return kResultOk; }
	tresult PLUGIN_API getState (IBStream*) override { return kResultOk; }

	tresult PLUGIN_API notify (IMessage* message) override
	{
		if (message && std::strcmp (message->getMessageID (), kLinkMessage) == 0)
		{
			int64 id = 0;
			if (message->getAttributes ()->getInt ("id", id) == kResultOk)
				statusId = id;
			return kResultOk;
		}
		return EditController::notify (message);
	}

	IPlugView* PLUGIN_API createView (FIDString name) override
	{
#ifdef _WIN32
		if (name && std::strcmp (name, ViewType::kEditor) == 0)
			return new Editor ([this] {
				// Our own instance if the host linked us; otherwise the only one running, if there is just one.
				auto s = statusId ? findStatus (statusId) : nullptr;
				return s ? s : onlyStatus ();
			});
#else
		(void)name;
#endif
		return nullptr;
	}

private:
	int64 statusId = 0;
};

} // namespace streamtap

BEGIN_FACTORY_DEF ("Nabbit", "https://github.com/N0lSES/Nabbit", "")

DEF_CLASS2 (INLINE_UID_FROM_FUID (streamtap::processorUID), PClassInfo::kManyInstances, kVstAudioEffectClass,
            "Nabbit Streamtap", Vst::kDistributable, Vst::PlugType::kFxTools, STREAMTAP_VERSION, kVstVersionString,
            streamtap::Processor::create)

DEF_CLASS2 (INLINE_UID_FROM_FUID (streamtap::controllerUID), PClassInfo::kManyInstances, kVstComponentControllerClass,
            "Nabbit Streamtap Controller", 0, "", STREAMTAP_VERSION, kVstVersionString, streamtap::Controller::create)

END_FACTORY
