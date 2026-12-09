/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace qthelp {
class RegularExpressionMatch;
} // namespace qthelp

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Settings {
struct CreditsEntryBoxStyleOverrides;
} // namespace Settings

namespace Window {
class SessionController;
} // namespace Window

namespace Main {
class Session;
} // namespace Main

namespace Core {

struct LocalUrlHandler {
	QString expression;
	Fn<bool(
		Window::SessionController *controller,
		const qthelp::RegularExpressionMatch &match,
		const QVariant &context)> handler;
};

[[nodiscard]] bool TryRouterForLocalUrl(
	Window::SessionController *controller,
	const QString &command,
	const QVariant &context);

[[nodiscard]] const std::vector<LocalUrlHandler> &LocalUrlHandlers();
[[nodiscard]] const std::vector<LocalUrlHandler> &InternalUrlHandlers();

[[nodiscard]] QString TryConvertUrlToLocal(QString url);

// OwpenGram: a link the client builds itself for an object that lives on this
// session's own server. On a self-hosted account it is
// owpg://<link-host>/<meRest> (the t.me-style path, e.g. "nft/<slug>"), routed
// back to that same server and never mistaken for official Telegram; on an
// official Telegram account it is the stock tgUrl.
[[nodiscard]] QString SameServerLink(
	not_null<Main::Session*> session,
	const QString &meRest,
	const QString &tgUrl);
[[nodiscard]] bool IsGetPremiumLocalUrl(const QString &url);

[[nodiscard]] bool IsMiniAppUrl(const QString &url);

[[nodiscard]] bool InternalPassportOrOAuthLink(const QString &url);

[[nodiscard]] bool StartUrlRequiresActivate(const QString &url);

void ResolveAndShowUniqueGift(
	std::shared_ptr<ChatHelpers::Show> show,
	const QString &slug,
	::Settings::CreditsEntryBoxStyleOverrides st);
void ResolveAndShowUniqueGift(
	std::shared_ptr<ChatHelpers::Show> show,
	const QString &slug);

[[nodiscard]] TimeId ParseVideoTimestamp(QStringView value);

} // namespace Core
