/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "countries/countries_flags.h"

#include "countries/countries_instance.h"
#include "ui/text/custom_emoji_instance.h"
#include "ui/text/text_custom_emoji.h"
#include "ui/text/text_utilities.h"

#include "styles/style_basic.h"

namespace Countries {
namespace {

[[nodiscard]] QString FlagEmojiPrefix() {
	return u"country-flag:"_q;
}

} // namespace

bool HasFlagImage(const QString &iso2) {
	return IsAnonymousNumbers(iso2);
}

QImage FlagImage(const QString &iso2, int size) {
	if (!HasFlagImage(iso2) || size <= 0) {
		return QImage();
	}
	const auto ratio = style::DevicePixelRatio();
	const auto pixels = size * ratio;
	const auto source = (pixels <= 32) ? 32 : (pixels <= 64) ? 64 : 128;
	auto result = QImage(
		u":/gui/art/anonymous_numbers_flag_%1.png"_q.arg(source)
	).convertToFormat(QImage::Format_ARGB32_Premultiplied);
	if (result.isNull()) {
		return QImage();
	} else if (result.width() != pixels || result.height() != pixels) {
		result = result.scaled(
			pixels,
			pixels,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
	}
	result.setDevicePixelRatio(ratio);
	return result;
}

TextWithEntities FlagWithEntities(const QString &iso2) {
	const auto emoji = Instance().flagEmojiByISO2(iso2);
	return HasFlagImage(iso2)
		? Ui::Text::SingleCustomEmoji(FlagEmojiPrefix() + iso2, emoji)
		: TextWithEntities{ emoji };
}

std::unique_ptr<Ui::Text::CustomEmoji> TryMakeFlagEmoji(QStringView data) {
	const auto prefix = FlagEmojiPrefix();
	if (!data.startsWith(prefix)) {
		return nullptr;
	}
	auto image = FlagImage(
		data.mid(prefix.size()).toString(),
		Ui::Text::AdjustCustomEmojiSize(st::emojiSize));
	if (image.isNull()) {
		return nullptr;
	}
	return std::make_unique<Ui::CustomEmoji::Internal>(
		data.toString(),
		std::move(image));
}

} // namespace Countries
