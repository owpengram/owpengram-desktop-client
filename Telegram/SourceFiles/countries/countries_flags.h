/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

struct TextWithEntities;

namespace Ui::Text {
class CustomEmoji;
} // namespace Ui::Text

namespace Countries {

[[nodiscard]] bool HasFlagImage(const QString &iso2);
[[nodiscard]] QImage FlagImage(const QString &iso2, int size);
[[nodiscard]] TextWithEntities FlagWithEntities(const QString &iso2);
[[nodiscard]] std::unique_ptr<Ui::Text::CustomEmoji> TryMakeFlagEmoji(
	QStringView data);

} // namespace Countries
