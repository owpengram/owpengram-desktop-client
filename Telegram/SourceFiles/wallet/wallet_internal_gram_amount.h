#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <optional>

namespace Wallet::InternalGram {

constexpr auto kScale = qint64(1000000000);

[[nodiscard]] inline bool Digits(const QString &value) {
	if (value.isEmpty()) {
		return false;
	}
	for (const auto ch : value) {
		if (ch < u'0' || ch > u'9') {
			return false;
		}
	}
	return true;
}

[[nodiscard]] inline qint64 ParseAmount(QString text) {
	text = text.trimmed().replace(u',', u'.');
	const auto dot = text.indexOf(u'.');
	const auto whole = (dot < 0) ? text : text.left(dot);
	const auto fraction = (dot < 0) ? QString() : text.mid(dot + 1);
	if (!Digits(whole) || fraction.size() > 9
		|| (dot >= 0 && !Digits(fraction))) {
		return 0;
	}
	auto ok = false;
	const auto value = (whole + fraction.leftJustified(9, u'0')).toLongLong(&ok);
	return ok ? value : 0;
}

[[nodiscard]] inline QString FormatAmount(qint64 value) {
	auto result = QString::number(value / kScale);
	if (const auto fraction = value % kScale) {
		auto tail = QString::number(fraction).rightJustified(9, u'0');
		while (tail.endsWith(u'0')) {
			tail.chop(1);
		}
		result += u'.' + tail;
	}
	return result;
}

[[nodiscard]] inline qint64 Recipient(QString text) {
	text = text.trimmed();
	if (text.startsWith(u"gram:")) {
		text.remove(0, 5);
	}
	return Digits(text) ? text.toLongLong() : 0;
}

[[nodiscard]] inline std::optional<QByteArray> Payload(
		qint64 amount,
		const QString &comment) {
	const auto utf8 = comment.toUtf8();
	if (amount <= 0 || utf8.size() > 1024 || utf8.contains('\0')) {
		return std::nullopt;
	}
	return QByteArray("GRAM/1 ") + QByteArray::number(amount) + '\n' + utf8;
}

} // namespace Wallet::InternalGram
