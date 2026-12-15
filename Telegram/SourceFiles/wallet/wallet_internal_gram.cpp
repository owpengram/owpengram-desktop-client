#include "wallet/wallet_internal_gram.h"

#include "apiwrap.h"
#include "core/application.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "wallet/wallet_internal_gram_amount.h"
#include "wallet/wallet_panel.h"

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

namespace Wallet {
namespace {

using namespace InternalGram;

[[nodiscard]] QString Address(qint64 id) {
	return u"gram:"_q + QString::number(id);
}

[[nodiscard]] QString Amount(qint64 value) {
	return FormatAmount(value) + u" GRAM"_q;
}

struct Payment {
	qint64 recipient = 0;
	QByteArray payload;
	quint64 randomId = 0;
};

class GramDialog final : public QDialog {
public:
	GramDialog(QWidget *parent, not_null<Main::Session*> session);

	void probe();

private:
	void load(const QString &offset);
	void review();
	void submit();
	void updateButtons();
	void showBalance(qint64 balance);

	const not_null<Main::Session*> _session;
	MTP::Sender _api;
	rpl::lifetime _lifetime;
	QLabel *_balance = nullptr;
	QLineEdit *_recipient = nullptr;
	QLineEdit *_amount = nullptr;
	QLineEdit *_comment = nullptr;
	QLabel *_status = nullptr;
	QPushButton *_send = nullptr;
	QPushButton *_edit = nullptr;
	QPushButton *_reload = nullptr;
	QPushButton *_more = nullptr;
	QListWidget *_rows = nullptr;
	QLabel *_historyStatus = nullptr;
	QString _next;
	qint64 _available = 0;
	std::optional<Payment> _payment;
	bool _loading = false;
	bool _sending = false;
	bool _uncertain = false;
};

GramDialog::GramDialog(QWidget *parent, not_null<Main::Session*> session)
: QDialog(parent)
, _session(session)
, _api(&session->mtp()) {
	setAttribute(Qt::WA_DeleteOnClose);
	setWindowModality(Qt::WindowModal);
	setWindowTitle(tr::lng_internal_gram_title(tr::now));
	const auto layout = new QVBoxLayout(this);
	const auto label = [&](const QString &text) {
		const auto result = new QLabel(this);
		result->setTextFormat(Qt::PlainText);
		result->setText(text);
		result->setWordWrap(true);
		return result;
	};
	const auto button = [&](const QString &text) {
		const auto result = new QPushButton(text, this);
		result->setAutoDefault(false);
		return result;
	};
	_balance = label(tr::lng_wallet_send_wallet_loading(tr::now));
	auto font = _balance->font();
	font.setBold(true);
	if (font.pointSizeF() > 0) {
		font.setPointSizeF(font.pointSizeF() * 1.5);
	}
	_balance->setFont(font);
	layout->addWidget(_balance);
	setMinimumWidth(_balance->fontMetrics().horizontalAdvance(
		tr::lng_wallet_profile_balance(tr::now) + u" 9223372036.854775807 GRAM"_q));
	const auto address = Address(session->userId().bare);
	const auto receive = new QHBoxLayout();
	const auto own = label(address);
	own->setTextInteractionFlags(Qt::TextSelectableByMouse);
	receive->addWidget(own, 1);
	const auto copy = button(tr::lng_mediaview_copy(tr::now));
	connect(copy, &QPushButton::clicked, this, [=] {
		QGuiApplication::clipboard()->setText(address);
	});
	receive->addWidget(copy);
	layout->addLayout(receive);
	layout->addWidget(label(tr::lng_internal_gram_notice(tr::now)));

	const auto group = new QGroupBox(tr::lng_wallet_send_title(tr::now), this);
	const auto form = new QFormLayout(group);
	_recipient = new QLineEdit(group);
	_recipient->setPlaceholderText(u"gram:123456"_q);
	_recipient->setMaxLength(32);
	_amount = new QLineEdit(group);
	_amount->setPlaceholderText(u"0.000000001"_q);
	_amount->setMaxLength(24);
	_amount->setInputMethodHints(Qt::ImhFormattedNumbersOnly);
	_comment = new QLineEdit(group);
	_comment->setPlaceholderText(tr::lng_wallet_send_comment_optional(tr::now));
	form->addRow(tr::lng_wallet_details_recipient(tr::now), _recipient);
	form->addRow(u"GRAM"_q, _amount);
	form->addRow(tr::lng_photos_comment(tr::now), _comment);
	_status = label(QString());
	form->addRow(_status);
	const auto actions = new QHBoxLayout();
	_edit = button(tr::lng_cancel(tr::now));
	_send = button(tr::lng_send_button(tr::now));
	actions->addWidget(_edit);
	actions->addWidget(_send);
	form->addRow(actions);
	layout->addWidget(group);
	connect(_edit, &QPushButton::clicked, this, [this] {
		_payment.reset();
		_status->clear();
		updateButtons();
	});
	connect(_send, &QPushButton::clicked, this, [this] {
		if (_payment) {
			submit();
		} else {
			review();
		}
	});

	const auto tools = new QHBoxLayout();
	tools->addWidget(label(tr::lng_wallet_rows_title(tr::now)), 1);
	_reload = button(tr::lng_internal_gram_refresh(tr::now));
	tools->addWidget(_reload);
	layout->addLayout(tools);
	_rows = new QListWidget(this);
	_rows->setAlternatingRowColors(true);
	_rows->setWordWrap(true);
	layout->addWidget(_rows, 1);
	_historyStatus = label(QString());
	layout->addWidget(_historyStatus);
	_more = button(tr::lng_stories_show_more(tr::now));
	layout->addWidget(_more);
	connect(_reload, &QPushButton::clicked, this, [this] { load({}); });
	connect(_more, &QPushButton::clicked, this, [this] { load(_next); });
	updateButtons();
	Core::App().passcodeLockValue(
	) | rpl::on_next([this](bool locked) {
		if (locked) {
			hide();
			deleteLater();
		}
	}, _lifetime);
}

void GramDialog::probe() {
	// Never pass a server ledger address to the TON address parser.
	const auto fallback = [this] {
		deleteLater();
		if (!Core::App().passcodeLocked()) {
			ShowWallet(_session);
		}
	};
	_api.request(MTPwallet_GetState()).done([=, this](
			const MTPWalletState &state) {
		if (state.type() != mtpc_walletState
			|| qs(state.c_walletState().vaddress()) != Address(_session->userId().bare)
			|| !state.c_walletState().vpublic_key().v.isEmpty()) {
			fallback();
			return;
		}
		if (Core::App().passcodeLocked()) {
			deleteLater();
			return;
		}
		showBalance(state.c_walletState().vbalance().v);
		load({});
		show();
	}).fail([=](const MTP::Error &) {
		fallback();
	}).send();
}

void GramDialog::showBalance(qint64 balance) {
	_available = balance;
	_balance->setText(tr::lng_wallet_profile_balance(tr::now)
		+ u" "_q + Amount(balance));
}

void GramDialog::updateButtons() {
	const auto frozen = _payment.has_value();
	_recipient->setReadOnly(frozen);
	_amount->setReadOnly(frozen);
	_comment->setReadOnly(frozen);
	_edit->setVisible(frozen && !_sending && !_uncertain);
	_send->setEnabled(!_loading && !_sending);
	_send->setText(_sending
		? tr::lng_wallet_row_sending(tr::now)
		: _uncertain
		? tr::lng_bot_download_retry(tr::now)
		: frozen
		? tr::lng_wallet_connect_request_confirm(tr::now)
		: tr::lng_send_button(tr::now));
	_reload->setEnabled(!_loading && !_sending);
	_more->setVisible(!_next.isEmpty());
	_more->setEnabled(!_loading && !_sending);
}

void GramDialog::load(const QString &offset) {
	if (_loading || _sending) {
		return;
	}
	_loading = true;
	_historyStatus->setText(tr::lng_wallet_history_searching(tr::now));
	updateButtons();
	_api.request(MTPwallet_GetTransactions(
		MTP_flags(0),
		MTP_string(offset),
		MTP_int(30)
	)).done([=, this](const MTPwallet_Transactions &result) {
		const auto &data = result.data();
		showBalance(data.vbalance().v);
		if (offset.isEmpty()) {
			_rows->clear();
		}
		for (const auto &row : data.vtransactions().v) {
			const auto &item = row.data();
			const auto peer = item.vpeer().match([](
					const MTPDwalletTransactionPeerUser &user) {
				return Address(user.vuser_id().v);
			}, [](const auto &) {
				return tr::lng_internal_gram_admin(tr::now);
			});
			auto line = (item.is_incoming() ? u"+"_q : u"−"_q)
				+ Amount(item.vamount().v) + u"   ·   "_q + peer
				+ u"\n"_q + QDateTime::fromSecsSinceEpoch(item.vdate().v)
					.toLocalTime().toString(u"dd.MM.yyyy HH:mm"_q);
			if (const auto comment = item.vcomment()) {
				line += u"   ·   "_q + qs(*comment).simplified();
			}
			_rows->addItem(line);
		}
		const auto next = data.vnext_offset();
		_next = next ? qs(*next) : QString();
		if (_next == offset) {
			_next.clear();
		}
		_historyStatus->setText(_rows->count()
			? QString()
			: tr::lng_internal_gram_empty(tr::now));
		_loading = false;
		updateButtons();
	}).fail([this](const MTP::Error &) {
		_historyStatus->setText(tr::lng_wallet_state_error(tr::now));
		_loading = false;
		updateButtons();
	}).send();
}

void GramDialog::review() {
	const auto id = Recipient(_recipient->text());
	const auto amount = ParseAmount(_amount->text());
	const auto payload = Payload(amount, _comment->text());
	if (!id || quint64(id) == _session->userId().bare) {
		_status->setText(tr::lng_wallet_send_invalid_address(tr::now));
	} else if (!amount) {
		_status->setText(tr::lng_internal_gram_amount(tr::now));
	} else if (amount > _available) {
		_status->setText(tr::lng_wallet_send_error_insufficient(tr::now));
	} else if (!payload) {
		_status->setText(tr::lng_wallet_comment_too_long(tr::now));
	} else {
		auto randomId = quint64(0);
		while (!randomId) {
			randomId = QRandomGenerator::system()->generate64();
		}
		_payment = Payment{ id, *payload, randomId };
		_status->setText(Amount(amount) + u"  →  "_q + Address(id));
		updateButtons();
	}
}

void GramDialog::submit() {
	if (!_payment || _sending || _loading || Core::App().passcodeLocked()) {
		return;
	}
	_sending = true;
	updateButtons();
	const auto id = _payment->recipient;
	const auto user = _session->data().userLoaded(UserId(quint64(id)));
	// telesrv resolves a numeric recipient server-side if not cached here.
	_api.request(MTPwallet_SendTransfer(
		MTP_flags(0),
		MTP_bytes(_payment->payload),
		MTPbytes(),
		MTP_inputUser(MTP_long(id), MTP_long(user ? user->accessHash() : 0)),
		MTP_long(_payment->randomId)
	)).handleAllErrors().done([this](const MTPUpdates &) {
		// The internal ledger acknowledges with empty Updates after COMMIT.
		_sending = _uncertain = false;
		_payment.reset();
		_recipient->clear();
		_amount->clear();
		_comment->clear();
		_status->setText(tr::lng_wallet_connect_request_sent(tr::now));
		load({});
	}).fail([this](const MTP::Error &error) {
		_sending = false;
		_uncertain = (error.code() <= 0 || error.code() >= 500);
		if (!_uncertain) {
			_payment.reset();
		}
		_status->setText(_uncertain
			? tr::lng_internal_gram_unknown(tr::now)
			: (error.type() == u"BALANCE_TOO_LOW"_q)
			? tr::lng_wallet_send_error_insufficient(tr::now)
			: tr::lng_wallet_send_error_failed(tr::now) + u" "_q + error.type());
		load({});
	}).send();
}

} // namespace

void OpenFromMenu(not_null<Main::Session*> session, QWidget *parent) {
	// Coalesce repeated clicks while getState is pending. Keep the dialog
	// bound to the account that opened it, even in a multi-account window.
	static QHash<Main::Session*, QPointer<GramDialog>> dialogs;
	const auto key = static_cast<Main::Session*>(session);
	if (!dialogs.contains(key)) {
		session->lifetime().add([key] {
			delete dialogs.take(key).data();
		});
	}
	auto &dialog = dialogs[key];
	if (dialog) {
		dialog->raise();
		dialog->activateWindow();
		return;
	}
	dialog = new GramDialog(parent, session);
	dialog->probe();
}

} // namespace Wallet
