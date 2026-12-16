/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "speech/speech_catalog.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "core/version.h"
#include "data/data_file_origin.h"
#include "data/data_peer_values.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "owpengram/owpengram_servers.h"
#include "settings.h"
#include "speech/speech_native.h"
#include "speech/speech_store.h"
#include "spellcheck/spellcheck_types.h"
#include "ui/boxes/choose_language_box.h"

#include <QtCore/QDataStream>
#include <QtCore/QDateTime>
#include <QtCore/QLocale>

namespace Speech {
namespace {

constexpr auto kRecordFormat = quint32(4);
constexpr auto kMaxRecordSize = qint64(4 * 1024 * 1024);

[[nodiscard]] int64 WallNow() {
	return QDateTime::currentMSecsSinceEpoch();
}

[[nodiscard]] bool HasInstalled(const ModelList &list) {
	return ranges::any_of(list.models, [](const Model &model) {
		return (model.installedId != 0);
	});
}

[[nodiscard]] std::optional<Entry> EntryIn(
		const ModelList &list,
		const QString &key) {
	const auto i = ranges::find_if(list.entries, [&](const Entry &entry) {
		return !entry.superseded && (entry.key == key);
	});
	if (i == end(list.entries)) {
		return std::nullopt;
	}
	return *i;
}

[[nodiscard]] std::optional<Entry> SpecialIn(
		const ModelList &list,
		int index) {
	if (index < 0) {
		return std::nullopt;
	}
	return list.entries[index];
}

[[nodiscard]] std::optional<Model> ModelIn(
		const ModelList &list,
		const QString &base) {
	const auto i = list.routes.find(BaseLanguage(base));
	if (i == end(list.routes)) {
		return std::nullopt;
	}
	return list.models[i->second];
}

[[nodiscard]] QByteArray SerializeList(
		const MTPVector<MTPTranscriptionModel> &list) {
	auto buffer = mtpBuffer();
	list.write(buffer);
	return QByteArray(
		reinterpret_cast<const char*>(buffer.constData()),
		buffer.size() * sizeof(mtpPrime));
}

[[nodiscard]] std::optional<MTPVector<MTPTranscriptionModel>> ParseList(
		const QByteArray &bytes) {
	if (bytes.isEmpty() || (bytes.size() % sizeof(mtpPrime))) {
		return std::nullopt;
	}
	auto buffer = mtpBuffer();
	buffer.resize(bytes.size() / sizeof(mtpPrime));
	memcpy(buffer.data(), bytes.constData(), bytes.size());
	const mtpPrime *from = buffer.constData();
	const auto end = from + buffer.size();
	auto result = MTPVector<MTPTranscriptionModel>();
	if (!result.read(from, end) || from != end) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] std::vector<ListedEntry> ListedEntries(
		const MTPVector<MTPTranscriptionModel> &list) {
	auto result = std::vector<ListedEntry>();
	result.reserve(list.v.size());
	for (const auto &model : list.v) {
		const auto &data = model.data();
		data.vdocument().match([&](const MTPDdocument &document) {
			auto codes = std::vector<QString>();
			codes.reserve(data.vlanguages().v.size());
			for (const auto &code : data.vlanguages().v) {
				codes.push_back(qs(code));
			}
			result.push_back({
				.codes = std::move(codes),
				.document = {
					.id = document.vid().v,
					.accessHash = document.vaccess_hash().v,
					.fileReference = document.vfile_reference().v,
					.size = int64(document.vsize().v),
					.dcId = document.vdc_id().v,
				},
				.version = data.vversion().v,
			});
		}, [](const MTPDdocumentEmpty &) {
		});
	}
	return result;
}

[[nodiscard]] crl::time FloodWait(const MTP::Error &error) {
	if (!MTP::IsFloodError(error)) {
		return 0;
	}
	const auto &type = error.type();
	const auto seconds = type.mid(type.lastIndexOf(u'_') + 1).toLongLong();
	return std::clamp(
		seconds,
		int64(0),
		int64(std::numeric_limits<int32>::max())) * 1000;
}

[[nodiscard]] bool IsAsciiLetters(const QString &value) {
	return ranges::all_of(value, [](QChar ch) {
		return (ch >= u'a' && ch <= u'z') || (ch >= u'A' && ch <= u'Z');
	});
}

[[nodiscard]] bool IsAsciiDigits(const QString &value) {
	return ranges::all_of(value, [](QChar ch) {
		return (ch >= u'0' && ch <= u'9');
	});
}

[[nodiscard]] QString SystemSubtagName(const QString &subtag) {
	if (subtag.size() == 4 && IsAsciiLetters(subtag)) {
		const auto script = QLocale::codeToScript(subtag);
		return (script != QLocale::AnyScript)
			? QLocale::scriptToString(script)
			: QString();
	} else if ((subtag.size() == 2 && IsAsciiLetters(subtag))
		|| (subtag.size() == 3 && IsAsciiDigits(subtag))) {
		const auto territory = QLocale::codeToTerritory(subtag.toUpper());
		return (territory != QLocale::AnyTerritory)
			? QLocale::territoryToString(territory)
			: QString();
	}
	return QString();
}

[[nodiscard]] QString Capitalized(const QString &subtag) {
	return subtag.isEmpty()
		? subtag
		: (subtag.front().toUpper() + subtag.mid(1));
}

[[nodiscard]] QString VariantLabel(const QString &code) {
	if (!code.compare(u"uz-Latin-Russian"_q, Qt::CaseInsensitive)) {
		return tr::lng_dictation_variant_latin_russian(tr::now);
	}
	const auto subtags = code.split(u'-').mid(1);
	auto names = QStringList();
	for (const auto &subtag : subtags) {
		auto name = SystemSubtagName(subtag);
		if (name.isEmpty()) {
			break;
		}
		names.push_back(std::move(name));
	}
	if (names.size() != subtags.size()) {
		names.clear();
		for (const auto &subtag : subtags) {
			names.push_back(Capitalized(subtag));
		}
	}
	return names.join(u", "_q);
}

} // namespace

QString Folder() {
	return cWorkingDir() + u"tdata/speech/"_q;
}

QString LanguageName(const QString &base) {
	const auto code = BaseLanguage(base);
	const auto language = QLocale::codeToLanguage(code);
	if (language == QLocale::AnyLanguage || language == QLocale::C) {
		return code;
	}
	const auto id = LanguageId{ language };
	return (id.twoLetterCode() == code)
		? Ui::LanguageName(id)
		: Ui::LanguageNameLocal(id);
}

QString VariantName(const QString &code) {
	const auto language = LanguageName(code);
	if (!code.contains(u'-')) {
		return language;
	}
	return tr::lng_dictation_language_variant(
		tr::now,
		lt_language,
		language,
		lt_variant,
		VariantLabel(code));
}

Catalog::Catalog()
: _version(LibraryVersion())
, _store(std::make_unique<Store>(this)) {
	_store->installedChanges() | rpl::on_next([=] {
		for (const auto &[key, scope] : _scopes) {
			rebuild(scope.get());
		}
		_updates.fire({});
	}, _lifetime);
	if (_version > 0) {
		crl::on_main(this, [=] {
			start();
		});
	}
}

Catalog::~Catalog() = default;

Store &Catalog::store() const {
	return *_store;
}

QString Catalog::scopeOf(not_null<Main::Session*> session) const {
	const auto i = _sessionScopes.find(session);
	return (i != end(_sessionScopes))
		? i->second
		: Owpengram::ServerScopeKeyForAccount(&session->account());
}

bool Catalog::supported(not_null<Main::Session*> session) const {
	const auto scope = find(scopeOf(session));
	if (!scope || !scope->source) {
		return false;
	} else if (scope->empty) {
		// OwpenGram: a server without models still uses the installed ones.
		if (scope->key.isEmpty() || !HasInstalled(scope->list)) {
			return false;
		}
	}
	const auto gate = session->appConfig().speechToText();
	return (gate == u"enabled"_q)
		|| (gate == u"premium"_q && session->premium());
}

rpl::producer<bool> Catalog::supportedValue(
		not_null<Main::Session*> session) const {
	const auto weak = base::make_weak(session);
	return rpl::make_producer<bool>([=](auto consumer) {
		auto result = rpl::lifetime();
		const auto strong = weak.get();
		if (!strong || strong->account().maybeSession() != strong) {
			consumer.put_next(false);
			consumer.put_done();
			return result;
		}
		struct State {
			rpl::lifetime sources;
			bool started = false;
		};
		const auto state = result.make_state<State>();
		strong->account().sessionChanges(
		) | rpl::on_next([=] {
			state->sources.destroy();
			consumer.put_next(false);
			consumer.put_done();
		}, result);
		rpl::merge(
			strong->appConfig().refreshed(),
			Data::AmPremiumValue(strong) | rpl::to_empty,
			_updates.events()
		) | rpl::on_next([=] {
			if (state->started) {
				consumer.put_next(supported(strong));
			}
		}, state->sources);
		state->started = true;
		consumer.put_next(supported(strong));
		return result;
	}) | rpl::distinct_until_changed();
}

const ModelList &Catalog::list(not_null<Main::Session*> session) const {
	return list(scopeOf(session));
}

const ModelList &Catalog::list(const QString &scope) const {
	static const auto kEmpty = ModelList();
	const auto found = find(scope);
	return found ? found->list : kEmpty;
}

rpl::producer<> Catalog::updates() const {
	return _updates.events();
}

Main::Session *Catalog::source(const QString &scope) const {
	const auto found = find(scope);
	return found ? found->source : nullptr;
}

int64 Catalog::fetchedAt(const QString &scope) const {
	const auto found = find(scope);
	return found ? found->record.fetchedAt : 0;
}

std::optional<Entry> Catalog::entry(
		const QString &scope,
		const QString &key) const {
	return EntryIn(list(scope), key);
}

std::optional<Entry> Catalog::vad(const QString &scope) const {
	const auto &found = list(scope);
	return SpecialIn(found, found.vad);
}

std::optional<Entry> Catalog::languageIdentifier(
		const QString &scope) const {
	const auto &found = list(scope);
	return SpecialIn(found, found.languageIdentifier);
}

std::optional<Model> Catalog::model(
		not_null<Main::Session*> session,
		const QString &base) const {
	return ModelIn(list(session), base);
}

std::vector<QString> Catalog::variants(
		not_null<Main::Session*> session,
		const QString &base) const {
	const auto found = model(session, base);
	return found ? Variants(*found, base) : std::vector<QString>();
}

QString Catalog::chooseVariant(
		not_null<Main::Session*> session,
		const QString &base,
		const QString &picked) const {
	const auto found = model(session, base);
	return found ? ChooseVariant(*found, base, picked) : BaseLanguage(base);
}

void Catalog::refresh(not_null<Main::Session*> session) {
	const auto scope = find(scopeOf(session));
	if (scope
		&& scope->source
		&& !scope->requestId
		&& crl::now() >= scope->guardUntil) {
		scope->explicitly = true;
		check(scope);
	}
}

void Catalog::refreshReferences(
		const QString &scope,
		FnMut<void(const Data::UpdatedFileReferences&)> done) {
	const auto found = find(scope);
	if (!found || !found->source) {
		done(Data::UpdatedFileReferences());
		return;
	}
	found->waiters.push_back(std::move(done));
	check(found);
}

std::optional<Catalog::Record> Catalog::ParseRecord(const QByteArray &bytes) {
	auto stream = QDataStream(bytes);
	stream.setVersion(QDataStream::Qt_5_1);
	auto format = quint32();
	auto fetchedAt = qint64();
	auto appVersion = qint32();
	auto libraryVersion = qint32();
	auto serialized = QByteArray();
	stream >> format;
	if (format != kRecordFormat) {
		return std::nullopt;
	}
	stream >> fetchedAt >> appVersion >> libraryVersion >> serialized;
	auto list = ParseList(serialized);
	if (stream.status() != QDataStream::Ok
		|| !stream.atEnd()
		|| fetchedAt <= 0
		|| !list) {
		return std::nullopt;
	}
	return Record{
		.list = std::move(*list),
		.fetchedAt = fetchedAt,
		.appVersion = appVersion,
		.libraryVersion = libraryVersion,
	};
}

QByteArray Catalog::SerializeRecord(const Record &record) {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	stream
		<< kRecordFormat
		<< qint64(record.fetchedAt)
		<< qint32(record.appVersion)
		<< qint32(record.libraryVersion)
		<< SerializeList(record.list);
	return result;
}

Catalog::Scope *Catalog::find(const QString &key) const {
	const auto i = _scopes.find(key);
	return (i != end(_scopes)) ? i->second.get() : nullptr;
}

void Catalog::ensure(const QString &key) {
	if (find(key)) {
		return;
	}
	const auto raw = _scopes.emplace(
		key,
		std::make_unique<Scope>()).first->second.get();
	raw->key = key;
	raw->timer.setCallback([=] { check(raw); });
	load(raw);
}

Main::Session *Catalog::selected(const QString &key) const {
	if (Core::Quitting()) {
		return nullptr;
	}
	const auto production = [&](Main::Account *account) {
		const auto session = account ? account->maybeSession() : nullptr;
		return (session
			&& !account->mtp().isTestMode()
			&& (scopeOf(session) == key))
			? session
			: nullptr;
	};
	auto &domain = Core::App().domain();
	if (const auto session = production(domain.maybeProductionAccount())) {
		return session;
	}
	for (const auto &[index, account] : domain.accounts()) {
		if (const auto session = production(account.get())) {
			return session;
		}
	}
	return nullptr;
}

void Catalog::start() {
	_store->start();

	// OwpenGram: the old shared cache may hold any server's list.
	QFile::remove(Folder() + u"list"_q);

	Core::App().settings().proxy().connectionTypeChanges(
	) | rpl::on_next([=] {
		for (const auto &[key, scope] : _scopes) {
			check(scope.get());
		}
	}, _lifetime);

	auto &domain = Core::App().domain();
	rpl::merge(
		domain.activeValue() | rpl::to_empty,
		domain.accountsChanges()
	) | rpl::on_next([=] {
		watchAccounts();
		selectSources();
	}, _lifetime);
}

void Catalog::load(not_null<Scope*> scope) {
	auto file = QFile(ListPath(scope->key));
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto record = (file.size() <= kMaxRecordSize)
		? ParseRecord(file.readAll())
		: std::nullopt;
	if (record) {
		apply(scope, *record);
	} else {
		LOG(("Speech Error: the model list cache is malformed."));
	}
}

void Catalog::write(not_null<const Scope*> scope) const {
	const auto bytes = SerializeRecord(scope->record);
	if (bytes.size() > kMaxRecordSize
		|| !PrepareFolder()
		|| !WriteMetadata(ListPath(scope->key), bytes)) {
		LOG(("Speech Error: could not write the model list cache."));
	}
}

void Catalog::watchAccounts() {
	_accountsLifetime.destroy();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		account->sessionChanges(
		) | rpl::on_next([=] {
			selectSources();
		}, _accountsLifetime);
	}
}

void Catalog::selectSources() {
	_sessionScopes.clear();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			const auto key = Owpengram::ServerScopeKeyForAccount(
				account.get());
			_sessionScopes.emplace(session, key);
			ensure(key);
		}
	}
	auto scopes = std::vector<not_null<Scope*>>();
	scopes.reserve(_scopes.size());
	for (const auto &[key, scope] : _scopes) {
		scopes.push_back(scope.get());
	}
	const auto weak = base::make_weak(this);
	for (const auto scope : scopes) {
		selectSource(scope);
		if (!weak) {
			return;
		}
	}
}

void Catalog::selectSource(not_null<Scope*> scope) {
	const auto session = selected(scope->key);
	if (scope->source == session) {
		return;
	}
	scope->api.reset();
	scope->requestId = 0;
	scope->source = session;
	if (session) {
		scope->api.emplace(&session->mtp());
	}
	rebuild(scope);
	auto waiters = session
		? std::vector<Waiter>()
		: base::take(scope->waiters);
	check(scope);
	const auto weak = base::make_weak(this);
	for (auto &waiter : waiters) {
		waiter(Data::UpdatedFileReferences());
	}
	if (weak) {
		_updates.fire({});
	}
}

void Catalog::check(not_null<Scope*> scope) {
	if (Core::Quitting() || !scope->source || scope->requestId) {
		scope->timer.cancel();
		return;
	} else if (selected(scope->key) != scope->source) {
		crl::on_main(this, [=] {
			selectSource(scope);
		});
		return;
	}
	const auto &record = scope->record;
	const auto wall = WallNow();
	const auto due = (scope->explicitly || !scope->waiters.empty())
		? wall
		: ListRefreshAt({
			.fetchedAt = record.fetchedAt,
			.appVersion = record.appVersion,
			.libraryVersion = record.libraryVersion,
			.empty = scope->empty,
		}, AppVersion, _version, wall);
	const auto delay = std::max(
		crl::time(due - wall),
		scope->guardUntil - crl::now());
	if (delay > 0) {
		scope->timer.callOnce(std::min(delay, crl::time(kListRefresh)));
	} else if (scope->source->mtp().dcstate() != MTP::ConnectedState) {
		scope->timer.callOnce(kListRequestInterval);
	} else {
		send(scope);
	}
}

void Catalog::send(not_null<Scope*> scope) {
	scope->guardUntil = crl::now() + kListRequestInterval;
	scope->requestId = scope->api->request(
		MTPmessages_GetTranscriptionModels(MTP_int(_version))
	).done([=](const MTPVector<MTPTranscriptionModel> &result) {
		scope->requestId = 0;
		received(scope, result);
	}).fail([=](const MTP::Error &error) {
		scope->requestId = 0;
		failed(scope, error);
	}).handleAllErrors().send();
}

void Catalog::received(
		not_null<Scope*> scope,
		const MTPVector<MTPTranscriptionModel> &list) {
	scope->explicitly = false;
	apply(scope, {
		.list = list,
		.fetchedAt = WallNow(),
		.appVersion = AppVersion,
		.libraryVersion = _version,
	});
	write(scope);
	rebuild(scope);
	notify(scope, true);
}

void Catalog::failed(not_null<Scope*> scope, const MTP::Error &error) {
	LOG(("Speech Error: model list request failed, %1 %2."
		).arg(error.code()
		).arg(error.type()));
	scope->explicitly = false;
	if (!MTP::IsTemporaryError(error) && error.code() != 401) {
		received(scope, MTP_vector<MTPTranscriptionModel>());
		return;
	} else if (MTP::IsFloodError(error)) {
		scope->guardUntil = std::max(
			scope->guardUntil,
			crl::now() + FloodWait(error));
	}
	notify(scope, false);
}

void Catalog::apply(not_null<Scope*> scope, Record record) {
	scope->record = std::move(record);
	scope->entries = ListedEntries(scope->record.list);
}

void Catalog::rebuild(not_null<Scope*> scope) {
	scope->list = scope->source
		? BuildModelList(scope->entries, _store->installed())
		: ModelList();
	scope->empty = !ranges::contains(
		scope->list.entries,
		EntryKind::Recognizer,
		&Entry::kind);
}

void Catalog::notify(not_null<Scope*> scope, bool answered) {
	auto waiters = base::take(scope->waiters);
	const auto references = (answered && !waiters.empty())
		? Data::GetFileReferences(scope->record.list)
		: Data::UpdatedFileReferences();
	check(scope);
	const auto weak = base::make_weak(this);
	for (auto &waiter : waiters) {
		waiter(references);
	}
	if (weak) {
		_updates.fire({});
	}
}

} // namespace Speech
