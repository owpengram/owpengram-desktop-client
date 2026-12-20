/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/text/text_entity.h"

#include <QtCore/QString>

namespace Main {
class Session;
} // namespace Main

namespace Owpengram {

// OwpenGram: Telegram's mini app terms (telegram.org/tos/mini-apps,
// telegram.org/privacy-tpa) apply only to Telegram accounts. Other servers
// link their own terms page (app config tos_url) or nothing.
[[nodiscard]] bool UsesTelegramTerms(not_null<Main::Session*> session);

// The server's own terms page (app config tos_url, http/https only), empty
// on Telegram or when the server has none.
[[nodiscard]] QString ServerTermsUrl(not_null<Main::Session*> session);

// The "Terms of Service for Mini Apps" link target for the account: the
// stock link on Telegram, else ServerTermsUrl (may be empty).
[[nodiscard]] QString MiniAppsTermsUrl(not_null<Main::Session*> session);

// text linked to MiniAppsTermsUrl, or plain text when there is none.
[[nodiscard]] TextWithEntities MiniAppsTermsLink(
	not_null<Main::Session*> session,
	const QString &text);

// A mini app served by the account's own server (<host>/miniapps/...): the
// server's built-in bots (BotFather, Premium bot), which no third-party
// terms or privacy policy apply to. Always false on Telegram.
[[nodiscard]] bool IsServerBuiltinMiniApp(
	not_null<Main::Session*> session,
	const QString &url);

} // namespace Owpengram
