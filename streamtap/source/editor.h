// SPDX-License-Identifier: GPL-3.0-or-later
// Nabbit Streamtap - the plugin window (Windows only; other systems show no window).
#pragma once
#include "status.h"

#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"

#include <functional>
#include <memory>

#ifndef STREAMTAP_VERSION
#define STREAMTAP_VERSION "1.0.0"
#endif

namespace streamtap {

class EditorWindow;

class Editor : public Steinberg::CPluginView, public Steinberg::IPlugViewContentScaleSupport
{
public:
	// find: returns this plugin instance's Status (asked again on every redraw, so it can appear later).
	explicit Editor (std::function<std::shared_ptr<Status> ()> find);
	~Editor () override;

	std::shared_ptr<Status> status ();

	Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString type) override;
	void attachedToParent () override;
	void removedFromParent () override;
	Steinberg::tresult PLUGIN_API setContentScaleFactor (ScaleFactor factor) override;

	OBJ_METHODS (Editor, CPluginView)
	DEFINE_INTERFACES
		DEF_INTERFACE (IPlugViewContentScaleSupport)
	END_DEFINE_INTERFACES (CPluginView)
	REFCOUNT_METHODS (CPluginView)

private:
	std::function<std::shared_ptr<Status> ()> findStatus;
	std::unique_ptr<EditorWindow> window;
	float scale = 1.0f;
};

} // namespace streamtap
