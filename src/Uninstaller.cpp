// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Uninstaller.h"

#include "Installer.h"
#include "Translator.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>

#include <unistd.h>

namespace Uninstaller {

namespace {

using K = PathRegistry::Kind;

// Removal order: desktop integration first, user data after the question,
// the binary last (on Linux a running program may unlink itself).
const QList<K> kOrder = {
    K::Autostart, K::Desktop, K::Icon, K::Metainfo, K::ManPage, K::BashCompletion,
    K::ZshCompletion, K::KunyeRecord, K::Socket,
    K::ConfigFile, K::ConfigDir, K::StateFile, K::StateDir,
    K::Binary,
};

bool isData(K kind)
{
    return kind == K::ConfigDir || kind == K::ConfigFile || kind == K::StateDir
        || kind == K::StateFile;
}

// lstat semantics: a dangling symlink still counts.
bool present(const QString &path)
{
    const QFileInfo fi(path);
    return fi.exists() || fi.isSymLink();
}

bool someoneListens(const QString &socketPath)
{
    QLocalSocket s;
    s.connectToServer(socketPath);
    const bool up = s.waitForConnected(300);
    s.abort();
    return up;
}

}  // namespace

QList<PlanItem> plan(const Options &options)
{
    const QList<PathRegistry::Entry> all = PathRegistry::entries();
    QList<PlanItem> out;
    for (const K kind : kOrder) {
        for (const PathRegistry::Entry &e : all) {
            if (e.kind != kind)
                continue;
            Action a = Action::Remove;
            if (!present(e.path))
                a = Action::Absent;
            else if (isData(kind) && !options.removeData)
                a = Action::Keep;
            else if (kind == K::Socket && options.fromRunningGui)
                a = Action::Keep;
            out.append({ e, a });
        }
    }
    return out;
}

Report run(const Options &options)
{
    Report r;
    if (options.dryRun)
        return r;

    const QList<PlanItem> items = plan(options);
    bool desktopChanged = false;
    for (const PlanItem &item : items) {
        const QString &path = item.entry.path;
        if (item.action == Action::Keep)
            r.kept << path;
        if (item.action != Action::Remove)
            continue;

        if (item.entry.kind == K::Socket) {
            if (someoneListens(path)) {
                r.leftovers.append({ path, Leftover::Reason::InstanceRunning });
                continue;
            }
            // A stale socket is deleted only if it is ours.
            if (QFileInfo(path).ownerId() != getuid())
                continue;   // the verify step reports it
        }

        bool removed = false;
        if (item.entry.isDir) {
            // rmdir only: a folder with anything else in it stays and is reported.
            removed = QDir().rmdir(path);
            if (!removed && present(path)) {
                r.leftovers.append({ path, Leftover::Reason::NotEmpty });
                continue;
            }
        } else {
            removed = QFile::remove(path);   // unlink: a symlink goes, its target stays
        }
        if (removed) {
            r.removed << path;
            desktopChanged = desktopChanged || item.entry.kind == K::Desktop
                             || item.entry.kind == K::Icon;
        }
    }

    // Shared vendor folders go only when nothing else is in them.
    for (const QString &dir : PathRegistry::vendorDirs())
        QDir().rmdir(dir);

    if (desktopChanged)
        Installer::refreshDesktopCaches();

    // Verify: walk the registry again.
    for (const PlanItem &item : plan(options)) {
        if (item.action != Action::Remove)
            continue;
        bool known = false;
        for (const Leftover &l : r.leftovers)
            known = known || l.path == item.entry.path;
        if (!known)
            r.leftovers.append({ item.entry.path, Leftover::Reason::StillExists });
    }
    return r;
}

QString describe(const Leftover &leftover)
{
    const char *key = "uninstall_reason_exists";
    if (leftover.reason == Leftover::Reason::NotEmpty)
        key = "uninstall_reason_not_empty";
    else if (leftover.reason == Leftover::Reason::InstanceRunning)
        key = "uninstall_reason_running";
    return QStringLiteral("%1 (%2)").arg(leftover.path, T(QLatin1String(key)));
}

QStringList existingDataDirs()
{
    QStringList out;
    for (const K kind : { K::ConfigDir, K::StateDir }) {
        const QString path = PathRegistry::path(kind);
        if (QFileInfo(path).isDir())
            out << path;
    }
    return out;
}

qint64 dataSize()
{
    qint64 total = 0;
    for (const QString &dir : existingDataDirs()) {
        QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            total += it.fileInfo().size();
        }
    }
    return total;
}

}  // namespace Uninstaller
