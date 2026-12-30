# Changelog

Versions follow [Semantic Versioning](https://semver.org).

## 2.3.1 - 2026-12-30

The first version published as a download.

- `run --end` also works when the wrapped command or the watched process ends,
  after the `--warn` countdown; Ctrl+C cancels it. It was silently ignored.
- `run --for ... --end ... -- COMMAND` no longer suspends or powers off while the
  command is still running.
- A session paused on battery ends when its time is up or its process is gone,
  instead of waiting for the charger.
- `run` refuses more than one of `--pid`, `--name` and a command.
- `uninstall` keeps the settings when it gets no answer.

## 2.3.0 - 2026-12-30

First release in this repository, and the first one under the GNU GPL, version 3
or later.

- Keeps the computer awake indefinitely, for a while, until a set time, while a
  process or command runs, or while a listed application is open.
- Single-file x86_64 AppImage with Qt 6.12.1 and the security patches published
  for it (CVE-2026-124650, CVE-2026-124632, CVE-2026-134946). Needs glibc 2.43 or
  newer, for example Ubuntu 26.04.
- `install`, `uninstall` and `paths` commands: every file the app writes is
  listed and removed again.
