// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Notifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include "DBusAsync.h"
#include <QStringList>
#include <QSystemTrayIcon>
#include <QVariantMap>

namespace {

constexpr auto PATH    = "/org/freedesktop/Notifications";
constexpr auto IFACE   = "org.freedesktop.Notifications";

constexpr auto APP_NAME = "Uykusuz";

}  // namespace

Notifier::Notifier(QSystemTrayIcon *fallbackTray, QObject *parent, const QString &service)
    : QObject(parent)
    , m_service(service)
    , m_tray(fallbackTray)
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(m_service, QLatin1String(PATH), QLatin1String(IFACE),
                QStringLiteral("ActionInvoked"),
                this, SLOT(onActionInvoked(uint, QString)));
    bus.connect(m_service, QLatin1String(PATH), QLatin1String(IFACE),
                QStringLiteral("NotificationClosed"),
                this, SLOT(onClosed(uint, uint)));
}

void Notifier::notify(const QString &tag, const QString &body, Urgency urgency,
                      int timeoutMs, const Actions &actions)
{
    auto it = m_inFlight.find(tag);
    if (it != m_inFlight.end()) {
        // Yanıt gelince bu bildirim onun yerine geçer (yalnızca sonuncusu).
        it->kind = Pending::Kind::Notify;
        it->body = body;
        it->urgency = urgency;
        it->timeoutMs = timeoutMs;
        it->actions = actions;
        return;
    }
    send(tag, body, urgency, timeoutMs, actions);
}

void Notifier::send(const QString &tag, const QString &body, Urgency urgency,
                    int timeoutMs, const Actions &actions)
{
    QStringList flatActions;
    for (const auto &a : actions)
        flatActions << a.first << a.second;

    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("uykusuz"));
    // Spesifikasyon urgency'yi BYTE ister; int gönderilirse bazı sunucular
    // ipucunu yok sayar ve kritik uyarı sıradan bildirim gibi kaybolur.
    hints.insert(QStringLiteral("urgency"),
                 QVariant::fromValue(static_cast<uchar>(urgency)));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_service, QLatin1String(PATH), QLatin1String(IFACE),
        QStringLiteral("Notify"));
    msg << QString::fromLatin1(APP_NAME)
        << m_idByTag.value(tag, 0u)          // replaces_id: yığılma yok
        << QStringLiteral("uykusuz")         // ikon teması adı
        << QString::fromLatin1(APP_NAME)     // özet
        << body
        << flatActions
        << hints
        << static_cast<int>(timeoutMs);

    m_inFlight.insert(tag, {});
    // Async: bildirim sunucusu yavaşsa GUI iş parçacığı beklemez. Oturum veri
    // yolu hiç yoksa da geri çağrı gelir (DBusAsync) ve tepsi yedeğine düşülür.
    DBusAsync::call(QDBusConnection::sessionBus(), msg, 3000, this,
                    [this, tag, body, urgency, timeoutMs](const QDBusMessage &reply) {
        const Pending next = m_inFlight.take(tag);
        bool ok = false;
        uint id = 0;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
            id = reply.arguments().at(0).toUInt(&ok);
        if (!ok) {
            m_idByTag.remove(tag);
            if (next.kind != Pending::Kind::Close)
                fallback(body, urgency, timeoutMs);
            // Sunucu yanıt vermediyse kuyruktaki bildirim de ona gönderilmez,
            // doğrudan yedeğe düşer — eskiden sessizce kayboluyordu.
            if (next.kind == Pending::Kind::Notify)
                fallback(next.body, next.urgency, next.timeoutMs);
            return;
        }
        m_idByTag.insert(tag, id);
        switch (next.kind) {
        case Pending::Kind::None:
            break;
        case Pending::Kind::Notify:
            send(tag, next.body, next.urgency, next.timeoutMs, next.actions);
            break;
        case Pending::Kind::Close:
            closeTag(tag);
            break;
        }
    });
}

void Notifier::closeTag(const QString &tag)
{
    auto it = m_inFlight.find(tag);
    if (it != m_inFlight.end()) {
        it->kind = Pending::Kind::Close;   // kimlik gelince kapatılır
        return;
    }
    const uint id = m_idByTag.take(tag);
    if (id != 0)
        sendClose(id);
}

void Notifier::sendClose(uint id)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_service, QLatin1String(PATH), QLatin1String(IFACE),
        QStringLiteral("CloseNotification"));
    msg << id;
    QDBusConnection::sessionBus().asyncCall(msg, 3000);
}

void Notifier::onActionInvoked(uint id, const QString &actionKey)
{
    // Sinyal, aynı sunucudaki TÜM uygulamaların bildirimleri için yayınlanır;
    // yalnızca bizim verdiğimiz kimlikler dikkate alınır.
    for (auto it = m_idByTag.cbegin(); it != m_idByTag.cend(); ++it) {
        if (it.value() == id) {
            emit actionInvoked(it.key(), actionKey);
            return;
        }
    }
}

void Notifier::onClosed(uint id, uint)
{
    for (auto it = m_idByTag.begin(); it != m_idByTag.end(); ++it) {
        if (it.value() == id) {
            m_idByTag.erase(it);
            return;
        }
    }
}

void Notifier::fallback(const QString &body, Urgency urgency, int timeoutMs)
{
    if (!m_tray || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    const auto icon = urgency == Urgency::Critical ? QSystemTrayIcon::Warning
                                                   : QSystemTrayIcon::Information;
    m_tray->showMessage(QString::fromLatin1(APP_NAME), body, icon, timeoutMs);
}
