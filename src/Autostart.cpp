// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Autostart.h"
#include "PathRegistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

namespace Autostart {

QString defaultPath()
{
    return PathRegistry::path(PathRegistry::Kind::Autostart);
}

QString quotedExec(const QString &appPath)
{
    QString quoted = appPath;
    // Desktop Entry: çift tırnak içinde bu karakterler ters bölü ile kaçışlanır.
    quoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    quoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    quoted.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    quoted.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    // "%" alan kodu (%f, %U ...) olarak yorumlanmasın.
    quoted.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return QStringLiteral("\"%1\"").arg(quoted);
}

QString execLine(const QString &appPath)
{
    return QStringLiteral("Exec=%1 --hidden").arg(quotedExec(appPath));
}

bool isEnabled(const QString &path)
{
    return QFile::exists(path);
}

bool setEnabled(const QString &path, bool on, const QString &appPath)
{
    if (!on) {
        QFile::remove(path);
        return !QFile::exists(path);
    }

    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir))
        return false;

    // QSaveFile writes a temp file and renames it on commit: an interrupted
    // write never leaves a truncated autostart entry behind.
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;

    QTextStream out(&f);
    out << "[Desktop Entry]\n"
        << "Type=Application\n"
        << "Name=Uykusuz\n"
        << execLine(appPath) << "\n"
        << "Icon=uykusuz\n"
        << "Terminal=false\n"
        << "X-GNOME-Autostart-enabled=true\n";
    out.flush();
    return out.status() == QTextStream::Ok && f.commit();
}

}  // namespace Autostart
