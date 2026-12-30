// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>

// Every file and folder Uykusuz creates outside its own binary, in one list.
// The installer, the uninstaller, `uykusuz paths`, the settings store, the
// autostart entry and the IPC socket all take their paths from here; nothing
// builds a path of its own. kunye.toml [install] lists the same entries
// (a test compares them).
//
// Paths are resolved on every call from HOME and the XDG_*_HOME variables
// (a relative XDG value is ignored, as the XDG spec requires). The socket goes
// into XDG_RUNTIME_DIR, else /run/user/<uid>, each only if absolute and
// private (isPrivateDir). With no usable runtime folder there is no Socket
// entry: IPC is off (path(Socket) is empty).
namespace PathRegistry {

enum class Kind {
    Binary,
    Desktop,
    Icon,
    Metainfo,
    ManPage,
    BashCompletion,
    ZshCompletion,
    KunyeRecord,     // ~/.local/share/kunye/uykusuz.toml (Künye §5, not in [install])
    Autostart,
    ConfigDir,
    ConfigFile,
    StateDir,
    StateFile,
    Socket,
};

struct Entry {
    Kind kind;
    QString path;        // absolute; folders end with '/'
    QString createdBy;   // who writes it, for `uykusuz paths`
    bool isDir = false;
};

QList<Entry> entries();
QString path(Kind kind);
QString kindName(Kind kind);   // stable English name, e.g. "config"

// The vendor folders shared with the author's other apps
// (~/.config/kaktusdev/, ~/.local/state/kaktusdev/): removed only when empty.
QStringList vendorDirs();

// lstat: a real folder (not a symlink) owned by this user with mode 0700.
// Decides whether XDG_RUNTIME_DIR or /run/user/<uid> may hold the socket.
bool isPrivateDir(const QString &path);

}  // namespace PathRegistry
