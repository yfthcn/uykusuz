// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QVariantMap>
#include <QStringList>

// UPower üstünden AC/pil durumu + pil yüzdesi izler.
class BatteryMonitor : public QObject {
    Q_OBJECT
public:
    // Blocking: kurucu ilk durumu okuyup döner (CLI — arayüz yok, hemen
    // available()/onBattery() sorulur). Async: kurucu beklemez, durum
    // gelince availableChanged yayınlanır (GUI açılışı UPower'a rehin olmaz).
    enum class Init { Blocking, Async };

    explicit BatteryMonitor(Init init, QObject *parent = nullptr);

    bool onBattery() const { return m_onBattery; }
    double percentage() const { return m_percentage; }
    bool available() const { return m_available; }

signals:
    void onBatteryChanged(bool onBattery);
    void percentageChanged(double percent);
    // Async kipte ilk durum okununca bir kez (UPower yoksa false ile).
    void availableChanged(bool available);

private slots:
    void handleUPowerProps(const QString &iface, const QVariantMap &changed,
                           const QStringList &invalidated);
    void handleDeviceProps(const QString &iface, const QVariantMap &changed,
                           const QStringList &invalidated);

private:
    void applyOnBattery(bool onBattery);
    void applyPercentage(double percent);

    bool m_subscribed = false;
    bool m_available = false;
    bool m_onBattery = false;
    double m_percentage = 100.0;
};
