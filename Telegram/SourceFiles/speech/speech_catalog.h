/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "mtproto/sender.h"
#include "speech/speech_model_rules.h"

namespace Data {
struct UpdatedFileReferences;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Speech {

class Store;

[[nodiscard]] QString Folder();
[[nodiscard]] QString LanguageName(const QString &base);
[[nodiscard]] QString VariantName(const QString &code);

class Catalog final : public base::has_weak_ptr {
public:
	Catalog();
	~Catalog();

	[[nodiscard]] Store &store() const;

	// OwpenGram: every server has its own list, asked only with a session
	// of that server; a scope is Owpengram::ServerScopeKeyForAccount().
	[[nodiscard]] QString scopeOf(not_null<Main::Session*> session) const;

	[[nodiscard]] bool supported(not_null<Main::Session*> session) const;
	[[nodiscard]] rpl::producer<bool> supportedValue(
		not_null<Main::Session*> session) const;

	[[nodiscard]] const ModelList &list(
		not_null<Main::Session*> session) const;
	[[nodiscard]] const ModelList &list(const QString &scope) const;
	[[nodiscard]] rpl::producer<> updates() const;
	[[nodiscard]] Main::Session *source(const QString &scope) const;
	[[nodiscard]] int64 fetchedAt(const QString &scope) const;

	[[nodiscard]] std::optional<Entry> entry(
		const QString &scope,
		const QString &key) const;
	[[nodiscard]] std::optional<Entry> vad(const QString &scope) const;
	[[nodiscard]] std::optional<Entry> languageIdentifier(
		const QString &scope) const;
	[[nodiscard]] std::optional<Model> model(
		not_null<Main::Session*> session,
		const QString &base) const;
	[[nodiscard]] std::vector<QString> variants(
		not_null<Main::Session*> session,
		const QString &base) const;
	[[nodiscard]] QString chooseVariant(
		not_null<Main::Session*> session,
		const QString &base,
		const QString &picked = QString()) const;

	void refresh(not_null<Main::Session*> session);
	void refreshReferences(
		const QString &scope,
		FnMut<void(const Data::UpdatedFileReferences&)> done);

private:
	struct Record {
		MTPVector<MTPTranscriptionModel> list;
		int64 fetchedAt = 0;
		int32 appVersion = 0;
		int32 libraryVersion = 0;
	};
	using Waiter = FnMut<void(const Data::UpdatedFileReferences&)>;
	struct Scope {
		QString key;
		Record record;
		std::vector<ListedEntry> entries;
		ModelList list;
		Main::Session *source = nullptr;
		std::optional<MTP::Sender> api;
		mtpRequestId requestId = 0;
		std::vector<Waiter> waiters;
		base::Timer timer;
		crl::time guardUntil = 0;
		bool empty = true;
		bool explicitly = false;
	};

	[[nodiscard]] static std::optional<Record> ParseRecord(
		const QByteArray &bytes);
	[[nodiscard]] static QByteArray SerializeRecord(const Record &record);

	[[nodiscard]] Scope *find(const QString &key) const;
	void ensure(const QString &key);
	[[nodiscard]] Main::Session *selected(const QString &key) const;

	void start();
	void load(not_null<Scope*> scope);
	void write(not_null<const Scope*> scope) const;
	void watchAccounts();
	void selectSources();
	void selectSource(not_null<Scope*> scope);
	void check(not_null<Scope*> scope);
	void send(not_null<Scope*> scope);
	void received(
		not_null<Scope*> scope,
		const MTPVector<MTPTranscriptionModel> &list);
	void failed(not_null<Scope*> scope, const MTP::Error &error);
	void apply(not_null<Scope*> scope, Record record);
	void rebuild(not_null<Scope*> scope);
	void notify(not_null<Scope*> scope, bool answered);

	const int32 _version = 0;
	const std::unique_ptr<Store> _store;
	base::flat_map<QString, std::unique_ptr<Scope>> _scopes;
	base::flat_map<not_null<Main::Session*>, QString> _sessionScopes;
	rpl::event_stream<> _updates;
	rpl::lifetime _accountsLifetime;
	rpl::lifetime _lifetime;

};

} // namespace Speech
