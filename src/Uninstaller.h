// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PathRegistry.h"

#include <QList>
#include <QString>
#include <QStringList>

// `uykusuz uninstall` and Settings → Uninstall…: removes exactly the
// PathRegistry entries, then walks the registry again and reports what is
// left. Files and symlinks are unlinked (a link is removed, never its
// target); folders are removed only when empty, so nothing that is not ours
// is ever deleted. The vendor folders go only when empty.
namespace Uninstaller {

struct Options {
    bool removeData = true;        // config.toml and state.toml with their folders
    bool dryRun = false;
    // Called from the running GUI itself: its socket disappears when it quits.
    bool fromRunningGui = false;
};

enum class Action { Remove, Keep, Absent };

struct PlanItem {
    PathRegistry::Entry entry;
    Action action;
};

struct Leftover {
    QString path;
    enum class Reason { StillExists, NotEmpty, InstanceRunning } reason;
};

struct Report {
    QStringList removed;
    QStringList kept;
    QList<Leftover> leftovers;
    bool ok() const { return leftovers.isEmpty(); }
};

// What run() would do with every entry, in removal order.
QList<PlanItem> plan(const Options &options);

// Removes, verifies and reports. With dryRun nothing is touched and the
// report is empty.
Report run(const Options &options);

// "path (reason)", translated, for the CLI and the GUI.
QString describe(const Leftover &leftover);

// Existing user-data folders and their total size, for the data question.
QStringList existingDataDirs();
qint64 dataSize();

}  // namespace Uninstaller
