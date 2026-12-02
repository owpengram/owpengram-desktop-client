## Build instructions for macOS

### OwpenGram: one command

From the repo root on a Mac with Xcode and Homebrew installed (see "Clone
source code and prepare libraries" below for the brew packages), with your
`api_credentials.local.sh` in place:

    OWPENGRAM_BUILD=10.1 ./build-mac.sh --release

The command does everything: it builds the libraries into `../Libraries`, configures, compiles a universal
(arm64 + x86_64) app, and packages `out/package/OwpenGram-macos.dmg`, `.zip`
and `SHA256SUMS.txt` (stripped, ad-hoc signed, not notarized). While it runs,
a live progress page is served on `http://<this-mac>:8090` (`--no-monitor` to
skip); the full log is `logs/build-mac.log`. See `scripts/build-mac.sh --help`
for `--debug`, `--skip-prepare` and `--no-package`. A release build refuses to
use Telegram's public test credentials.

The manual steps below are upstream's and still work.

### Prepare folder

Choose a folder for the future build, for example **/Users/user/TBuild**. It will be named ***BuildPath*** in the rest of this document. All commands will be launched from Terminal.

**Note about disk space:** The full build process will require approximately **55 GB** of free space. This includes:
- **~35 GB** for libraries (when building for both x64 and arm64 architectures)
- **~20 GB** for the compiled Telegram app (in the `out` folder)

### Obtain your API credentials

You will require **api_id** and **api_hash** to access the Telegram API servers. To learn how to obtain them [click here][api_credentials].

### Clone source code and prepare libraries

Go to ***BuildPath*** and run

    /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
    brew install git automake libtool cmake wget pkg-config gnu-tar ninja nasm meson

    sudo xcode-select -s /Applications/Xcode.app/Contents/Developer

    git clone --recursive https://github.com/telegramdesktop/tdesktop.git
    ./tdesktop/Telegram/build/prepare/mac.sh

### Building the project

Go to ***BuildPath*/tdesktop/Telegram** and run (using [your **api_id** and **api_hash**](#obtain-your-api-credentials))

    ./configure.sh -D TDESKTOP_API_ID=YOUR_API_ID -D TDESKTOP_API_HASH=YOUR_API_HASH

Then launch Xcode, open ***BuildPath*/tdesktop/out/Telegram.xcodeproj** and build for Debug / Release.

[api_credentials]: api_credentials.md
