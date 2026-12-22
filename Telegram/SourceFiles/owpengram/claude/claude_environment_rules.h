/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <string_view>

namespace Owpengram::Claude {

inline constexpr auto kNestedSessionMark = "CLAUDECODE";

// A parent Claude Code session passes its own sign-in and session settings.
[[nodiscard]] constexpr bool DropInherited(
		std::string_view name,
		bool nestedSession) {
	return nestedSession
		&& (name == kNestedSessionMark
			|| name.starts_with("CLAUDE_")
			|| name.starts_with("ANTHROPIC_"));
}

} // namespace Owpengram::Claude
