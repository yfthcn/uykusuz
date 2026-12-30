// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class QTimer;

// Decides when the automatic session starts and ends: while a listed app
// runs, the PC stays awake. It neither reads /proc nor touches D-Bus: the
// probe is injected and the owner starts and stops the session on the
// signals, so the rules are tested without either.
class AutoTrigger : public QObject {
    Q_OBJECT
public:
    // Returns the first listed app that is running, or an empty string.
    using Probe = std::function<QString(const QStringList &)>;
    explicit AutoTrigger(Probe probe, QObject *parent = nullptr);

    void setIntervalMs(int ms);   // default 5000; tests shorten it

    // Empty list: feature off. Checks once (ends an automatic session), then
    // the timer stops: no wakeups.
    void setApps(const QStringList &apps);

    // A session is active or battery-paused. Never starts anything itself:
    // the end action (suspend...) runs right after a session ends, and a
    // session started in between would block it. The next check takes over.
    void setBusy(bool busy);

    // The session was ended on purpose (user, battery, end action) or could
    // not start: no automatic start until no listed app is running.
    void suppress();

    void disown();                // a manual session replaced the automatic one
    bool owns() const { return m_owned; }
    void check();                 // one step; the timer calls it

signals:
    void startRequested(const QString &app);
    void stopRequested();

private:
    Probe m_probe;
    QTimer *m_timer = nullptr;
    QStringList m_apps;
    bool m_busy = false;
    bool m_owned = false;
    bool m_suppressed = false;
};
