/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "owpengram/owpengram_updater.h"

#include "base/platform/base_platform_info.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "core/update_checker.h"
#include "lang/lang_keys.h"
#include "logs.h"
#include "settings.h"
#include "ui/boxes/confirm_box.h"
#include "window/window_controller.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>

#include <cerrno>
#include <memory>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif // Q_OS_WIN

#ifdef Q_OS_MAC
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;
#endif // Q_OS_MAC

#ifndef OWPENGRAM_BUILD
#define OWPENGRAM_BUILD 0
#endif // OWPENGRAM_BUILD

namespace Owpengram::Updater {
namespace {

#ifdef Q_OS_WIN
// The executable sits in a folder this user cannot write, typically
// C:\Program Files. Do the same swap as ApplyStaged() through a single
// elevated cmd.exe, so the user answers one UAC prompt. The running image
// may be renamed but not overwritten, hence move aside, then copy in; a
// failed copy moves the old file back.
bool SwapElevated(
		const QString &source,
		const QString &target,
		const QString &backup) {
	const auto native = [](const QString &path) {
		return QDir::toNativeSeparators(path);
	};
	const auto parameters = (u"/d /c del /f /q \"%1\" 2>nul & "
		"move /y \"%2\" \"%1\" && (copy /y /b \"%3\" \"%2\" "
		"|| (move /y \"%1\" \"%2\" & exit /b 1))"_q).arg(
			native(backup),
			native(target),
			native(source)).toStdWString();
	auto info = SHELLEXECUTEINFOW();
	info.cbSize = sizeof(info);
	info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
	info.lpVerb = L"runas";
	info.lpFile = L"cmd.exe";
	info.lpParameters = parameters.c_str();
	info.nShow = SW_HIDE;
	if (!ShellExecuteExW(&info) || !info.hProcess) {
		// ERROR_CANCELLED (1223) when the user declines the UAC prompt.
		LOG(("Update Error: elevated install not started, error %1"
			).arg(GetLastError()));
		return false;
	}
	const auto waited = WaitForSingleObject(info.hProcess, 5 * 60 * 1000);
	auto code = DWORD(1);
	if (waited != WAIT_OBJECT_0
		|| !GetExitCodeProcess(info.hProcess, &code)) {
		code = DWORD(1);
	}
	CloseHandle(info.hProcess);
	const auto installed = (code == 0)
		&& QFileInfo(target).size() == QFileInfo(source).size();
	if (!installed) {
		LOG(("Update Error: elevated install failed, exit code %1"
			).arg(code));
	}
	return installed;
}
#endif // Q_OS_WIN

constexpr auto kDefaultFeedUrl = "https://api.github.com/repos/owpengram/"
	"owpengram-desktop-client/releases/latest";
constexpr auto kReleasePageUrl = "https://github.com/owpengram/"
	"owpengram-desktop-client/releases/latest";
// owpg: where both our .deb and our .rpm install the binary.
constexpr auto kPackagedPath = "/usr/bin/OwpenGram";
#ifdef Q_OS_MAC
constexpr auto kMacBundleName = "OwpenGram.app";
#endif // Q_OS_MAC

// Names the folder rather than reusing tupdates/: upstream's ClearAll() wipes
// that whole tree whenever its own flow fails, which would take a staged
// OwpenGram update with it.
constexpr auto kStagedFolder = "owpengram-update";
constexpr auto kMarkerName = "staged";
constexpr auto kBackupSuffix = ".old";

// Sized for the JSON feed, not for the payload. A GitHub release response is
// a few kilobytes; anything near this is not a feed.
constexpr auto kMaxFeedSize = 512 * 1024;

std::optional<Release> PendingRelease;

[[nodiscard]] QString StagedFolder() {
	return cWorkingDir() + QString::fromLatin1(kStagedFolder);
}

[[nodiscard]] QString MarkerPath() {
	return StagedFolder() + '/' + QString::fromLatin1(kMarkerName);
}

// The executable on Windows and Linux, the .app bundle on macOS: there
// cExeName() is the bundle's name, see base::Integration.
[[nodiscard]] QString RunningExecutable() {
	return cExeDir() + cExeName();
}

enum class PackageKind {
	None,
	Deb,
	Rpm,
};

// owpg: which package manager installed this binary. Our .deb and our .rpm
// both put it at kPackagedPath, so the path alone cannot tell them apart:
// rpm is asked whether it owns the file, and anything rpm does not own keeps
// the original .deb rule (that path on a system with dpkg). Computed once;
// Enabled() asks first, on the main thread, before any download starts.
[[nodiscard]] PackageKind InstalledPackageKind() {
	static const auto result = [] {
		if (!Platform::IsLinux()
			|| RunningExecutable() != QString::fromLatin1(kPackagedPath)) {
			return PackageKind::None;
		}
		const auto rpm = QStandardPaths::findExecutable(u"rpm"_q);
		if (!rpm.isEmpty()) {
			auto query = QProcess();
			query.setStandardOutputFile(QProcess::nullDevice());
			query.setStandardErrorFile(QProcess::nullDevice());
			query.start(rpm, {
				u"-qf"_q,
				u"--quiet"_q,
				QString::fromLatin1(kPackagedPath),
			});
			if (query.waitForFinished(5000)
				&& query.exitStatus() == QProcess::NormalExit
				&& query.exitCode() == 0) {
				return PackageKind::Rpm;
			}
		}
		return QStandardPaths::findExecutable(u"dpkg"_q).isEmpty()
			? PackageKind::None
			: PackageKind::Deb;
	}();
	return result;
}

[[nodiscard]] QString BackupPath() {
	if constexpr (Platform::IsMac()) {
		// Hidden, so a leftover never shows up as one more app in Finder.
		return cExeDir() + '.' + cExeName() + QString::fromLatin1(kBackupSuffix);
	}
	return RunningExecutable() + QString::fromLatin1(kBackupSuffix);
}

bool RemovePath(const QString &path) {
	const auto info = QFileInfo(path);
	if (info.isDir() && !info.isSymLink()) {
		return QDir(path).removeRecursively();
	} else if (!info.exists() && !info.isSymLink()) {
		return true;
	}
	return QFile::remove(path);
}

#ifdef Q_OS_MAC
[[nodiscard]] QString IncomingBundlePath() {
	return cExeDir() + '.' + cExeName() + u".new"_q;
}

// Plain posix_spawn rather than QProcess: ApplyStaged() runs after the
// application object is gone, where QProcess has no event dispatcher.
[[nodiscard]] bool RunTool(
		const QString &program,
		const QStringList &arguments) {
	auto storage = std::vector<QByteArray>{ QFile::encodeName(program) };
	for (const auto &argument : arguments) {
		storage.push_back(QFile::encodeName(argument));
	}
	auto argv = std::vector<char*>();
	for (auto &value : storage) {
		argv.push_back(value.data());
	}
	argv.push_back(nullptr);
	auto pid = pid_t();
	if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ)) {
		LOG(("Update Error: could not start %1").arg(program));
		return false;
	}
	auto status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			LOG(("Update Error: could not wait for %1").arg(program));
			return false;
		}
	}
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		LOG(("Update Error: %1 %2 failed, status %3"
			).arg(program
			).arg(arguments.join(' ')
			).arg(status));
		return false;
	}
	return true;
}

// Everything this app writes gets com.apple.quarantine (Telegram.plist sets
// LSFileQuarantineEnabled), child processes included. A quarantined ad-hoc
// signed bundle that is not notarized is refused by Gatekeeper on launch, so
// the unpacked update has to lose it before it is started.
void RemoveQuarantine(const QString &path) {
	if (!RunTool(u"/usr/bin/xattr"_q, {
			u"-d"_q,
			u"-r"_q,
			u"com.apple.quarantine"_q,
			path })) {
		LOG(("Update Info: quarantine not removed from '%1'.").arg(path));
	}
}

// Mounts the downloaded dmg, copies the app out of it and checks the copy's
// signature, so a broken image fails now rather than on restart.
[[nodiscard]] bool UnpackMacImage(
		const QString &image,
		const QString &target) {
	const auto mount = QFileInfo(image).absolutePath() + u"/mount"_q;
	if (!QDir().mkpath(mount)) {
		LOG(("Update Error: cant create '%1'").arg(mount));
		return false;
	} else if (!RunTool(u"/usr/bin/hdiutil"_q, {
			u"attach"_q,
			u"-nobrowse"_q,
			u"-noautoopen"_q,
			u"-readonly"_q,
			u"-mountpoint"_q,
			mount,
			image })) {
		return false;
	}
	const auto apps = QDir(mount).entryList(
		{ u"*.app"_q },
		QDir::Dirs | QDir::NoDotAndDotDot);
	const auto copied = !apps.isEmpty()
		&& RunTool(u"/usr/bin/ditto"_q, { mount + '/' + apps.front(), target });
	if (apps.isEmpty()) {
		LOG(("Update Error: no app in '%1'").arg(image));
	}
	if (!RunTool(u"/usr/bin/hdiutil"_q, { u"detach"_q, mount })
		&& !RunTool(u"/usr/bin/hdiutil"_q, {
			u"detach"_q,
			u"-force"_q,
			mount })) {
		LOG(("Update Error: cant detach '%1'").arg(mount));
	}
	QDir().rmdir(mount);
	if (!copied) {
		RemovePath(target);
		return false;
	}
	RemoveQuarantine(target);
	if (!RunTool(u"/usr/bin/codesign"_q, {
			u"--verify"_q,
			u"--deep"_q,
			u"--strict"_q,
			target })) {
		RemovePath(target);
		return false;
	}
	return true;
}

// The bundle can't be renamed across volumes, so the update is first copied
// next to it unless a plain rename already gets it there.
[[nodiscard]] bool SwapMacBundle(
		const QString &source,
		const QString &target,
		const QString &backup) {
	const auto incoming = IncomingBundlePath();
	RemovePath(incoming);
	if (!QDir().rename(source, incoming)) {
		if (!RunTool(u"/usr/bin/ditto"_q, { source, incoming })) {
			LOG(("Update Error: cant copy update to '%1'").arg(incoming));
			RemovePath(incoming);
			return false;
		}
		RemoveQuarantine(incoming);
	}
	if (!QDir().rename(target, backup)) {
		LOG(("Update Error: cant move '%1' aside").arg(target));
		RemovePath(incoming);
		return false;
	} else if (!QDir().rename(incoming, target)) {
		LOG(("Update Error: cant install '%1', rolling back").arg(target));
		QDir().rename(backup, target);
		RemovePath(incoming);
		return false;
	}
	return true;
}
#endif // Q_OS_MAC

void ShowBox(object_ptr<Ui::BoxContent> box) {
	auto &app = Core::App();
	const auto window = app.activeWindow()
		? app.activeWindow()
		: app.activePrimaryWindow();
	if (window) {
		window->show(std::move(box));
	}
}

void ShowManualInstall(const QString &staged) {
	const auto folder = QDir::toNativeSeparators(cExeDir());
	if constexpr (Platform::IsMac()) {
		// Finder mounts it and shows the app next to an Applications link.
		File::Launch(staged);
		ShowBox(Ui::MakeInformBox({
			.text = tr::lng_owpengram_update_manual_mac(
				tr::now,
				lt_path,
				folder),
			.title = tr::lng_update_telegram(),
		}));
		return;
	}
	ShowBox(Ui::MakeConfirmBox({
		.text = tr::lng_owpengram_update_manual(
			tr::now,
			lt_path,
			folder,
			lt_file,
			QDir::toNativeSeparators(staged)),
		.confirmed = [](Fn<void()> close) {
			File::OpenUrl(QString::fromLatin1(kReleasePageUrl));
			close();
		},
		.confirmText = tr::lng_owpengram_update_download_page(),
		.cancelText = tr::lng_close(),
		.title = tr::lng_update_telegram(),
	}));
}

// The marker is written last and read first, so a half-finished staging never
// looks ready: build number, then the file name it belongs to.
[[nodiscard]] std::optional<QString> ReadMarker(int *build) {
	auto file = QFile(MarkerPath());
	if (!file.open(QIODevice::ReadOnly)) {
		return std::nullopt;
	}
	const auto lines = QString::fromUtf8(
		file.read(4096)).split('\n', Qt::SkipEmptyParts);
	if (lines.size() < 2) {
		return std::nullopt;
	}
	auto ok = false;
	const auto number = lines[0].trimmed().toInt(&ok);
	if (!ok || number <= 0) {
		return std::nullopt;
	}
	const auto name = lines[1].trimmed();
	if (name.isEmpty() || name.contains('/') || name.contains('\\')) {
		return std::nullopt;
	}
	if (build) {
		*build = number;
	}
	return name;
}

} // namespace

int RunningBuild() {
	// Already the release code: CMake turns "10.1" into 10001.
	return int(OWPENGRAM_BUILD);
}

int BuildCode(int major, int minor) {
	return major * 1000 + minor;
}

QString BuildLabel(int code) {
	const auto major = code / 1000;
	const auto minor = code % 1000;
	return minor
		? u"%1.%2"_q.arg(major).arg(minor)
		: QString::number(major);
}

QString FeedUrl() {
	const auto custom = qEnvironmentVariable("OWPENGRAM_UPDATE_URL");
	return custom.isEmpty()
		? QString::fromLatin1(kDefaultFeedUrl)
		: custom;
}

bool UsingTestFeed() {
	return !qEnvironmentVariableIsEmpty("OWPENGRAM_UPDATE_URL");
}

QString WantedAssetName() {
	if constexpr (Platform::IsWindows()) {
		return u"OwpenGram.exe"_q;
	} else if constexpr (Platform::IsMac()) {
		return u"OwpenGram-macos.dmg"_q;
	} else if constexpr (Platform::IsLinux()) {
		// A .deb install fetches the package, not the portable binary: it
		// cannot replace itself, but pkexec + apt can install a .deb.
		// owpg: the same for an .rpm install, through pkexec + dnf.
		switch (InstalledPackageKind()) {
		case PackageKind::Deb: return u"OwpenGram.deb"_q;
		case PackageKind::Rpm: return u"OwpenGram.rpm"_q;
		case PackageKind::None: break;
		}
		return u"OwpenGram"_q;
	} else {
		return QString();
	}
}

bool InstalledByPackage() {
	if constexpr (!Platform::IsLinux()) {
		return false;
	}
	// A .deb (owpg: or an .rpm) puts the binary in /usr/bin and the package
	// manager owns it from then on; replacing it behind the package
	// manager's back leaves its database describing a file that is no
	// longer there. Only that exact path: a package installed for a binary
	// somewhere else would never replace it.
	return InstalledPackageKind() != PackageKind::None;
}

bool Enabled() {
	if (WantedAssetName().isEmpty()) {
		return false;
	} else if (RunningBuild() <= 0 && !UsingTestFeed()) {
		// Without a release number there is nothing to compare a tag
		// against. A test feed may still drive the flow end to end.
		return false;
	}
	// A package install still checks and still downloads -- it just cannot
	// replace itself, which is what CanReplaceBinary() is for.
	return true;
}

bool CanReplaceBinary() {
	if constexpr (Platform::IsWindows()) {
		return true;
	} else if constexpr (Platform::IsMac()) {
		// Renaming the bundle needs only its folder. A read-only image and
		// an App Translocation mount are never writable, and Applications
		// is not for a standard (non-admin) user.
		const auto bundle = RunningExecutable();
		return !bundle.startsWith(u"/Volumes/"_q)
			&& !bundle.contains(u"/AppTranslocation/"_q)
			&& QFileInfo(cExeDir()).isWritable();
	}
	return !InstalledByPackage()
		&& QFileInfo(cExeDir()).isWritable()
		&& QFileInfo(RunningExecutable()).isWritable();
}

std::optional<Release> ParseFeed(const QByteArray &json, QString *error) {
	const auto fail = [&](const QString &text) {
		if (error) {
			*error = text;
		}
		return std::optional<Release>();
	};
	if (json.size() > kMaxFeedSize) {
		return fail(u"feed too large: %1"_q.arg(json.size()));
	}
	auto parseError = QJsonParseError();
	const auto document = QJsonDocument::fromJson(json, &parseError);
	if (parseError.error != QJsonParseError::NoError) {
		return fail(u"bad json: %1"_q.arg(parseError.errorString()));
	} else if (!document.isObject()) {
		return fail(u"feed is not an object"_q);
	}
	const auto root = document.object();
	if (root.value(u"draft"_q).toBool()) {
		return fail(u"release is a draft"_q);
	} else if (root.value(u"prerelease"_q).toBool()) {
		// Only stable releases for now. A channel setting would gate this.
		return fail(u"release is a prerelease"_q);
	}

	const auto tag = root.value(u"tag_name"_q).toString();
	// Tags are O1, O2, ... and minor ones O10.1, O10.2 -- the release number
	// is the whole version story on this side, since AppVersion tracks
	// upstream Telegram instead.
	const auto match = QRegularExpression(
		u"^[Oo](\\d{1,6})(?:\\.(\\d{1,3}))?$"_q).match(tag);
	if (!match.hasMatch()) {
		return fail(u"unexpected tag '%1'"_q.arg(tag));
	}

	auto result = Release();
	result.build = BuildCode(
		match.captured(1).toInt(),
		match.captured(2).isEmpty() ? 0 : match.captured(2).toInt());
	result.tag = tag;
	result.notes = root.value(u"body"_q).toString();

	const auto wanted = WantedAssetName();
	const auto assets = root.value(u"assets"_q).toArray();
	for (const auto &entry : assets) {
		const auto asset = entry.toObject();
		if (asset.value(u"name"_q).toString() != wanted) {
			continue;
		}
		result.assetName = wanted;
		result.assetUrl = asset.value(u"browser_download_url"_q).toString();
		result.assetSize = qint64(asset.value(u"size"_q).toDouble());

		const auto digest = asset.value(u"digest"_q).toString();
		if (digest.startsWith(u"sha256:"_q)) {
			const auto hex = digest.mid(7).toLatin1();
			if (hex.size() == 64) {
				result.sha256 = QByteArray::fromHex(hex);
			}
		}
		break;
	}
	if (result.assetUrl.isEmpty()) {
		return fail(u"no '%1' asset in release %2"_q.arg(wanted, tag));
	} else if (!result.assetUrl.startsWith(u"http://"_q)
		&& !result.assetUrl.startsWith(u"https://"_q)) {
		return fail(u"bad asset url"_q);
	} else if (result.assetSize <= 0) {
		return fail(u"bad asset size"_q);
	}
	return result;
}

void SetPending(Release release) {
	PendingRelease = std::move(release);
}

bool HasPending() {
	return PendingRelease.has_value();
}

void ClearPending() {
	PendingRelease = std::nullopt;
}

bool StagePending(const QString &downloaded) {
	if (!PendingRelease) {
		return false;
	}
	const auto release = *PendingRelease;
	ClearPending();

	auto input = QFile(downloaded);
	if (!input.open(QIODevice::ReadOnly)) {
		LOG(("Update Error: cant read downloaded '%1'").arg(downloaded));
		return false;
	} else if (input.size() != release.assetSize) {
		LOG(("Update Error: size mismatch, got %1 expected %2"
			).arg(input.size()).arg(release.assetSize));
		return false;
	}

	// Streamed rather than read whole: these binaries are a quarter of a
	// gigabyte, and this runs on a worker thread on every update.
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	if (!hash.addData(&input)) {
		LOG(("Update Error: cant hash downloaded '%1'").arg(downloaded));
		return false;
	}
	const auto digest = hash.result();
	input.close();

	if (!release.sha256.isEmpty() && digest != release.sha256) {
		LOG(("Update Error: sha256 mismatch for '%1'").arg(release.assetName));
		return false;
	} else if (release.sha256.isEmpty()) {
		// A hand-made test feed may omit it. A published GitHub release
		// never does, so this only ever fires in local testing.
		LOG(("Update Warning: feed carried no digest for '%1'."
			).arg(release.assetName));
	}

	ClearStaged();
	const auto folder = StagedFolder();
	if (!QDir().mkpath(folder)) {
		LOG(("Update Error: cant create '%1'").arg(folder));
		return false;
	}
	const auto target = folder + '/' + release.assetName;
	if (!QFile::rename(downloaded, target)
		&& !QFile::copy(downloaded, target)) {
		LOG(("Update Error: cant move update to '%1'").arg(target));
		return false;
	}
	if (Platform::IsLinux() && !InstalledByPackage()) {
		// Runnable as is when it has to be put in place by hand.
		QFile::setPermissions(target, QFile::permissions(target)
			| QFile::ExeOwner
			| QFile::ExeGroup
			| QFile::ExeOther);
	}

	if (!CanReplaceBinary()) {
		// Installed from HandleReadyButtonClick(), not at the next restart
		// -- no marker written, so HasStaged()/ApplyStaged() (the swap path
		// below) never mistake this folder for their job.
		LOG(("Update Info: staged %1 (build %2) for %3 install."
			).arg(release.assetName
			).arg(release.build
			).arg(InstalledByPackage() ? "package" : "manual"));
		return true;
	}

	auto staged = release.assetName;
#ifdef Q_OS_MAC
	staged = QString::fromLatin1(kMacBundleName);
	if (!UnpackMacImage(target, folder + '/' + staged)) {
		LOG(("Update Error: cant unpack '%1'").arg(release.assetName));
		ClearStaged();
		return false;
	}
	QFile::remove(target);
#endif // Q_OS_MAC

	// Written last: until the marker exists, the folder is not a staged
	// update and a crash mid-copy leaves nothing to apply.
	auto marker = QSaveFile(MarkerPath());
	if (!marker.open(QIODevice::WriteOnly)) {
		LOG(("Update Error: cant write staged marker"));
		ClearStaged();
		return false;
	}
	marker.write(u"%1\n%2\n"_q.arg(release.build).arg(staged).toUtf8());
	if (!marker.commit()) {
		LOG(("Update Error: cant commit staged marker"));
		ClearStaged();
		return false;
	}
	LOG(("Update Info: staged %1 (build %2) for install."
		).arg(staged).arg(release.build));
	return true;
}

bool HasStaged() {
	auto build = 0;
	const auto name = ReadMarker(&build);
	if (!name) {
		return false;
	} else if (build <= RunningBuild() && !UsingTestFeed()) {
		// Left over from an update that already went in, or from a
		// downgrade attempt. Either way it must not be applied again.
		ClearStaged();
		return false;
	}
	return QFile::exists(StagedFolder() + '/' + *name);
}

bool ApplyStaged() {
	auto build = 0;
	const auto name = ReadMarker(&build);
	if (!name) {
		return false;
	}
	const auto source = StagedFolder() + '/' + *name;
	const auto target = RunningExecutable();
	const auto backup = BackupPath();
	if (!QFile::exists(source)) {
		ClearStaged();
		return false;
	}

#ifdef Q_OS_MAC
	RemovePath(backup);
	const auto installed = SwapMacBundle(source, target, backup);
	ClearStaged();
	if (installed) {
		LOG(("Update Info: installed build %1 over '%2'."
			).arg(build).arg(target));
	}
	return installed;
#else // Q_OS_MAC
	QFile::remove(backup);
	if (!QFile::rename(target, backup)) {
#ifdef Q_OS_WIN
		LOG(("Update Info: cant move '%1' aside, asking for elevation."
			).arg(target));
		if (SwapElevated(source, target, backup)) {
			ClearStaged();
			LOG(("Update Info: installed build %1 over '%2' elevated."
				).arg(build).arg(target));
			return true;
		}
#endif // Q_OS_WIN
		// Drop the staged update: every launch applies a staged one before
		// starting, so keeping it would quit the app on every start. The
		// next check fetches it again and offers it once more.
		LOG(("Update Error: cant move '%1' aside").arg(target));
		ClearStaged();
		return false;
	}
	if (!QFile::rename(source, target) && !QFile::copy(source, target)) {
		LOG(("Update Error: cant install '%1', rolling back").arg(target));
		QFile::rename(backup, target);
		ClearStaged();
		return false;
	}
	if constexpr (!Platform::IsWindows()) {
		QFile::setPermissions(target, QFile::permissions(target)
			| QFile::ExeOwner
			| QFile::ExeGroup
			| QFile::ExeOther);
	}
	ClearStaged();
	LOG(("Update Info: installed build %1 over '%2'."
		).arg(build).arg(target));
	return true;
#endif // Q_OS_MAC
}

void ClearStaged() {
	auto folder = QDir(StagedFolder());
	if (folder.exists()) {
		folder.removeRecursively();
	}
}

void CleanupAfterUpdate() {
	if (cExeName().isEmpty()) {
		return;
	}
#ifdef Q_OS_MAC
	RemovePath(IncomingBundlePath());
#endif // Q_OS_MAC
	const auto backup = BackupPath();
	if (QFileInfo::exists(backup) && !RemovePath(backup)) {
		// Windows can still hold a lock on the image the previous process
		// ran from; the next launch clears it.
		LOG(("Update Info: leftover '%1' still in use.").arg(backup));
	}
}

QString StagedDownloadPath() {
	if (CanReplaceBinary()) {
		return QString();
	}
	const auto path = StagedFolder() + '/' + WantedAssetName();
	return QFile::exists(path) ? path : QString();
}

void InstallStagedPackage(InstallDoneCallback done) {
	if (!done) {
		return;
	}
	const auto path = InstalledByPackage()
		? StagedDownloadPath()
		: QString();
	if (path.isEmpty()) {
		done(false, u"No update is staged."_q);
		return;
	}

	const auto pkexec = QStandardPaths::findExecutable(u"pkexec"_q);
	if (pkexec.isEmpty()) {
		done(false, u"pkexec was not found."_q);
		return;
	}

	// apt resolves and installs the .deb's own dependencies from a local
	// file path; dpkg alone does not, and would leave a half-configured
	// package behind if one is missing. Same command our README already
	// tells a .deb user to run themselves. --reinstall because a package
	// whose version string did not change would otherwise be skipped as
	// "already the newest version", and the app would restart unchanged.
	const auto aptGet = QStandardPaths::findExecutable(u"apt-get"_q);
	const auto dpkg = QStandardPaths::findExecutable(u"dpkg"_q);
	auto args = QStringList();
	if (InstalledPackageKind() == PackageKind::Rpm) {
		// owpg: dnf resolves the .rpm's dependencies from a local path the
		// way apt does for a .deb; plain `rpm -U` is the fallback where dnf
		// is missing. Every release has a newer package version (see
		// package-rpm-linux.sh), so no reinstall flag is needed;
		// --replacepkgs only keeps rpm from failing on a same-version file.
		const auto dnf = QStandardPaths::findExecutable(u"dnf"_q);
		const auto rpm = QStandardPaths::findExecutable(u"rpm"_q);
		if (!dnf.isEmpty()) {
			args = QStringList{ dnf, u"install"_q, u"-y"_q, path };
		} else if (!rpm.isEmpty()) {
			args = QStringList{ rpm, u"-U"_q, u"--replacepkgs"_q, path };
		} else {
			done(false, u"Neither dnf nor rpm was found."_q);
			return;
		}
	} else if (!aptGet.isEmpty()) {
		args = QStringList{
			aptGet,
			u"install"_q,
			u"-y"_q,
			u"--reinstall"_q,
			path,
		};
	} else if (!dpkg.isEmpty()) {
		args = QStringList{ dpkg, u"-i"_q, path };
	} else {
		done(false, u"Neither apt-get nor dpkg was found."_q);
		return;
	}

	const auto process = new QProcess();
	// A shared "already reported" flag: Crashed fires both errorOccurred()
	// and finished(), FailedToStart fires only errorOccurred(). Either path
	// must call `done` exactly once.
	const auto reported = std::make_shared<bool>(false);
	const auto report = [=](bool ok, QString error) {
		if (*reported) {
			return;
		}
		*reported = true;
		if (ok) {
			QFile::remove(path);
		}
		process->deleteLater();
		done(ok, error);
	};

	process->setProgram(pkexec);
	process->setArguments(args);
	QObject::connect(process, &QProcess::errorOccurred, [=](
			QProcess::ProcessError error) {
		if (error == QProcess::FailedToStart) {
			report(false, u"Could not start pkexec."_q);
		}
	});
	QObject::connect(process, qOverload<int, QProcess::ExitStatus>(
			&QProcess::finished), [=](int code, QProcess::ExitStatus status) {
		const auto ok = (status == QProcess::NormalExit) && (code == 0);
		auto error = ok
			? QString()
			: QString::fromUtf8(process->readAllStandardError()).trimmed();
		if (!ok && error.isEmpty()) {
			// The most common case by far: the user closed the polkit
			// prompt, or declined it. pkexec exits non-zero with nothing on
			// stderr for that, so this is the only signal available.
			error = u"Cancelled, or not authorized."_q;
		}
		report(ok, error);
	});
	LOG(("Update Info: installing %1 via pkexec.").arg(path));
	process->start();
}

void HandleReadyButtonClick() {
	if (CanReplaceBinary()) {
		// Unchanged from upstream: queue a restart-time swap of this
		// executable -- see ApplyStaged() and the launcher.cpp hook.
		if (!Core::UpdaterDisabled()) {
			Core::checkReadyUpdate();
		}
		Core::Restart();
		return;
	}

	const auto staged = StagedDownloadPath();
	if (staged.isEmpty()) {
		return;
	} else if (!InstalledByPackage()) {
		ShowManualInstall(staged);
		return;
	}

	// A package install is applied live, not at the next restart: dpkg/apt
	// replace the binary on disk directly while this process keeps running,
	// the same way running `sudo apt install ./file.deb` in a terminal would
	// while OwpenGram sat open behind it.
	InstallStagedPackage([=](bool success, QString error) {
		if (!success) {
			LOG(("Update Error: package install failed: %1").arg(error));
			ShowBox(Ui::MakeConfirmBox({
				.text = tr::lng_owpengram_update_package_failed(
					tr::now,
					lt_error,
					error,
					lt_command,
					((InstalledPackageKind() == PackageKind::Rpm)
						? u"sudo dnf install "_q // owpg: .rpm install
						: u"sudo apt install "_q) + staged),
				.confirmed = [](Fn<void()> close) {
					File::OpenUrl(QString::fromLatin1(kReleasePageUrl));
					close();
				},
				.confirmText = tr::lng_owpengram_update_download_page(),
				.cancelText = tr::lng_close(),
				.title = tr::lng_update_telegram(),
			}));
			return;
		}
		// The checker still reports State::Ready from the download that
		// finished earlier; reset it so Restart() below takes its plain
		// "just relaunch" path instead of trying to apply a binary-replace
		// job that was never staged for a package install.
		Core::UpdateChecker().stop();
		Core::Restart();
	});
}

} // namespace Owpengram::Updater
