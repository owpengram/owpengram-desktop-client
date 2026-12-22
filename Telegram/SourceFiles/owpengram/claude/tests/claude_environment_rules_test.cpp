/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/claude/claude_environment_rules.h"

#undef NDEBUG
#include <cassert>

using namespace Owpengram::Claude;

int main() {
	// started from inside a Claude Code session
	for (const auto name : {
		"CLAUDECODE",
		"CLAUDE_CONFIG_DIR",
		"CLAUDE_CODE_SESSION_ID",
		"CLAUDE_CODE_SDK_HAS_HOST_AUTH_REFRESH",
		"CLAUDE_AGENT_SDK_VERSION",
		"CLAUDE_PID",
		"ANTHROPIC_BASE_URL",
		"ANTHROPIC_API_KEY",
	}) {
		assert(DropInherited(name, true));
	}
	for (const auto name : {
		"PATH",
		"HOME",
		"HTTPS_PROXY",
		"CLAUDETTE",
		"MY_CLAUDE_CODE",
		"",
	}) {
		assert(!DropInherited(name, true));
	}
	// started normally: the user's own settings stay
	assert(!DropInherited("CLAUDE_CONFIG_DIR", false));
	assert(!DropInherited("ANTHROPIC_BASE_URL", false));

	return 0;
}
