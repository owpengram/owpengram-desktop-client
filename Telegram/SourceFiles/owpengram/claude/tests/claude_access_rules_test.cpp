/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/claude/claude_access_rules.h"

#undef NDEBUG
#include <cassert>

using namespace Owpengram::Claude;

int main() {
	assert(Effective(Level::Forbidden, std::nullopt) == Level::Forbidden);
	assert(!BadgeShown(Level::Forbidden, std::nullopt));

	assert(Effective(Level::Read, Level::Auto) == Level::Auto);
	assert(Effective(Level::Auto, Level::Visible) == Level::Visible);

	assert(!Allows(Effective(Level::Auto, Level::Forbidden), Capability::SeeChat));
	assert(BadgeShown(Level::Auto, Level::Forbidden));

	assert(Allows(Level::Visible, Capability::SeeChat)
		&& !Allows(Level::Visible, Capability::ReadMessages));

	assert(NeedsConfirmation(Level::ActConfirm) && !NeedsConfirmation(Level::Auto));

	assert(CanForward(Level::Read, Level::ActConfirm)
		&& !CanForward(Level::Read, Level::Visible)
		&& !CanForward(Level::Visible, Level::Auto));

	for (const auto level : {
		Level::Forbidden,
		Level::Visible,
		Level::Read,
		Level::ActConfirm,
		Level::Auto,
	}) {
		assert(ParseLevel(Serialize(level)) == level);
	}
	assert(!ParseLevel("bogus"));

	// scope_chat_blocks_other_chat
	assert(ScopeAllows(SessionScope::Chat, "a", 1, "a", 1));
	assert(!ScopeAllows(SessionScope::Chat, "a", 1, "a", 2));
	assert(!ScopeAllows(SessionScope::Chat, "a", 1, "b", 1));
	assert(!ScopeAllows(SessionScope::Temporary, "a", 1, "a", 2));
	assert(ScopeAllows(SessionScope::Temporary, "a", 1, "a", 1));
	// scope_account_blocks_other_account
	assert(ScopeAllows(SessionScope::Account, "a", 1, "a", 99));
	assert(!ScopeAllows(SessionScope::Account, "a", 1, "b", 1));
	// scope_all_allows
	assert(ScopeAllows(SessionScope::All, "a", 1, "b", 7));

	// needs_read_grant: a chat session looks at its own chat only
	for (const auto scope : { SessionScope::Chat, SessionScope::Temporary }) {
		assert(NeedsReadGrant(scope, Level::Forbidden, std::nullopt, false));
		assert(NeedsReadGrant(scope, Level::Forbidden, std::nullopt, true));
		assert(NeedsReadGrant(scope, Level::Visible, std::nullopt, false));
		assert(NeedsReadGrant(scope, Level::Read, Level::Forbidden, true));
		assert(!NeedsReadGrant(scope, Level::Read, std::nullopt, false));
		assert(!NeedsReadGrant(scope, Level::Forbidden, Level::Read, true));
	}
	// a wider session is usable once any chat is readable
	for (const auto scope : { SessionScope::Account, SessionScope::All }) {
		assert(NeedsReadGrant(scope, Level::Forbidden, std::nullopt, false));
		assert(NeedsReadGrant(scope, Level::Visible, std::nullopt, false));
		assert(!NeedsReadGrant(scope, Level::Forbidden, std::nullopt, true));
		assert(!NeedsReadGrant(scope, Level::Auto, std::nullopt, false));
	}

	return 0;
}
