// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// `uykusuz install`: puts this program and its desktop integration into the
// user's home. Every target path comes from PathRegistry; the file contents
// are embedded in the binary (resources/install.qrc.in), so an AppImage can
// install itself without anything else on disk.
namespace Installer {

struct FileResult {
    QString path;
    enum class Outcome { Written, AlreadyInstalled, Failed } outcome;
};

struct Report {
    QList<FileResult> files;
};

// Copies `selfPath` to ~/.local/bin/uykusuz (temp file + rename in the same
// folder, so a running copy is never truncated; skipped when selfPath already
// is that file), writes the .desktop file, icon, metainfo, man page,
// completions and the künye record, then refreshes the desktop caches.
Report install(const QString &selfPath);

// The embedded .desktop template with Exec/TryExec pointing at binPath.
QByteArray desktopEntry(const QByteArray &templ, const QString &binPath);

// Runs update-desktop-database / gtk-update-icon-cache / kbuildsycoca6 when
// installed; failures are ignored. Shared with the uninstaller.
void refreshDesktopCaches();

}  // namespace Installer
