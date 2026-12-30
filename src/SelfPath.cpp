// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SelfPath.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace SelfPath {

// $APPIMAGE is ours only when the running binary sits inside $APPDIR (the
// AppImage mount); a process started from another AppImage inherits both.
// applicationFilePath() is already resolved, so APPDIR is resolved too.
static bool runningInsideAppDir()
{
    const QString appDir = qEnvironmentVariable("APPDIR");
    if (appDir.isEmpty())
        return false;
    const QString dir = QFileInfo(appDir).canonicalFilePath();
    return !dir.isEmpty()
        && QCoreApplication::applicationFilePath().startsWith(dir + QLatin1Char('/'));
}

QString get()
{
    return isAppImage() ? qEnvironmentVariable("APPIMAGE")
                        : QCoreApplication::applicationFilePath();
}

bool isAppImage()
{
    return !qEnvironmentVariable("APPIMAGE").isEmpty() && runningInsideAppDir();
}

}  // namespace SelfPath
