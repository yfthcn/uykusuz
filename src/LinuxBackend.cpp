// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "LinuxBackend.h"
#include "Translator.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QVariant>
#include <QVariantMap>

namespace {

constexpr auto LOGIN1_SERVICE = "org.freedesktop.login1";
constexpr auto LOGIN1_PATH    = "/org/freedesktop/login1";
constexpr auto LOGIN1_IFACE   = "org.freedesktop.login1.Manager";

constexpr auto SS_SERVICE = "org.freedesktop.ScreenSaver";
constexpr auto SS_IFACE   = "org.freedesktop.ScreenSaver";

constexpr auto PORTAL_SERVICE = "org.freedesktop.portal.Desktop";
constexpr auto PORTAL_PATH    = "/org/freedesktop/portal/desktop";
constexpr auto PORTAL_IFACE   = "org.freedesktop.portal.Inhibit";
constexpr auto PORTAL_REQUEST = "org.freedesktop.portal.Request";

// xdg-desktop-portal Inhibit bayrakları: 8 = idle (ekran kararması/kilit).
constexpr uint PORTAL_FLAG_IDLE = 8;

// D-Bus varsayılan zaman aşımı 25 sn; bu çağrılar GUI iş parçacığında
// bloklayarak yapıldığı için arayüzü o kadar kilitlemesine izin verilmez.
// 2.5 sn: engelleme zinciri en kötü durumda seri birkaç çağrı yapabilir
// (logind + ScreenSaver yolları + portal). 5 sn'lik tekil sınır, zincirde
// GUI iş parçacığını hissedilir biçimde dondurabiliyordu; sağlıklı bir
// logind 2.5 sn'de her koşulda yanıtlar.
constexpr int kCallTimeoutMs = 2500;

QDBusMessage callSystem(const QDBusMessage &msg)
{
    return QDBusConnection::systemBus().call(msg, QDBus::Block, kCallTimeoutMs);
}

QDBusMessage callSession(const QDBusMessage &msg)
{
    return QDBusConnection::sessionBus().call(msg, QDBus::Block, kCallTimeoutMs);
}

bool succeeded(const QDBusMessage &reply)
{
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty();
}

bool login1Action(const char *method)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        LOGIN1_SERVICE, LOGIN1_PATH, LOGIN1_IFACE, QString::fromLatin1(method));
    msg << true;
    const QDBusMessage reply = callSystem(msg);
    // Başarı = gerçek yanıt. "Hata değil" gevşekliği Invalid gibi beklenmedik
    // tipleri de başarı sayardı; yıkıcı eylemlerde yanlış "oldu" raporu olur.
    return reply.type() == QDBusMessage::ReplyMessage;
}

}  // namespace

bool LinuxBackend::acquire(bool alsoScreen, const QString &why)
{
    // A failed sleep inhibit must leave nothing held: the controller does not
    // enter the active state and would never release a screen inhibitor.
    if (!acquireSleep(why, alsoScreen))
        return false;
    if (alsoScreen)
        acquireScreen(why);   // bağımsız; sonucu screenInhibited() ile sorulur
    return true;
}

void LinuxBackend::release()
{
    releaseSleep();
    releaseScreen();
}

bool LinuxBackend::acquireSleep(const QString &why, bool alsoIdle)
{
    // Base: 'sleep' only => the screen can still lock normally.
    // Adding 'idle' also blocks screen blanking/auto-lock.
    // The lid switch is never inhibited: closing the lid keeps the
    // desktop's configured behaviour.
    const QString what = alsoIdle
        ? QStringLiteral("sleep:idle")
        : QStringLiteral("sleep");

    QDBusMessage msg = QDBusMessage::createMethodCall(
        LOGIN1_SERVICE, LOGIN1_PATH, LOGIN1_IFACE, QStringLiteral("Inhibit"));
    msg << what << QStringLiteral("Uykusuz") << why << QStringLiteral("block");

    const QDBusMessage reply = callSystem(msg);
    if (!succeeded(reply)) {
        m_lastError = T("err_sleep_inhibit").arg(reply.errorMessage());
        return false;
    }
    m_sleepFd = qvariant_cast<QDBusUnixFileDescriptor>(reply.arguments().at(0));
    if (!m_sleepFd.isValid()) {
        m_lastError = T("err_sleep_inhibit").arg(T("err_invalid_fd"));
        return false;
    }
    return true;
}

void LinuxBackend::releaseSleep()
{
    m_sleepFd = QDBusUnixFileDescriptor();  // dup kapanır -> inhibitor düşer
}

bool LinuxBackend::acquireScreen(const QString &why)
{
    // Zincir: geniş pratik desteği olan ScreenSaver önce, olmazsa Wayland ve
    // sandbox ortamları için tasarlanmış xdg-desktop-portal.
    if (acquireScreenSaver(why))
        return true;
    if (acquirePortal(why))
        return true;
    m_lastError = T("err_screen_inhibit");
    return false;
}

bool LinuxBackend::acquireScreenSaver(const QString &why)
{
    const QStringList paths = { QStringLiteral("/org/freedesktop/ScreenSaver"),
                                QStringLiteral("/ScreenSaver") };
    for (const QString &path : paths) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            SS_SERVICE, path, SS_IFACE, QStringLiteral("Inhibit"));
        msg << QStringLiteral("Uykusuz") << why;
        const QDBusMessage reply = callSession(msg);
        if (!succeeded(reply))
            continue;
        bool ok = false;
        const uint cookie = reply.arguments().at(0).toUInt(&ok);
        if (!ok)
            continue;
        m_screenCookie = cookie;
        m_screenPath = path;
        m_screenKind = ScreenKind::ScreenSaver;
        return true;
    }
    return false;
}

bool LinuxBackend::acquirePortal(const QString &why)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        PORTAL_SERVICE, PORTAL_PATH, PORTAL_IFACE, QStringLiteral("Inhibit"));
    msg << QString()                    // window handle (yok)
        << PORTAL_FLAG_IDLE
        << QVariantMap{ { QStringLiteral("reason"), why } };

    const QDBusMessage reply = callSession(msg);
    if (!succeeded(reply))
        return false;

    const QDBusObjectPath handle = qvariant_cast<QDBusObjectPath>(reply.arguments().at(0));
    if (handle.path().isEmpty())
        return false;

    m_screenPath = handle.path();
    m_screenKind = ScreenKind::Portal;
    return true;
}

// Bırakma yanıt BEKLEMEZ: sonucu hiçbir yerde kullanılmıyordu ama takılan bir
// ScreenSaver/portal servisi "Durdur"u 2.5 sn donduruyordu. Aynı bağlantıdaki
// iletiler sıralıdır (ardından gelen Inhibit bundan sonra işlenir); ileti bir
// şekilde kaybolsa da servisler istemci kopunca engeli kendiliğinden düşürür.
void LinuxBackend::releaseScreen()
{
    switch (m_screenKind) {
    case ScreenKind::None:
        return;
    case ScreenKind::ScreenSaver: {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            SS_SERVICE, m_screenPath, SS_IFACE, QStringLiteral("UnInhibit"));
        msg << m_screenCookie;
        QDBusConnection::sessionBus().send(msg);
        break;
    }
    case ScreenKind::Portal: {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            PORTAL_SERVICE, m_screenPath, PORTAL_REQUEST, QStringLiteral("Close"));
        QDBusConnection::sessionBus().send(msg);
        break;
    }
    }
    m_screenKind = ScreenKind::None;
    m_screenCookie = 0;
    m_screenPath.clear();
}

bool LinuxBackend::suspend()   { return login1Action("Suspend"); }
bool LinuxBackend::hibernate() { return login1Action("Hibernate"); }
bool LinuxBackend::powerOff()  { return login1Action("PowerOff"); }
