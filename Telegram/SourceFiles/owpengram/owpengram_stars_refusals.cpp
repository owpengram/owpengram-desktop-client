/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/owpengram_stars_refusals.h"

#include "apiwrap.h"
#include "data/components/credits.h"
#include "data/data_credits.h" // CreditTopupOption.
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/vertical_list.h"

#include "styles/style_giveaway.h"
#include "styles/style_layers.h"

namespace Owpengram {
namespace {

const auto kBalanceTooLow = u"BALANCE_TOO_LOW"_q;
const auto kStarsPaidOnly = u"STARS_PAID_ONLY"_q;

[[nodiscard]] QString PaidOnlyText() {
	return u"Bots and channels accept only bought Stars. "
		"Buy Stars to pay."_q;
}

void ShowBuyStarsForPaidOnly(
		std::shared_ptr<Main::SessionShow> show,
		Fn<void()> closed) {
	const auto session = &show->session();
	if (!session->premiumPossible()) {
		show->showToast(PaidOnlyText());
		if (closed) {
			closed();
		}
		return;
	}
	session->credits().load(true);
	const auto box = show->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setStyle(st::giveawayGiftCodeBox);
		box->setWidth(st::boxWideWidth);
		box->setTitle(tr::lng_credits_summary_options_subtitle());
		const auto inner = box->verticalLayout();
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				rpl::single(PaidOnlyText()),
				st::boxLabel));
		Ui::AddSkip(inner);
		const auto weak = base::make_weak(box);
		Settings::FillCreditOptions(
			show,
			inner,
			session->user(),
			CreditsAmount(),
			[=] {
				session->credits().load(true);
				if (const auto strong = weak.get()) {
					strong->closeBox();
				}
			},
			box->showFinishes(),
			nullptr,
			{});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
	if (closed) {
		box->boxClosing() | rpl::on_next([=] {
			crl::on_main(closed);
		}, box->lifetime());
	}
}

void RequestTopupAfterRefusal(
		std::shared_ptr<Main::SessionShow> show,
		uint64 credits,
		Settings::SmallBalanceSource source,
		Fn<void()> retry,
		Fn<void()> cancelled) {
	const auto session = &show->session();
	const auto open = [=] {
		// The client's cached balance may be stale; the server refused,
		// so ask for at least one Star more than what we have now.
		const auto balance = session->credits().balance();
		const auto required = std::max(
			credits,
			uint64(std::max(balance.whole(), int64(0)) + 1));
		Settings::MaybeRequestBalanceIncrease(
			show,
			required,
			source,
			[=](Settings::SmallBalanceResult result) {
				using Result = Settings::SmallBalanceResult;
				if (result == Result::Success || result == Result::Already) {
					if (retry) {
						retry();
					}
				} else if (cancelled) {
					cancelled();
				}
			});
	};
	session->api().request(MTPpayments_GetStarsStatus(
		MTP_flags(0),
		MTP_inputPeerSelf()
	)).done([=](const MTPpayments_StarsStatus &result) {
		session->credits().apply(
			CreditsAmountFromTL(result.data().vbalance()));
		open();
	}).fail([=] {
		session->credits().load(true);
		open();
	}).send();
}

} // namespace

bool IsStarsRefusal(const QString &error) {
	return (error == kBalanceTooLow) || (error == kStarsPaidOnly);
}

bool HandleStarsRefusal(
		std::shared_ptr<Main::SessionShow> show,
		const QString &error,
		uint64 credits,
		Settings::SmallBalanceSource source,
		Fn<void()> retry,
		Fn<void()> cancelled) {
	if (error == kBalanceTooLow) {
		RequestTopupAfterRefusal(show, credits, source, retry, cancelled);
		return true;
	} else if (error == kStarsPaidOnly) {
		ShowBuyStarsForPaidOnly(show, cancelled);
		return true;
	}
	return false;
}

void SendWithStarsTopup(
		std::shared_ptr<Main::SessionShow> show,
		uint64 credits,
		Settings::SmallBalanceSource source,
		Fn<void(Fn<void(const QString &)> fail)> send,
		Fn<void(const QString &)> fail) {
	send([=](const QString &error) {
		const auto handled = HandleStarsRefusal(
			show,
			error,
			credits,
			source,
			[=] { SendWithStarsTopup(show, credits, source, send, fail); },
			[=] { fail(QString()); });
		if (!handled) {
			fail(error);
		}
	});
}

} // namespace Owpengram
