#include "Installer.h"

#include "Autostart.h"
#include "PathRegistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>

#include <cstdio>
#include <unistd.h>

namespace Installer {

namespace {

using K = PathRegistry::Kind;
using Outcome = FileResult::Outcome;

QByteArray resource(const QString &name)
{
    QFile f(QStringLiteral(":/install/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &body)
{
    if (body.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(body) == body.size() && f.commit();
}

// Copy into a temporary file next to the target, then rename(2) over it: the
// old binary (possibly running) keeps its inode, and the target is never seen
// half-written.
bool copyBinary(const QString &from, const QString &to)
{
    const QString dir = QFileInfo(to).absolutePath();
    if (!QDir().mkpath(dir))
        return false;
    QFile src(from);
    if (!src.open(QIODevice::ReadOnly))
        return false;
    QTemporaryFile tmp(dir + QStringLiteral("/.uykusuz-install-XXXXXX"));
    if (!tmp.open())
        return false;
    while (!src.atEnd()) {
        const QByteArray chunk = src.read(1 << 20);
        if (chunk.isEmpty() || tmp.write(chunk) != chunk.size())
            return false;
    }
    if (!tmp.flush() || ::fsync(tmp.handle()) != 0)
        return false;
    if (!tmp.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                            | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                            | QFileDevice::ReadOther | QFileDevice::ExeOther))
        return false;
    if (::rename(QFile::encodeName(tmp.fileName()).constData(),
                 QFile::encodeName(to).constData()) != 0)
        return false;          // tmp is removed by its destructor
    tmp.setAutoRemove(false);  // it is the target now
    return true;
}

void runQuietly(const QString &tool, const QStringList &args)
{
    const QString exe = QStandardPaths::findExecutable(tool);
    if (exe.isEmpty())
        return;
    QProcess p;
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(exe, args);
    if (!p.waitForFinished(15000))
        p.kill();
}

}  // namespace

bool Report::ok() const
{
    for (const FileResult &f : files)
        if (f.outcome == Outcome::Failed)
            return false;
    return !files.isEmpty();
}

QByteArray desktopEntry(const QByteArray &templ, const QString &binPath)
{
    // Exec takes the Desktop Entry quoting (shared with autostart);
    // TryExec is a plain path.
    const QByteArray exec = Autostart::quotedExec(binPath).toUtf8();
    QList<QByteArray> lines = templ.split('\n');
    for (QByteArray &l : lines) {
        if (l == "Exec=uykusuz")
            l = "Exec=" + exec;
        else if (l.startsWith("Exec=uykusuz "))
            l = "Exec=" + exec + l.mid(12);
        else if (l == "TryExec=uykusuz")
            l = "TryExec=" + binPath.toUtf8();
    }
    return lines.join('\n');
}

Report install(const QString &selfPath)
{
    Report r;
    const QString bin = PathRegistry::path(K::Binary);

    const QString selfCanonical = QFileInfo(selfPath).canonicalFilePath();
    if (!selfCanonical.isEmpty() && selfCanonical == QFileInfo(bin).canonicalFilePath())
        r.files.append({ bin, Outcome::AlreadyInstalled });
    else
        r.files.append({ bin, copyBinary(selfPath, bin) ? Outcome::Written : Outcome::Failed });

    const QList<QPair<K, QByteArray>> payload = {
        { K::Desktop, desktopEntry(resource(QStringLiteral("uykusuz.desktop")), bin) },
        { K::Icon, resource(QStringLiteral("uykusuz.svg")) },
        { K::Metainfo, resource(QStringLiteral("net.kaktusdev.uykusuz.metainfo.xml")) },
        { K::ManPage, resource(QStringLiteral("uykusuz.1")) },
        { K::BashCompletion, resource(QStringLiteral("uykusuz.bash-completion")) },
        { K::ZshCompletion, resource(QStringLiteral("_uykusuz")) },
        { K::KunyeRecord, resource(QStringLiteral("kunye.toml")) },
    };
    for (const auto &item : payload) {
        const QString path = PathRegistry::path(item.first);
        r.files.append({ path, writeFile(path, item.second) ? Outcome::Written : Outcome::Failed });
    }

    refreshDesktopCaches();
    return r;
}

void refreshDesktopCaches()
{
    // Only caches that already exist are refreshed: creating a new
    // mimeinfo.cache or icon-theme.cache would leave an untracked file behind,
    // and a stale icon cache hides icons other programs install later.
    const QString apps = QFileInfo(PathRegistry::path(K::Desktop)).absolutePath();
    if (QFile::exists(apps + QStringLiteral("/mimeinfo.cache")))
        runQuietly(QStringLiteral("update-desktop-database"), { apps });
    // .../icons/hicolor/scalable/apps/uykusuz.svg -> .../icons/hicolor
    const QString hicolor = QFileInfo(PathRegistry::path(K::Icon)).absoluteDir().absolutePath()
                            + QStringLiteral("/../..");
    if (QFile::exists(hicolor + QStringLiteral("/icon-theme.cache")))
        runQuietly(QStringLiteral("gtk-update-icon-cache"),
                   { QStringLiteral("-f"), QStringLiteral("-t"), QDir::cleanPath(hicolor) });
    runQuietly(QStringLiteral("kbuildsycoca6"), {});
}

}  // namespace Installer
