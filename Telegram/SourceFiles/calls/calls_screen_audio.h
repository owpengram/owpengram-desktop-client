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

// The sound a one-to-one screen share sends with the screen ("Share System
// Audio"): 48 kHz stereo s16 blocks. lib_webrtc's SystemAudioCapture has
// only Linux and macOS versions, so on Windows this takes it from lib_webrtc's
// WASAPI loopback device module, the one group call screen shares use (other
// processes only from Windows 10 2004, build 19041, with
// owpengram_lib_webrtc.patch; before that the whole output with this app's
// own playback cancelled by echo cancellation).
[[nodiscard]] bool ScreenAudioCaptureSupported();
[[nodiscard]] std::unique_ptr<Webrtc::SystemAudioCapture> CreateScreenAudioCapture(
	Webrtc::SystemAudioSamplesCallback callback);

} // namespace Calls
