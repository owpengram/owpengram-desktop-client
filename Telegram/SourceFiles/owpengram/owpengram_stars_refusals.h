/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "settings/settings_credits_graphics.h" // SmallBalanceSource.

namespace Main {
class SessionShow;
} // namespace Main

namespace Owpengram {

// OwpenGram: our servers refuse a Stars spend with
// - BALANCE_TOO_LOW: the whole Stars balance is below the price;
// - STARS_PAID_ONLY: bots and channels take only bought Stars and the
//   bought part of the balance is short (retrying cannot help).
[[nodiscard]] bool IsStarsRefusal(const QString &error);

// Handles one of the refusals above (returns false for any other error).
// BALANCE_TOO_LOW: reloads the balance, opens the top-up box for the
// shortfall (at least 1 Star) and calls `retry` once after a top-up.
// STARS_PAID_ONLY: explains the rule and opens the buy-Stars options,
// never retries.
// `cancelled` is called when no retry follows (box closed, purchase
// blocked, STARS_PAID_ONLY).
bool HandleStarsRefusal(
	std::shared_ptr<Main::SessionShow> show,
	const QString &error,
	uint64 credits,
	Settings::SmallBalanceSource source,
	Fn<void()> retry,
	Fn<void()> cancelled = nullptr);

// Runs `send(fail)`; a refusal from it goes through HandleStarsRefusal and
// `send` runs again after a top-up. `fail` gets any other error as is, and
// an empty string when a refusal was handled and no retry follows (the
// message was already shown).
void SendWithStarsTopup(
	std::shared_ptr<Main::SessionShow> show,
	uint64 credits,
	Settings::SmallBalanceSource source,
	Fn<void(Fn<void(const QString &)> fail)> send,
	Fn<void(const QString &)> fail);

} // namespace Owpengram
