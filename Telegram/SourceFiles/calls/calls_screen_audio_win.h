/*
This file is part of OwpenGram Desktop,
a Telegram Desktop fork.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "webrtc/webrtc_system_audio_capture.h"

#include <memory>

namespace Calls {

// Windows: 48 kHz stereo s16 from lib_webrtc's WASAPI loopback device module
// (calls_screen_audio.h), nullptr if it can't be created.
[[nodiscard]] std::unique_ptr<Webrtc::SystemAudioCapture> CreateLoopbackScreenAudioCapture(
	Webrtc::SystemAudioSamplesCallback callback);

} // namespace Calls
