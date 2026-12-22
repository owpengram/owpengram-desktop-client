/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_server_select.h"

#include "intro/intro_qr.h"
#include "intro/intro_widget.h"

#include "boxes/abstract_box.h"
#include "boxes/owpengram_add_server_box.h"
#include "boxes/owpengram_connecting_box.h"
#include "boxes/owpengram_server_details_box.h"
#include "boxes/premium_limits_box.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "owpengram/owpengram_servers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/effects/animations.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/toast/toast.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "styles/style_intro.h"

#include <QRegion>

#include <cmath>

namespace Intro {
namespace details {
namespace {

class ServerRow final : public Ui::RippleButton {
public:
	ServerRow(
		QWidget *parent,
		Owpengram::Server server,
		Fn<void()> details,
		Fn<void()> join);

private:
	void setStatus(bool online, int latencyMs);
	void updateLayout();
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	QImage prepareRippleMask() const override;

	const Owpengram::Server _server;
	const Fn<void()> _details;
	const Fn<void()> _join;

	object_ptr<Ui::RpWidget> _logo;
	object_ptr<Ui::FlatLabel> _name;
	object_ptr<Ui::FlatLabel> _endpoint;
	object_ptr<Ui::FlatLabel> _status;
	object_ptr<Ui::FlatLabel> _latency;
	object_ptr<Ui::RoundButton> _joinButton;

	std::optional<bool> _online;
	Ui::Animations::Basic _checkingAnimation;
	QRect _dotRect;
};

ServerRow::ServerRow(
	QWidget *parent,
	Owpengram::Server server,
	Fn<void()> details,
	Fn<void()> join)
: RippleButton(parent, st::defaultRippleAnimation)
, _server(std::move(server))
, _details(std::move(details))
, _join(std::move(join))
, _logo(this)
, _name(this, _server.name, st::introServerRowName)
, _endpoint(
	this,
	tr::lng_owpengram_server_endpoint_short(
		tr::now,
		lt_host,
		_server.host,
		lt_port,
		QString::number(_server.port)),
	st::introServerRowEndpoint)
, _status(this, tr::lng_owpengram_server_checking(tr::now), st::introServerRowStatus)
, _latency(this, QString(), st::introServerRowLatency)
, _joinButton(
	this,
	rpl::single(tr::lng_owpengram_server_join(tr::now)),
	st::introServerRowJoinButton) {
	const auto size = st::introServerRowAvatarSize;
	_logo->resize(size, size);
	_logo->setAttribute(Qt::WA_TransparentForMouseEvents);
	_logo->paintRequest(
	) | rpl::on_next([=, path = Owpengram::ResolveServerLogoPath(_server.logoPath)] {
		auto p = QPainter(_logo);
		PainterHighQualityEnabler hq(p);
		if (path.isEmpty()) {
			static const QColor kColors[7] = {
				QColor(0xE5, 0x39, 0x35),
				QColor(0xE6, 0x4A, 0x19),
				QColor(0x43, 0xA0, 0x47),
				QColor(0x00, 0x88, 0x8D),
				QColor(0x19, 0x76, 0xD2),
				QColor(0x51, 0x2D, 0xA8),
				QColor(0xF5, 0x7F, 0x17),
			};
			const int colorIdx = int(qHash(_server.name) % 7u);
			p.setPen(Qt::NoPen);
			p.setBrush(kColors[colorIdx]);
			p.drawEllipse(0, 0, size, size);
			const auto ch = _server.name.isEmpty()
				? QChar('?')
				: _server.name.at(0).toUpper();
			p.setPen(Qt::white);
			auto font = p.font();
			font.setPixelSize(size / 2);
			font.setBold(true);
			p.setFont(font);
			p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, ch);
		} else {
			// Keyed on "is this bundled art" rather than on isOfficial:
			// ":/gui/art/..." logos ship pre-shaped and carry transparency
			// outside the circle, so masking them would clip the design.
			// Everything else is an arbitrary rectangular image -- picked by
			// the user, or fetched from the server by RefreshServersInfo --
			// and has to be cropped to the circle. The official server now
			// gets a fetched logo too, so isOfficial no longer implies
			// bundled art, which is what left it square here.
			const auto circleMask = !path.startsWith(u":/"_q);
			const auto image = QPixmap(path).scaled(
				size,
				size,
				circleMask
					? Qt::KeepAspectRatioByExpanding
					: Qt::KeepAspectRatio,
				Qt::SmoothTransformation);
			const auto left = (size - image.width()) / 2;
			const auto top = (size - image.height()) / 2;
			if (circleMask) {
				p.setPen(Qt::NoPen);
				p.setBrush(st::boxBg);
				p.drawEllipse(0, 0, size, size);
				// QRegion-based clipping (the previous QRegion::Ellipse) is
				// always rasterized with hard, aliased edges in Qt no matter
				// what PainterHighQualityEnabler sets -- it's a genuinely
				// different clip path than a QPainterPath's, which does
				// respect antialiasing. That mismatch is what made a custom
				// server's logo render as a visibly jagged circle instead of
				// a smooth one.
				auto clipPath = QPainterPath();
				clipPath.addEllipse(0, 0, size, size);
				p.setClipPath(clipPath);
			}
			p.drawPixmap(left, top, image);
		}
	}, _logo->lifetime());

	_name->setAttribute(Qt::WA_TransparentForMouseEvents);
	_endpoint->setAttribute(Qt::WA_TransparentForMouseEvents);
	_status->setAttribute(Qt::WA_TransparentForMouseEvents);
	_latency->setAttribute(Qt::WA_TransparentForMouseEvents);

	_latency->hide();

	setClickedCallback(_details);
	_joinButton->setClickedCallback([=] {
		_join();
	});

	_checkingAnimation.init([=](crl::time) {
		if (_online.has_value()) {
			return false;
		}
		update();
		return true;
	});
	_checkingAnimation.start();

	Owpengram::CheckServerOnline(_server, crl::guard(this, [=](
			bool online,
			int latencyMs) {
		setStatus(online, latencyMs);
	}));

	resize(parent->width(), st::introServerRowHeight);
	updateLayout();
}

void ServerRow::setStatus(bool online, int latencyMs) {
	_online = online;
	_checkingAnimation.stop();
	_status->setText(online
		? tr::lng_owpengram_server_online(tr::now)
		: tr::lng_owpengram_server_offline(tr::now));
	_status->setTextColorOverride(online
		? st::windowActiveTextFg->c
		: st::attentionButtonFg->c);
	if (online && latencyMs >= 0) {
		_latency->setText(tr::lng_owpengram_server_latency_short(
			tr::now,
			lt_latency,
			QString::number(latencyMs)));
		_latency->show();
	} else {
		_latency->setText(QString());
		_latency->hide();
	}
	updateLayout();
	update();
}

void ServerRow::updateLayout() {
	const auto padding = st::introServerRowPadding;
	const auto avatarSize = st::introServerRowAvatarSize;
	const auto joinWidth = st::introServerRowJoinButton.width;
	const auto joinHeight = st::introServerRowJoinButton.height;
	const auto statusWidth = st::introServerRowStatusWidth;

	const auto joinLeft = width() - padding.right() - joinWidth;
	const auto joinTop = (height() - joinHeight) / 2;
	_joinButton->moveToLeft(joinLeft, joinTop);

	const auto statusRight = joinLeft - st::introServerRowJoinSkip;
	const auto statusLeft = statusRight - statusWidth;

	_status->resizeToWidth(statusWidth);
	_latency->resizeToWidth(statusWidth);
	const auto statusBlockHeight = _status->height()
		+ (_latency->isHidden() ? 0 : (_latency->height() + 2));
	const auto statusTop = (height() - statusBlockHeight) / 2;
	_status->moveToLeft(statusLeft, statusTop);
	_latency->moveToLeft(statusLeft, statusTop + _status->height() + 2);

	const auto dotSize = st::introServerRowStatusDot;
	const auto dotTop = statusTop + (_status->height() - dotSize) / 2;
	_dotRect = QRect(
		statusLeft - dotSize - st::introServerRowStatusDotSkip,
		dotTop,
		dotSize,
		dotSize);

	const auto infoLeft = padding.left() + avatarSize + st::introServerRowAvatarSkip;
	const auto infoRight = statusLeft - st::introServerRowJoinSkip;
	const auto infoWidth = std::max(infoRight - infoLeft, 1);

	_name->resizeToWidth(infoWidth);
	_endpoint->resizeToWidth(infoWidth);

	const auto textBlockHeight = _name->height() + 3 + _endpoint->height();
	const auto textTop = (height() - textBlockHeight) / 2;
	_name->moveToLeft(infoLeft, textTop);
	_endpoint->moveToLeft(infoLeft, textTop + _name->height() + 3);

	_logo->moveToLeft(
		padding.left(),
		(height() - avatarSize) / 2);
}

void ServerRow::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.setClipRect(e->rect());
	PainterHighQualityEnabler hq(p);

	const auto radius = st::introServerRowRadius;
	p.setPen(Qt::NoPen);
	p.setBrush(isOver() ? st::windowBgOver : st::boxBg);
	p.drawRoundedRect(rect(), radius, radius);

	if (_dotRect.isValid()) {
		p.setPen(Qt::NoPen);
		if (!_online.has_value()) {
			const auto phase = (crl::now() - _checkingAnimation.started()) % 1200;
			const auto wave = 0.5 + 0.5 * std::sin(phase / 1200. * 6.283185307);
			auto color = st::windowSubTextFg->c;
			color.setAlpha(int(80 + 175 * wave));
			p.setBrush(color);
		} else {
			p.setBrush(*_online ? st::windowActiveTextFg : st::attentionButtonFg);
		}
		p.drawEllipse(_dotRect);
	}

	paintRipple(p, 0, 0);
}

void ServerRow::resizeEvent(QResizeEvent *e) {
	RippleButton::resizeEvent(e);
	updateLayout();
}

QImage ServerRow::prepareRippleMask() const {
	return Ui::RippleAnimation::RoundRectMask(
		size(),
		st::introServerRowRadius);
}

} // namespace

ServerSelectWidget::ServerSelectWidget(
	QWidget *parent,
	not_null<Main::Account*> account,
	not_null<Data*> data)
: Step(parent, account, data, false)
, _panel(Ui::CreateChild<Ui::RpWidget>(this))
, _scroll(Ui::CreateChild<Ui::ScrollArea>(_panel))
, _rowsContainer(_scroll->setOwnedWidget(object_ptr<Ui::RpWidget>(_scroll)))
, _ownTitle(
	Ui::CreateChild<Ui::FlatLabel>(
		this,
		tr::lng_owpengram_server_selection_title(tr::now),
		st::introTitle))
, _ownDescription(
	Ui::CreateChild<Ui::FlatLabel>(
		this,
		tr::lng_owpengram_server_selection_subtitle(tr::now),
		st::introDescription))
, _addServer(
	this,
	rpl::single(tr::lng_owpengram_server_add(tr::now)),
	st::introServerAddButton)
, _statusTimer([=] {
	// OwpenGram: no online probes while the picker is not on screen
	// (another intro step, window in tray); activate() probes at once
	// when the picker comes back.
	if (!isVisible()) {
		return;
	}
	rebuildList();
}) {
	// Use empty strings so Step's built-in title/description are invisible
	setTitleText(rpl::single(QString()));
	setDescriptionText(TextWithEntities());

	_ownTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
	_ownDescription->setAttribute(Qt::WA_TransparentForMouseEvents);

	_panel->setAttribute(Qt::WA_OpaquePaintEvent, false);
	_panel->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(_panel);
		PainterHighQualityEnabler hq(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		const auto radius = st::introServerListPanelRadius;
		p.drawRoundedRect(_panel->rect(), radius, radius);
	}, _panel->lifetime());

	_scroll->setAttribute(Qt::WA_OpaquePaintEvent, false);

	_addServer->setClickedCallback([=] {
		// A second click before the box from the first one finishes
		// animating in (or an owpg://addserver link arriving in the same
		// moment) must be a no-op -- see AddServerBox::IsOpen's doc comment.
		if (AddServerBox::IsOpen()) {
			return;
		}
		const auto weak = base::make_weak(this);
		Ui::show(Box<AddServerBox>([=](Owpengram::Server server) {
			Ui::PostponeCall(weak, [=] {
				if (weak) {
					rebuildList();
				}
			});
		}));
	});

	// The custom-server list can also change from outside this screen's own
	// Add Server button -- e.g. an owpg://addserver link opened from a
	// browser while this screen already happens to be showing opens
	// AddServerBox globally (see Core::Application::openLocalUrl), with no
	// reference back to this particular widget to refresh directly.
	// Subscribing here instead of relying only on the button's own callback
	// above is what makes a just-added server show up immediately rather
	// than only after leaving and re-entering this screen.
	Owpengram::CustomServersChanges(
	) | rpl::on_next([=] {
		if (!isVisible()) {
			return; // OwpenGram: activate() rebuilds (and probes) on return.
		}
		rebuildList();
	}, lifetime());
}

void ServerSelectWidget::finishInit() {
	updateListGeometry();
	rebuildList();
}

void ServerSelectWidget::activate() {
	Step::activate();
	updateListGeometry();
	rebuildList();
	showChildren();
	_panel->show();
	_scroll->show();
	_rowsContainer->show();
	_addServer->show();
	_statusTimer.cancel();
	_statusTimer.callEach(30000);

	// Pull each server's current name/description/icon. Without this the
	// list keeps showing whatever identity was captured when the server was
	// added, so an operator changing the logo or title only reached users
	// who happened to open Edit Server and re-fetch by hand.
	//
	// Fire-and-forget: anything that actually changed is written and fires
	// CustomServersChanges, which the constructor subscribes to, so the
	// rows update themselves once the replies land. Nothing changed means
	// no notification and no rebuild -- which is also why this is called
	// from activate() and never from rebuildList().
	Owpengram::RefreshServersInfo();
}

void ServerSelectWidget::submit() {
}

rpl::producer<QString> ServerSelectWidget::nextButtonText() const {
	return rpl::single(QString());
}

int ServerSelectWidget::contentLeft() const {
	return (width() - listWidth()) / 2;
}

int ServerSelectWidget::listWidth() const {
	const auto available = width() - 2 * st::introSettingsSkip;
	return std::clamp(
		available,
		st::introServerListMinWidth,
		st::introServerListMaxWidth);
}

int ServerSelectWidget::listInnerWidth() const {
	const auto padding = st::introServerListPanelPadding;
	return listWidth() - padding.left() - padding.right();
}

int ServerSelectWidget::listPanelHeight(int panelTop) const {
	const auto padding = st::introServerListPanelPadding;
	const auto contentHeight = _rowsContainer->height();
	const auto natural = contentHeight
		+ padding.top()
		+ padding.bottom();
	const auto maxHeight = height() - panelTop - st::introServerListBottom;
	return std::clamp(
		natural,
		st::introServerListMinHeight,
		std::max(maxHeight, st::introServerListMinHeight));
}

void ServerSelectWidget::rebuildList() {
	const auto children = _rowsContainer->children();
	for (auto i = children.size() - 1; i >= 0; --i) {
		delete children[i];
	}

	const auto join = [=](const Owpengram::Server &server) {
		joinServer(server);
	};
	const auto details = [=](const Owpengram::Server &server) {
		const auto weak = base::make_weak(this);
		const auto editFn = Owpengram::IsRemovableServer(server)
			? Fn<void()>(crl::guard(weak, [=, s = server] {
				if (weak && !AddServerBox::IsOpen()) {
					Ui::show(Box<AddServerBox>(
						[=](Owpengram::Server) {
							if (weak) rebuildList();
						},
						s));
				}
			}))
			: Fn<void()>(nullptr);
		Ui::show(Box<ServerDetailsBox>(
			server,
			join,
			crl::guard(weak, [=] {
				if (weak) {
					rebuildList();
				}
			}),
			editFn));
	};

	auto servers = std::vector<Owpengram::Server>();
	for (const auto &server : Owpengram::ListServers()) {
		if (server.valid()) {
			servers.push_back(server);
		}
	}

	const auto width = listInnerWidth();
	const auto rowHeight = st::introServerRowHeight;
	const auto spacing = st::introServerRowSpacing;
	auto y = 0;
	for (const auto &server : servers) {
		const auto row = Ui::CreateChild<ServerRow>(
			_rowsContainer,
			server,
			[=] { details(server); },
			[=] { join(server); });
		row->setGeometry(0, y, width, rowHeight);
		row->show();
		y += rowHeight + spacing;
	}
	_rowsContainer->resize(width, servers.empty() ? 0 : (y - spacing));
	updateListGeometry();
}

void ServerSelectWidget::joinServer(const Owpengram::Server &server) {
	if (!server.valid()) {
		Ui::Toast::Show(tr::lng_owpengram_server_invalid(tr::now));
		return;
	}
	// The Telegram free/premium account limit only applies to Telegram accounts
	// (kPremiumMaxAccounts cap is preserved in Domain::maxAccounts()); custom
	// self-hosted servers are unlimited. Enforce it here, once the chosen
	// server's type is known, with the usual premium upsell box.
	if (server.isTelegram) {
		auto &domain = Core::App().domain();
		if (domain.telegramAccountsCount() >= domain.maxAccounts()) {
			const auto authed = domain.maybeLastOrSomeAuthedAccount();
			if (authed && authed->sessionExists()) {
				Ui::show(Box(AccountsLimitBox, &authed->session()));
			} else {
				Ui::Toast::Show(tr::lng_accounts_limit_title(tr::now));
			}
			return;
		}
	}
	const auto weak = base::make_weak(this);
	Owpengram::CheckServerOnline(server, crl::guard(weak, [=](bool online, int) {
		if (!weak) {
			return;
		}
		if (!online) {
			Ui::show(Ui::MakeConfirmBox({
				.text = tr::lng_owpengram_server_offline_confirm(),
				.confirmed = crl::guard(weak, [=] {
					proceedJoin(server);
				}),
				.confirmText = tr::lng_owpengram_server_join(),
			}));
			return;
		}
		proceedJoin(server);
	}));
}

void ServerSelectWidget::proceedJoin(const Owpengram::Server &server) {
	if (!server.valid()) {
		Ui::Toast::Show(tr::lng_owpengram_server_invalid(tr::now));
		return;
	}
	const auto weak = base::make_weak(this);
	Owpengram::ApplyServerToAccount(&account(), server);
	const auto cancel = std::make_shared<Fn<void()>>();
	// Shown from the first frame with a working Cancel button (see
	// ConnectingBox) -- a dead/unreachable server must never force the user
	// to sit through the full 30s timeout with no way out.
	const auto box = Ui::show(Box<ConnectingBox>(crl::guard(weak, [=] {
		if (*cancel) {
			(*cancel)();
		}
	})));
	*cancel = Owpengram::WaitForServerConnection(&account(), server, crl::guard(weak, [=](
			bool ok) {
		if (!weak) {
			return;
		}
		if (ok) {
			if (box) {
				box->closeBox();
			}
			goNext<QrWidget>();
		} else if (box) {
			// Timed out: let the user dismiss the box but stay on this screen.
			box->showFailed();
		}
	}));
}

void ServerSelectWidget::resizeEvent(QResizeEvent *e) {
	Step::resizeEvent(e);
	updateListGeometry();
}

void ServerSelectWidget::showEvent(QShowEvent *e) {
	Step::showEvent(e);
	updateListGeometry();
}

void ServerSelectWidget::updateRowsGeometry() {
	const auto width = listInnerWidth();
	const auto rowHeight = st::introServerRowHeight;
	const auto spacing = st::introServerRowSpacing;
	auto y = 0;
	for (const auto child : _rowsContainer->children()) {
		const auto row = static_cast<ServerRow*>(child);
		row->setGeometry(0, y, width, rowHeight);
		y += rowHeight + spacing;
	}
	if (y > 0) {
		_rowsContainer->resize(width, y - spacing);
	}
}

void ServerSelectWidget::updateListGeometry() {
	const auto panelWidth = listWidth();
	const auto left = (width() - panelWidth) / 2;

	// Position our own title and description above the panel
	const auto titleTop = contentTop() + st::introTitleTop;
	_ownTitle->resizeToWidth(panelWidth);
	_ownTitle->moveToLeft(left, titleTop);

	const auto descTop = _ownTitle->y() + _ownTitle->height() + 6;
	_ownDescription->resizeToWidth(panelWidth - _addServer->width() - 12);
	_ownDescription->moveToLeft(left, descTop);

	// Add Server button aligned to the right of the description row
	_addServer->moveToLeft(
		left + panelWidth - _addServer->width(),
		descTop + (_ownDescription->height() - _addServer->height()) / 2);

	// Panel starts right below description
	const auto top = _ownDescription->y() + _ownDescription->height() + st::introServerListTop;
	const auto panelHeight = listPanelHeight(top);
	_panel->setGeometry(left, top, panelWidth, panelHeight);

	const auto padding = st::introServerListPanelPadding;
	_scroll->setGeometry(
		padding.left(),
		padding.top(),
		panelWidth - padding.left() - padding.right(),
		panelHeight - padding.top() - padding.bottom());

	updateRowsGeometry();
}

} // namespace details
} // namespace Intro
