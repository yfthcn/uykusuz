# Development

C++23, Qt 6 Widgets, systemd-logind, UPower and freedesktop D-Bus services.

## Build and test

Needs a C++23 compiler, CMake 4.2 and Qt 6.10 or newer. On Ubuntu or Kubuntu
26.04:

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure -j4
python3 tools/check_lang.py
```

| Test | What it covers |
|---|---|
| `uykusuz_tests` | Unit tests; no real D-Bus service is needed |
| `uykusuz_bus_tests` | The real window and command line on a private bus with fake services; skipped without `dbus-daemon` |
| `cli_contract` | Exit codes and the life of a wrapped command; skipped without logind |
| `install_roundtrip` | Install, list and uninstall in a temporary home folder |

The tests never use your own home folder and never suspend or power off the
computer.

## Release package

```bash
tools/build-appimage.sh
```

It needs Docker and builds in the container of `tools/Dockerfile`: Ubuntu 26.04,
GCC 16.2, CMake 4.5.2 and Qt 6.12.1 with its published security patches. The first
run compiles GCC and Qt, which takes more than an hour; later runs use the cache.
A compiler warning or a failed or skipped test stops it. The result is checked in
a plain Ubuntu 26.04 container and on your machine, then written to `dist/` with
its `SHA256SUMS`.

Sign the checksums with the key in `docs/allowed_signers`:
`ssh-keygen -Y sign -n file -f <key> dist/SHA256SUMS`.

Before a release, look for new versions and `CVE-*` files in
<https://download.qt.io/official_releases/qt/>.

The version is written only in `kunye.toml`; also update `CHANGELOG.md` and
`resources/net.kaktusdev.uykusuz.metainfo.xml`.

## Translate

English is the base language: `resources/lang/en.json`.

1. Copy it to `resources/lang/<code>.json`, for example `de.json` or `pt_BR.json`.
2. Set `_name` to the language's own name and translate every text.
3. Add the file to `resources/icons.qrc` and the code to `kEmbeddedCodes` in
   `src/Translator.cpp`.
4. Run `python3 tools/check_lang.py` and open a pull request.

Keep the placeholders (`%1`, `%2`), do not add keys, and do not use `<`: the texts
are drawn as rich text.

## Where things are

| Path | Content |
|---|---|
| `src/main.cpp` | Chooses GUI or command line |
| `src/MainWindow.*`, `src/Notifier.*` | Window, tray and notifications |
| `src/InhibitorController.*` | Timer and session state |
| `src/LinuxBackend.*` | logind, ScreenSaver and portal |
| `src/AutoTrigger.*`, `src/BatteryGuard.*` | Rules for listed applications and the battery |
| `src/PathRegistry.*` | The one list of every file the app writes |
| `src/UpdateCheck.*` | Optional version check |
| `resources/`, `packaging/` | Icons, languages, man page, shell completions |

## Pull requests

`main` accepts changes only through a pull request with a passing build. Add a
test for new behaviour, use
[Conventional Commits](https://www.conventionalcommits.org), and start new source
files with the two `SPDX` lines the others have. Contributions are under
GPL-3.0-or-later.
