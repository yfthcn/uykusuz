// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AutoTrigger.h"

#include <QTimer>

#include <utility>

namespace {

// Same period as the process watch of InhibitorController: one /proc scan.
constexpr int kIntervalMs = 5000;

}  // namespace

AutoTrigger::AutoTrigger(Probe probe, QObject *parent)
    : QObject(parent)
    , m_probe(std::move(probe))
    , m_timer(new QTimer(this))
{
    m_timer->setInterval(kIntervalMs);
    connect(m_timer, &QTimer::timeout, this, &AutoTrigger::check);
}

void AutoTrigger::setIntervalMs(int ms)
{
    m_timer->setInterval(ms);
}

void AutoTrigger::setApps(const QStringList &apps)
{
    m_apps = apps;
    if (m_apps.isEmpty()) {
        m_timer->stop();
        check();
    } else if (!m_timer->isActive()) {
        m_timer->start();
    }
}

void AutoTrigger::setBusy(bool busy)
{
    m_busy = busy;
}

void AutoTrigger::suppress()
{
    m_owned = false;
    // Only while a listed app runs: otherwise an app opened before the next
    // check (or listed later) would never get its session.
    m_suppressed = !m_apps.isEmpty() && !m_probe(m_apps).isEmpty();
}

void AutoTrigger::disown()
{
    m_owned = false;
}

void AutoTrigger::check()
{
    // A manual session: whatever runs, nothing would change.
    if (m_busy && !m_owned && !m_suppressed)
        return;
    const QString app = m_apps.isEmpty() ? QString() : m_probe(m_apps);
    if (app.isEmpty()) {
        m_suppressed = false;
        if (m_owned) {
            m_owned = false;
            emit stopRequested();
        }
        return;
    }
    if (m_busy || m_suppressed)
        return;
    m_owned = true;            // before the signal: the handler may suppress()
    emit startRequested(app);
}
