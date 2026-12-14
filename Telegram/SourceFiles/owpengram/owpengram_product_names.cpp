/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/owpengram_product_names.h"

#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "owpengram/owpengram_servers.h"

namespace Owpengram {
namespace {

const auto kTelegramPremium = u"Telegram Premium"_q;
const auto kTelegramStar = u"Telegram Star"_q;

[[nodiscard]] QString ServerName(not_null<Main::Session*> session) {
	const auto server = CurrentServerForAccount(&session->account());
	if (server.isTelegram) {
		return QString();
	}
	const auto name = server.name.trimmed();
	return name.isEmpty() ? server.host : name;
}

void ReplaceAll(
		TextWithEntities &text,
		const QString &from,
		const QString &to) {
	const auto fromSize = int(from.size());
	const auto toSize = int(to.size());
	const auto delta = toSize - fromSize;
	auto position = int(text.text.indexOf(from));
	while (position >= 0) {
		const auto end = position + fromSize;
		text.text.replace(position, fromSize, to);
		for (auto &entity : text.entities) {
			const auto offset = entity.offset();
			const auto entityEnd = offset + entity.length();
			if (offset >= end) {
				entity = EntityInText(
					entity.type(),
					offset + delta,
					entity.length(),
					entity.data());
			} else if (entityEnd > position) {
				const auto newOffset = (offset <= position)
					? offset
					: std::min(offset, position + toSize);
				const auto newEnd = (entityEnd >= end)
					? (entityEnd + delta)
					: std::min(entityEnd, position + toSize);
				entity = EntityInText(
					entity.type(),
					newOffset,
					std::max(newEnd - newOffset, 0),
					entity.data());
			}
		}
		position = int(text.text.indexOf(from, position + toSize));
	}
}

void ReplaceNames(TextWithEntities &text, const QString &name) {
	ReplaceAll(text, kTelegramPremium, name + u" Premium"_q);
	ReplaceAll(text, kTelegramStar, name + u" Star"_q);
}

[[nodiscard]] QString ReplaceNames(QString text, const QString &name) {
	return text
		.replace(kTelegramPremium, name + u" Premium"_q)
		.replace(kTelegramStar, name + u" Star"_q);
}

} // namespace

QString PremiumName(not_null<Main::Session*> session) {
	const auto name = ServerName(session);
	return name.isEmpty()
		? tr::lng_premium_summary_title(tr::now)
		: (name + u" Premium"_q);
}

rpl::producer<QString> PremiumNameValue(not_null<Main::Session*> session) {
	const auto name = ServerName(session);
	if (name.isEmpty()) {
		return tr::lng_premium_summary_title();
	}
	return rpl::single(name + u" Premium"_q);
}

rpl::producer<QString> StarsNameValue(not_null<Main::Session*> session) {
	const auto name = ServerName(session);
	if (name.isEmpty()) {
		return tr::lng_credits_summary_title();
	}
	return rpl::single(name + u" Stars"_q);
}

QString RewriteProductNames(
		not_null<Main::Session*> session,
		QString text) {
	const auto name = ServerName(session);
	return name.isEmpty() ? text : ReplaceNames(std::move(text), name);
}

TextWithEntities RewriteProductNames(
		not_null<Main::Session*> session,
		TextWithEntities text) {
	const auto name = ServerName(session);
	if (!name.isEmpty()) {
		ReplaceNames(text, name);
	}
	return text;
}

rpl::producer<QString> RewriteProductNames(
		not_null<Main::Session*> session,
		rpl::producer<QString> text) {
	const auto name = ServerName(session);
	if (name.isEmpty()) {
		return text;
	}
	return std::move(text) | rpl::map([=](QString value) {
		return ReplaceNames(std::move(value), name);
	});
}

rpl::producer<TextWithEntities> RewriteProductNames(
		not_null<Main::Session*> session,
		rpl::producer<TextWithEntities> text) {
	const auto name = ServerName(session);
	if (name.isEmpty()) {
		return text;
	}
	return std::move(text) | rpl::map([=](TextWithEntities value) {
		ReplaceNames(value, name);
		return value;
	});
}

} // namespace Owpengram
