// Standalone Qt Core test, independent of wallet-engine and a live server.
#include "../SourceFiles/wallet/wallet_internal_gram_amount.h"

#include <cassert>
#include <limits>

int main() {
	using namespace Wallet::InternalGram;
	using namespace Qt::StringLiterals;
	constexpr auto maximum = std::numeric_limits<qint64>::max();
	assert(ParseAmount(u"0.000000001"_s) == 1);
	assert(ParseAmount(u"1,23"_s) == 1230000000);
	assert(ParseAmount(u"9223372036.854775807"_s) == maximum);
	for (const auto text : { u"0", u"1.", u"-1", u"+2", u"NaN", u"1e5",
			u"1.2.3", u"0.0000000001", u"9223372036.854775808" }) {
		assert(!ParseAmount(QString(text)));
	}
	for (const auto n : { qint64(1), kScale, kScale + 1, maximum }) {
		assert(ParseAmount(FormatAmount(n)) == n);
	}
	assert(Recipient(u"gram:1234"_s) == 1234);
	assert(Recipient(u"1234"_s) == 1234);
	assert(!Recipient(u"gram:0"_s));
	assert(!Recipient(u"gram:-1"_s));
	assert(!Recipient(u"0:1234"_s));
	assert(Payload(1, {}) == QByteArray("GRAM/1 1\n"));
	assert(Payload(1250000000, u"тест"_s)
		== QByteArray("GRAM/1 1250000000\n") + u"тест"_s.toUtf8());
	assert(Payload(1, QString(512, u'я')));
	assert(!Payload(1, QString(513, u'я')));
	assert(!Payload(1, QString(1, u'\0')));
	assert(!Payload(0, {}));
}
