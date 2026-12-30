// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BatteryMonitor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include "DBusAsync.h"
#include <QDBusVariant>
#include <QVariant>

namespace {

constexpr auto UP_SERVICE  = "org.freedesktop.UPower";
constexpr auto UP_OBJPATH  = "/org/freedesktop/UPower";
constexpr auto UP_IFACE    = "org.freedesktop.UPower";
constexpr auto DEV_PATH    = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr auto DEV_IFACE   = "org.freedesktop.UPower.Device";
constexpr auto PROPS_IFACE = "org.freedesktop.DBus.Properties";

// Varsayılan 25 sn yerine kısa sınır: Blocking kipte (CLI) bu kadar beklenir;
// Async kipte (GUI) sınırın sonunda "UPower yok" sayılır.
constexpr int kCallTimeoutMs = 3000;

// QDBusInterface bilerek kullanılmıyor: kurucusunda bloklayan bir
// introspection turu atıyor. Doğrudan Properties.Get tek tur sürer.
QDBusMessage getCall(const char *path, const char *iface, const char *prop)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(UP_SERVICE), QLatin1String(path),
        QLatin1String(PROPS_IFACE), QStringLiteral("Get"));
    msg << QLatin1String(iface) << QLatin1String(prop);
    return msg;
}

QVariant fromReply(const QDBusMessage &reply, bool *ok)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        *ok = false;
        return {};
    }
    const QVariant v = qvariant_cast<QDBusVariant>(reply.arguments().at(0)).variant();
    *ok = v.isValid();
    return v;
}

}  // namespace

BatteryMonitor::BatteryMonitor(Init init, QObject *parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::systemBus();
    // Dönüş değerleri kontrol ediliyor: abonelik kurulamazsa pil değişimi hiç
    // duyulmaz ve "pile geçince bırak" sessizce hiçbir şey yapmaz.
    const bool s1 = bus.connect(UP_SERVICE, UP_OBJPATH, PROPS_IFACE, "PropertiesChanged",
                                this, SLOT(handleUPowerProps(QString, QVariantMap, QStringList)));
    const bool s2 = bus.connect(UP_SERVICE, DEV_PATH, PROPS_IFACE, "PropertiesChanged",
                                this, SLOT(handleDeviceProps(QString, QVariantMap, QStringList)));
    m_subscribed = s1 && s2;

    const QDBusMessage onBatt = getCall(UP_OBJPATH, UP_IFACE, "OnBattery");
    const QDBusMessage pct = getCall(DEV_PATH, DEV_IFACE, "Percentage");

    if (init == Init::Blocking) {
        bool ok = false;
        m_onBattery = fromReply(bus.call(onBatt, QDBus::Block, kCallTimeoutMs), &ok).toBool();
        m_available = ok && m_subscribed;
        bool pok = false;
        const QVariant p = fromReply(bus.call(pct, QDBus::Block, kCallTimeoutMs), &pok);
        if (pok)
            m_percentage = p.toDouble();
        return;
    }

    // Aynı göndericiden gelen iletiler sıralıdır: Get yanıtından önce gelen
    // PropertiesChanged daha eski değil, daha yeni olamaz — yanıt yalnızca
    // değer farklıysa sinyal üretir.
    // Veri yolu yoksa da geri çağrılar olay döngüsünden gelir (DBusAsync);
    // availableChanged(false) böylece her ortamda yayınlanır.
    DBusAsync::call(bus, onBatt, kCallTimeoutMs, this, [this](const QDBusMessage &reply) {
        bool ok = false;
        const QVariant v = fromReply(reply, &ok);
        m_available = ok && m_subscribed;
        if (ok)
            applyOnBattery(v.toBool());
        emit availableChanged(m_available);
    });
    DBusAsync::call(bus, pct, kCallTimeoutMs, this, [this](const QDBusMessage &reply) {
        bool ok = false;
        const QVariant v = fromReply(reply, &ok);
        if (ok)
            applyPercentage(v.toDouble());
    });
}

void BatteryMonitor::applyOnBattery(bool onBattery)
{
    if (onBattery == m_onBattery)
        return;
    m_onBattery = onBattery;
    emit onBatteryChanged(onBattery);
}

void BatteryMonitor::applyPercentage(double percent)
{
    if (qAbs(percent - m_percentage) < 0.5)
        return;
    m_percentage = percent;
    emit percentageChanged(percent);
}

void BatteryMonitor::handleUPowerProps(const QString &iface, const QVariantMap &changed,
                                       const QStringList &)
{
    if (iface != QLatin1String(UP_IFACE) || !changed.contains(QStringLiteral("OnBattery")))
        return;
    applyOnBattery(changed.value(QStringLiteral("OnBattery")).toBool());
}

void BatteryMonitor::handleDeviceProps(const QString &iface, const QVariantMap &changed,
                                       const QStringList &)
{
    if (iface != QLatin1String(DEV_IFACE) || !changed.contains(QStringLiteral("Percentage")))
        return;
    applyPercentage(changed.value(QStringLiteral("Percentage")).toDouble());
}
