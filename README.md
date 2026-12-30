<p align="center"><img src="resources/uykusuz.svg" width="96" alt="Uykusuz icon"></p>

<h1 align="center">Uykusuz</h1>

<p align="center">Keeps your Linux PC awake, for as long as you say.<br>
Tray app and command line in one file.</p>

<p align="center"><b>English</b> · <a href="README.tr.md">Türkçe</a></p>

<p align="center">
  <img src="docs/images/main-en.png" width="380" alt="Main window: keep awake for a set time">
  <img src="docs/images/settings-en.png" width="380" alt="Settings: battery, applications and language">
</p>

*Uykusuz* is Turkish for "sleepless".

## What it does

- **Keeps the computer awake** indefinitely, for a while, until a set time, or
  until a program or command finishes. The screen can stay on too.
- **Starts by itself** while an application you listed is open.
- **Acts when the time is up:** nothing, suspend, hibernate or power off. By
  default a warning you can cancel comes two minutes before.
- **Watches the battery:** stops or pauses on battery or below a percentage, and
  can continue when you plug in again.
- **Shows what blocks sleep** right now, including other programs.
- **Speaks** English, Turkish and Hungarian.

No telemetry and no account. The only network access is an optional check for new
versions on GitHub; it is off by default and never installs anything.

## Requirements

- 64-bit (x86_64) Linux with systemd and **glibc 2.43 or newer**, for example
  Ubuntu or Kubuntu 26.04. Older systems, such as Ubuntu 24.04 and Debian 12,
  cannot run it.
- `fusermount3` (package `fuse3`), which most desktops already have.

Tested on Kubuntu 26.04 (KDE Plasma, Wayland). On Ubuntu 26.10 only installing,
removing and the command line were tested, without a desktop. Other distributions
that are new enough should work but were not tested.

## Install

Download the `.AppImage` and `SHA256SUMS` from the
[latest release](https://github.com/yfthcn/uykusuz/releases/latest), open a
terminal in that folder and run:

```bash
sha256sum -c SHA256SUMS
chmod +x uykusuz-*-linux-x86_64.AppImage
./uykusuz-*-linux-x86_64.AppImage install
```

Uykusuz is now in your application menu. It installs for your user only and does
not need `sudo`.

**Update:** delete the old `.AppImage` and `SHA256SUMS` from the folder, download
the new ones and run the same three commands.

<details>
<summary>Check the signature (optional)</summary>

Also download `SHA256SUMS.sig`. The second command must print `Good "file"
signature for kaktusdev`.

```bash
curl -fsSLO https://raw.githubusercontent.com/yfthcn/uykusuz/main/docs/allowed_signers
ssh-keygen -Y verify -f allowed_signers -I kaktusdev -n file -s SHA256SUMS.sig < SHA256SUMS
```

</details>

<details>
<summary>Without FUSE</summary>

```bash
TMPDIR="$(mktemp -d)" APPIMAGE_EXTRACT_AND_RUN=1 ./uykusuz-*-linux-x86_64.AppImage install
```

</details>

## Use

Open Uykusuz from the menu, choose how long, and press **Start**. It stays in the
system tray; right-click the icon for quick choices.

In a terminal:

```bash
uykusuz run                          # until Ctrl+C
uykusuz run --for 2h                 # for 2 hours (30 days at most)
uykusuz run --until 08:30            # until 08:30
uykusuz run --for 90m --screen       # keep the screen on too
uykusuz run --for 1h --end suspend   # then suspend
uykusuz run --name rsync             # until rsync finishes
uykusuz run -- ./backup.sh           # while this command runs
uykusuz run --end poweroff -- ./backup.sh   # then power off
uykusuz status                       # what blocks sleep right now
uykusuz toggle                       # start or stop the open app; bind it to a key
```

`uykusuz help` and `man uykusuz` list everything, including exit codes for
scripts.

**Closing the lid** follows your system settings. To stay awake with the lid
closed, run
`systemd-inhibit --what=handle-lid-switch uykusuz run`.

## Uninstall

```bash
uykusuz uninstall               # asks whether to delete your settings too
uykusuz uninstall --dry-run     # only shows what would be deleted
uykusuz uninstall --keep-data   # keeps your settings
```

Or use **Settings → Uninstall…** in the app. `uykusuz paths` lists every file the
app writes.

## Help and contributing

- **Something is broken:** [report a bug](https://github.com/yfthcn/uykusuz/issues/new/choose).
- **Ideas and questions:** [Discussions](https://github.com/yfthcn/uykusuz/discussions).
- **Security problems:** report them privately, see [SECURITY.md](SECURITY.md).
- **Building, testing, translating:** [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence

Copyright © 2026 [kaktusdev](https://kaktusdev.net)

Uykusuz is free software: you can redistribute it and/or modify it under the
terms of the [GNU General Public License](LICENSE) as published by the Free
Software Foundation, either version 3 of the License, or (at your option) any
later version. It comes with **no warranty**.

The AppImage also contains Qt 6 (LGPL-3.0) and other open source libraries. Their
licences, notices and source locations are inside it, in
`usr/share/doc/uykusuz/`; `./uykusuz-*.AppImage --appimage-extract` unpacks them.
