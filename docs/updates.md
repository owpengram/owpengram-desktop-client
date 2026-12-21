# Updates

OwpenGram updates itself from its own GitHub releases. Upstream's updater is
not used, and must not be: see [Why not upstream's](#why-not-upstreams).

## How it works

1. The client reads the release feed — by default
   `https://api.github.com/repos/owpengram/owpengram-desktop-client/releases/latest`.
2. It parses the tag (`O7` → build `7`, minor tags too: `O10.1` → `10.1`, compared as the code `10001` = 10 × 1000 + 1) and compares it with the
   `OWPENGRAM_BUILD` it was compiled with.
3. If the release is newer, it downloads the asset for this platform:
   `OwpenGram.exe` on Windows, `OwpenGram-macos.dmg` on macOS, the bare
   `OwpenGram` binary on Linux (`OwpenGram.deb` for a .deb install,
   `OwpenGram.rpm` for an .rpm install).
4. It checks the size and the SHA-256 that GitHub publishes for the asset,
   then stages the file in `<working dir>/owpengram-update/`. On macOS the
   dmg is mounted (`hdiutil attach -nobrowse`), the app is copied out with
   `ditto`, the quarantine attribute is removed and the copy's signature is
   checked (`codesign --verify --deep --strict`); only the unpacked
   `OwpenGram.app` stays staged.
5. The usual "Update OwpenGram" button appears in Advanced settings, at the
   bottom of the chats list and on the login screen. On restart the app
   renames its own executable aside and moves the staged one into place,
   then relaunches. The leftover `.old` file is removed on a later launch.
   On macOS the same is done with the whole bundle: `OwpenGram.app` becomes
   the hidden `.OwpenGram.app.old` next to it, the new bundle takes its
   place, and `Contents/Frameworks/Updater` (upstream's, run with
   `-noupdate`) waits for the old process to exit and starts the new one.

No archive format of our own, no repacking: the file on the release *is* the
file that ends up installed (on macOS, the app inside it).

Everything the user sees — the progress bar, the button, the check on startup
— is upstream's UI, driven through the usual `Core::UpdateChecker` signals.
Only the transport and the apply step are ours.

## Building an updatable client

`OWPENGRAM_BUILD` must carry the number of the release the build ships under:

```bash
cmake -S . -B out -DOWPENGRAM_BUILD=8    # for tag O8 (or 10.1 for tag O10.1)
```

Both build scripts read it from the environment, so a release build is:

```powershell
$env:OWPENGRAM_BUILD = "8"; .uild-windows.bat
```

```bash
OWPENGRAM_BUILD=8 ./scripts/build-linux.sh --docker
```

It defaults to `0`, which keeps self-update off — the right thing for a local
developer build. `AppVersion` cannot be used for this: it tracks the upstream
Telegram version (7.2.2) and has nothing to do with our release numbering.

## Testing an update locally

Nothing needs to be published. `OWPENGRAM_UPDATE_URL` replaces the feed, and
`scripts/fake-update-feed.py` serves one around any binary:

```bash
python scripts/fake-update-feed.py out/Release/OwpenGram.exe --build 99
```

It prints the SHA-256 it computed and the URL to point the client at:

```powershell
# Windows
$env:OWPENGRAM_UPDATE_URL = "http://127.0.0.1:8099/latest.json"
.\OwpenGram.exe
```

```bash
# Linux
OWPENGRAM_UPDATE_URL=http://127.0.0.1:8099/latest.json ./OwpenGram

# macOS: the asset is the dmg
python3 scripts/fake-update-feed.py out/package/OwpenGram-macos.dmg --build 99
OWPENGRAM_UPDATE_URL=http://127.0.0.1:8099/latest.json \
    /path/to/OwpenGram.app/Contents/MacOS/OwpenGram -workdir /tmp/owpg-test/
```

Use a separate `-workdir` when an installed OwpenGram shares the machine: the
staged update lives in the working directory, and an installed copy using
the same one would apply it to itself on its next start.

Then Settings → Advanced → Check for updates. The client will report the
update, download it from the local server, stage it, and offer the restart.

What to watch in the log (`log.txt`):

```
Update Info: O99 available (running build 0), fetching OwpenGram.exe.
Update Info: staged OwpenGram.exe (build 99) for install.
Update Info: installed build 99 over '...\OwpenGram.exe'.
```

A build with `OWPENGRAM_BUILD=0` still updates while a test feed is set, so a
normal developer build is enough to exercise the whole path.

To test the failure branch, corrupt the served file after the feed has been
generated: the digest check rejects it and the update is not staged.

## Installs that cannot replace themselves

- **The Debian package.** `/usr/bin/OwpenGram` belongs to dpkg; replacing it
  behind the package manager leaves its database describing a file that is no
  longer there. Detected by that exact path (with dpkg present), the client
  downloads `OwpenGram.deb` instead, and the button runs
  `pkexec apt-get install -y --reinstall <file>` through the desktop's polkit
  agent, then restarts. When pkexec is missing, there is no polkit agent, or
  the prompt is declined, a box shows the error, the `sudo apt install`
  command for the downloaded file and a link to the download page.
  The package version is `<upstream>+o<release>` (`7.5.2+o11.1`, from
  `OWPENGRAM_BUILD=11.1 ./package-deb-linux.sh`), so every release is a newer
  package than the last.
- **The Fedora / RHEL package.** Same path, `/usr/bin/OwpenGram`, but owned by
  rpm: when `rpm -qf --quiet /usr/bin/OwpenGram` succeeds, the client
  downloads `OwpenGram.rpm` and the button runs `pkexec dnf install -y <file>`
  (`pkexec rpm -U --replacepkgs <file>` where dnf is missing; Fedora 45's rpm
  refuses our unsigned package there, so that case ends in the box), with the same
  error box, showing `sudo dnf install <file>`. A binary at that path that rpm
  does not own keeps the .deb rule above. The package version is the same
  `<upstream>+o<release>` string (`OWPENGRAM_BUILD=11.1
  ./package-rpm-linux.sh --docker` -> `7.5.2+o11.1-1`): RPM compares `+` as a
  separator, so `7.5.2+o11.1` is newer than `7.5.2+o11` and than a dev
  package's bare `7.5.2`. dnf installs a newer local package as an upgrade; a
  same-version file is "already installed" and the app just restarts.
- **Any other read-only install** (Linux: a binary in a folder this user
  cannot write; macOS: `/Applications` for a standard user, a translocated
  app, or one started from the dmg itself). The update is downloaded and
  verified as usual; the button then explains it can't install there. On
  macOS it opens the downloaded dmg in Finder to drag the app over by hand
  (that copy is quarantined like any download, so its first start asks once,
  as a fresh install does). On Linux it shows where the new binary is and
  links to the download page.
- **Flatpak and Snap.** Handled by upstream's own portal path.

Where installs land by default:

| Install | Location | Update |
|---|---|---|
| Windows `OwpenGram.exe` | anywhere; `Program Files` elevates once (UAC) | self-replace |
| Windows `OwpenGram-setup-x64.exe` | `%LOCALAPPDATA%\Programs\OwpenGram` (per user, no UAC) | self-replace (downloads `OwpenGram.exe`, like the portable one) |
| Linux portable `OwpenGram` | wherever the user put it | self-replace if the folder is writable |
| Linux `OwpenGram-linux-x64.tar.gz` | `install-linux.sh` puts it in `~/.local/bin` | self-replace |
| Linux `OwpenGram.deb` | `/usr/bin/OwpenGram` | pkexec + apt |
| Linux `OwpenGram.rpm` | `/usr/bin/OwpenGram` | pkexec + dnf |
| macOS `OwpenGram-macos.dmg` | dragged to `/Applications` (admin user) or `~/Applications` | bundle swap |

The Windows installer (`scripts/windows-installer/OwpenGram.iss`, Inno Setup)
installs the very same single `OwpenGram.exe`, only per user into a writable
folder, so the updater needs nothing special for it: it downloads
`OwpenGram.exe` and swaps it in place, no UAC. The version shown in *Apps &
features* is the one the installer put there; it does not follow later
self-updates (cosmetic). Running a newer installer over an installed copy
just replaces the exe and keeps `tdata`.

## Why not upstream's

Upstream's updater expects a signed `.tdupdate` archive that unpacks into a
directory tree, plus a companion `Updater` binary sitting next to the app to
perform the swap. An OwpenGram release is a single self-contained executable
and ships no `Updater`, so that path cannot apply anything we publish.

It also must never run here. Its HTTP feed is `https://td.telegram.org` and
its MTP checker reads Telegram's own channels: both serve genuine Telegram
Desktop builds. `AppVersion` in this fork is the upstream version it was
rebased onto, so a current upstream release compares as newer -- and
`_other/updater_win.cpp` renames `Telegram.exe` to whatever the running
executable is called, so the swap would go through. A user would end up
running Telegram Desktop with their multi-server setup gone.

That has never shipped, because the builds were configured with
`DESKTOP_APP_DISABLE_AUTOUPDATE=ON`, which compiles the whole updater out. But
that switch is also what the OwpenGram updater needs turned off: everything
hangs on `UpdaterDisabled()` -- the checker in `sandbox.cpp`, the apply step in
`launcher.cpp`, the update row in Advanced settings. Enabling our updater means
compiling upstream's back in.

So `Updater::start()` in this fork never starts `HttpChecker` or `MtpChecker`.
When the OwpenGram updater is not available for an install, the client checks
nothing at all rather than falling back. That guard is the precondition for
building with the flag off, not a fix for anything that was ever released.

The flag used to live only in the local `out/CMakeCache.txt`, so a fresh
checkout would have configured itself the other way. Both build scripts now
pass it explicitly.

## Integrity

Two things are checked before a download is staged: the size, and the SHA-256
that GitHub publishes for the asset (`"digest": "sha256:..."`). Both arrive
over TLS together with the download URL.

This stops a corrupted or truncated download and a tampering CDN. It does not
stop whoever controls the GitHub account, since they can replace the asset and
its digest together. Closing that gap needs a detached signature made with a
key that never touches CI — a `SHA256SUMS` and `SHA256SUMS.sig` pair next to
the assets, with the public key compiled into the client. The release files
stay ordinary files either way; only two small ones are added. Not implemented
yet.
