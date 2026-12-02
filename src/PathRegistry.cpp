#include "PathRegistry.h"

#include <QDir>
#include <QFile>
#include <QStringList>

#include <sys/stat.h>
#include <unistd.h>

namespace PathRegistry {

namespace {

const QString kVendor = QStringLiteral("kaktusdev");
const QString kApp = QStringLiteral("uykusuz");

// $VAR if it is an absolute path, else $HOME/<fallback> (XDG Base Directory).
QString xdgBase(const char *var, const QString &fallback)
{
    const QString v = qEnvironmentVariable(var);
    if (!v.isEmpty() && QDir::isAbsolutePath(v))
        return QDir::cleanPath(v);
    return QDir::homePath() + QLatin1Char('/') + fallback;
}

QString configBase() { return xdgBase("XDG_CONFIG_HOME", QStringLiteral(".config")); }
QString stateBase() { return xdgBase("XDG_STATE_HOME", QStringLiteral(".local/state")); }
QString dataBase() { return xdgBase("XDG_DATA_HOME", QStringLiteral(".local/share")); }

QString socketFile()
{
    // XDG_RUNTIME_DIR, else the systemd default /run/user/<uid>, each only if
    // absolute and private: a shared folder such as /tmp would let another
    // user own the name first.
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (QDir::isAbsolutePath(runtime) && isPrivateDir(runtime))
        return runtime + QStringLiteral("/uykusuz.sock");
    const QString runUser = QStringLiteral("/run/user/%1").arg(getuid());
    if (isPrivateDir(runUser))
        return runUser + QStringLiteral("/uykusuz.sock");
    return {};
}

}  // namespace

QList<Entry> entries()
{
    const QString data = dataBase();
    const QString config = configBase();
    const QString state = stateBase();
    const QString appConfig = config + QLatin1Char('/') + kVendor + QLatin1Char('/') + kApp + QLatin1Char('/');
    const QString appState = state + QLatin1Char('/') + kVendor + QLatin1Char('/') + kApp + QLatin1Char('/');
    const QString install = QStringLiteral("uykusuz install");
    QList<Entry> out = {
        { Kind::Binary, QDir::homePath() + QStringLiteral("/.local/bin/uykusuz"), install, false },
        { Kind::Desktop, data + QStringLiteral("/applications/uykusuz.desktop"), install, false },
        { Kind::Icon, data + QStringLiteral("/icons/hicolor/scalable/apps/uykusuz.svg"), install, false },
        { Kind::Metainfo, data + QStringLiteral("/metainfo/net.kaktusdev.uykusuz.metainfo.xml"), install, false },
        { Kind::ManPage, data + QStringLiteral("/man/man1/uykusuz.1"), install, false },
        { Kind::BashCompletion, data + QStringLiteral("/bash-completion/completions/uykusuz"), install, false },
        { Kind::ZshCompletion, data + QStringLiteral("/zsh/site-functions/_uykusuz"), install, false },
        { Kind::KunyeRecord, data + QStringLiteral("/kunye/uykusuz.toml"), install, false },
        { Kind::Autostart, config + QStringLiteral("/autostart/uykusuz.desktop"),
          QStringLiteral("Settings: start on login"), false },
        { Kind::ConfigDir, appConfig, QStringLiteral("first settings change"), true },
        { Kind::ConfigFile, appConfig + QStringLiteral("config.toml"),
          QStringLiteral("settings change: language, update check"), false },
        { Kind::StateDir, appState, QStringLiteral("GUI quit"), true },
        { Kind::StateFile, appState + QStringLiteral("state.toml"),
          QStringLiteral("GUI quit: last-used values"), false },
        { Kind::Socket, socketFile(), QStringLiteral("GUI while running"), false },
        { Kind::LegacyConfig, config + QLatin1Char('/') + kVendor + QStringLiteral("/Uykusuz.conf"),
          QStringLiteral("uykusuz 2.0 and older; deleted on start"), false },
    };
    out.removeIf([](const Entry &e) { return e.path.isEmpty(); });   // no socket: IPC off
    return out;
}

QString path(Kind kind)
{
    for (const Entry &e : entries())
        if (e.kind == kind)
            return e.path;
    return {};
}

QString kindName(Kind kind)
{
    switch (kind) {
    case Kind::Binary: return QStringLiteral("binary");
    case Kind::Desktop: return QStringLiteral("desktop");
    case Kind::Icon: return QStringLiteral("icon");
    case Kind::Metainfo: return QStringLiteral("metainfo");
    case Kind::ManPage: return QStringLiteral("man");
    case Kind::BashCompletion: return QStringLiteral("bash-completion");
    case Kind::ZshCompletion: return QStringLiteral("zsh-completion");
    case Kind::KunyeRecord: return QStringLiteral("kunye");
    case Kind::Autostart: return QStringLiteral("autostart");
    case Kind::ConfigDir: return QStringLiteral("config-dir");
    case Kind::ConfigFile: return QStringLiteral("config");
    case Kind::StateDir: return QStringLiteral("state-dir");
    case Kind::StateFile: return QStringLiteral("state");
    case Kind::Socket: return QStringLiteral("socket");
    case Kind::LegacyConfig: return QStringLiteral("legacy");
    }
    return {};
}

QStringList vendorDirs()
{
    return { configBase() + QLatin1Char('/') + kVendor + QLatin1Char('/'),
             stateBase() + QLatin1Char('/') + kVendor + QLatin1Char('/') };
}

bool isPrivateDir(const QString &path)
{
    struct stat st {};
    return !path.isEmpty() && ::lstat(QFile::encodeName(path).constData(), &st) == 0
        && S_ISDIR(st.st_mode) && st.st_uid == getuid() && (st.st_mode & 07777) == 0700;
}

}  // namespace PathRegistry
