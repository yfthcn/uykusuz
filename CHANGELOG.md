# Changelog

Versions follow [Semantic Versioning](https://semver.org).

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
