/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/owpengram_terms.h"

#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_config.h"
#include "owpengram/owpengram_servers.h"
#include "ui/text/text_utilities.h"

#include <QtCore/QUrl>

namespace Owpengram {
namespace {

[[nodiscard]] bool IsWebUrl(const QUrl &url) {
	const auto scheme = url.scheme().toLower();
	return url.isValid()
		&& !url.host().isEmpty()
		&& (scheme == u"https"_q || scheme == u"http"_q);
}

[[nodiscard]] QString HostOf(QString value) {
	value = value.trimmed();
	if (value.isEmpty()) {
		return QString();
	}
	if (!value.contains(u"://"_q)) {
		value = u"https://"_q + value;
	}
	return QUrl(value).host().toLower();
}

} // namespace

bool UsesTelegramTerms(not_null<Main::Session*> session) {
	return CurrentServerForAccount(&session->account()).isTelegram;
}

QString ServerTermsUrl(not_null<Main::Session*> session) {
	if (UsesTelegramTerms(session)) {
		return QString();
	}
	const auto value = session->appConfig().get<QString>(
		u"tos_url"_q,
		QString()).trimmed();
	return IsWebUrl(QUrl(value, QUrl::StrictMode)) ? value : QString();
}

QString MiniAppsTermsUrl(not_null<Main::Session*> session) {
	return UsesTelegramTerms(session)
		? tr::lng_mini_apps_tos_url(tr::now)
		: ServerTermsUrl(session);
}

TextWithEntities MiniAppsTermsLink(
		not_null<Main::Session*> session,
		const QString &text) {
	const auto url = MiniAppsTermsUrl(session);
	return url.isEmpty()
		? TextWithEntities{ text }
		: tr::link(text, url);
}

bool IsServerBuiltinMiniApp(
		not_null<Main::Session*> session,
		const QString &url) {
	if (UsesTelegramTerms(session)) {
		return false;
	}
	const auto parsed = QUrl(url);
	if (!IsWebUrl(parsed)
		|| !parsed.path().startsWith(u"/miniapps/"_q)) {
		return false;
	}
	const auto host = parsed.host().toLower();
	const auto account = &session->account();
	const auto linkHost = HostOf(
		account->mtp().configValues().internalLinksDomain);
	const auto serverHost = HostOf(CurrentServerForAccount(account).host);
	return (!linkHost.isEmpty() && host == linkHost)
		|| (!serverHost.isEmpty() && host == serverHost);
}

} // namespace Owpengram
