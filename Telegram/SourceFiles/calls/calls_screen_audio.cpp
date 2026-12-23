/*
This file is part of OwpenGram Desktop,
a Telegram Desktop fork.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "calls/calls_screen_audio.h"

#ifdef Q_OS_WIN
#include "calls/calls_screen_audio_win.h"
#include "webrtc/webrtc_create_adm.h"
#endif // Q_OS_WIN

namespace Calls {

bool ScreenAudioCaptureSupported() {
#ifdef Q_OS_WIN
	return Webrtc::LoopbackAudioCaptureSupported();
#else // Q_OS_WIN
	return Webrtc::SystemAudioCaptureSupported();
#endif // Q_OS_WIN
}

std::unique_ptr<Webrtc::SystemAudioCapture> CreateScreenAudioCapture(
		Webrtc::SystemAudioSamplesCallback callback) {
#ifdef Q_OS_WIN
	return CreateLoopbackScreenAudioCapture(std::move(callback));
#else // Q_OS_WIN
	return Webrtc::CreateSystemAudioCapture(std::move(callback));
#endif // Q_OS_WIN
}

} // namespace Calls
