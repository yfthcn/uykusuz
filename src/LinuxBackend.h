// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "InhibitBackend.h"
#include <QDBusUnixFileDescriptor>

// logind (system bus) + ekran engeli zinciri (session bus) tabanlı uygulama.
class LinuxBackend : public InhibitBackend {
public:
    bool acquire(bool alsoScreen, const QString &why) override;
    void release() override;
    bool suspend() override;
    bool hibernate() override;
    bool powerOff() override;
    bool screenInhibited() const override { return m_screenKind != ScreenKind::None; }
    QString name() const override { return QStringLiteral("logind"); }

private:
    // Ekran engelini kimin tuttuğu — bırakma yolu buna göre değişir.
    enum class ScreenKind { None, ScreenSaver, Portal };

    bool acquireSleep(const QString &why, bool alsoIdle);
    void releaseSleep();
    bool acquireScreen(const QString &why);
    void releaseScreen();
    bool acquireScreenSaver(const QString &why);
    bool acquirePortal(const QString &why);

    QDBusUnixFileDescriptor m_sleepFd;
    ScreenKind m_screenKind = ScreenKind::None;
    uint m_screenCookie = 0;
    QString m_screenPath;      // ScreenSaver nesne yolu ya da portal Request yolu
};
