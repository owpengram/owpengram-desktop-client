/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/text/text_entity.h"

#include <rpl/producer.h>

#include <QtCore/QString>

namespace Main {
class Session;
} // namespace Main

namespace Owpengram {

// OwpenGram: "Telegram Premium" / "Telegram Stars" stay on Telegram accounts,
// other servers get "<server name> Premium" / "<server name> Stars".
[[nodiscard]] QString PremiumName(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<QString> PremiumNameValue(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<QString> StarsNameValue(
	not_null<Main::Session*> session);

[[nodiscard]] QString RewriteProductNames(
	not_null<Main::Session*> session,
	QString text);
[[nodiscard]] TextWithEntities RewriteProductNames(
	not_null<Main::Session*> session,
	TextWithEntities text);
[[nodiscard]] rpl::producer<QString> RewriteProductNames(
	not_null<Main::Session*> session,
	rpl::producer<QString> text);
[[nodiscard]] rpl::producer<TextWithEntities> RewriteProductNames(
	not_null<Main::Session*> session,
	rpl::producer<TextWithEntities> text);

} // namespace Owpengram
