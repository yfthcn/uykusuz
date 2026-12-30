// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BatteryGuard.h"

#include <QTimer>

#include <algorithm>

namespace {

// AC durumu bazı adaptörlerde/gevşek konektörlerde saniyeler içinde gidip
// gelebilir; her titremede oturumu kurup bırakmamak için devam kararı
// bu kadar sükûnetten sonra verilir.
constexpr int kDebounceMs = 5000;
constexpr int kPollMs = 5000;

}  // namespace

BatteryGuard::BatteryGuard(InhibitorController *ctl, QObject *parent)
    : QObject(parent)
    , m_ctl(ctl)
    , m_debounce(new QTimer(this))
    , m_poll(new QTimer(this))
{
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(kDebounceMs);
    connect(m_debounce, &QTimer::timeout, this, &BatteryGuard::onDebounce);
    m_poll->setInterval(kPollMs);
    connect(m_poll, &QTimer::timeout, this, [this]{
        if (paused())
            endIfOver();
    });
}

void BatteryGuard::setPollMs(int ms)
{
    m_poll->setInterval(ms);
}

void BatteryGuard::setDebounceMs(int ms)
{
    m_debounce->setInterval(ms);
}

void BatteryGuard::powerChanged(bool onBattery)
{
    m_lastOnBattery = onBattery;
    if (onBattery) {
        m_debounce->stop();            // AC titremesi: bekleyen devam beklemede kalır
        return;
    }
    m_episodeHandled = false;          // AC geri geldi => yeniden silahlan
    if (m_pending)
        m_debounce->start();
}

BatteryGuard::Verdict BatteryGuard::evaluate(bool onBattery, double percent,
                                             const Policy &policy)
{
    if (!onBattery || !m_ctl->isActive() || m_ctl->isFinishing() || m_episodeHandled)
        return Verdict::None;

    if (!policy.release) {
        m_episodeHandled = true;
        return Verdict::Warned;
    }
    if (policy.thresholdPct > 0 && percent >= policy.thresholdPct)
        return Verdict::None;

    m_episodeHandled = true;
    if (policy.resume) {
        // Durdurmadan ÖNCE: stop() → activeChanged(false) dinleyicileri
        // paused() == true görmeli ("Bekliyor" durumu).
        m_snap.screen = m_ctl->screenRequested();
        m_snap.endAction = m_ctl->endAction();   // uyarıda iptal edildiyse Release
        m_snap.clock = m_ctl->clock();
        m_snap.timed = m_ctl->isTimed();
        const qint64 rem = m_ctl->remainingSecs();
        m_snap.deadline = QDateTime::currentDateTime().addSecs(std::max<qint64>(rem, 0));
        m_pending = true;
        m_poll->start();
    }
    m_ctl->stop();
    return policy.resume ? Verdict::Paused : Verdict::Released;
}

bool BatteryGuard::cancelPending()
{
    m_debounce->stop();
    m_poll->stop();
    if (!m_pending)
        return false;
    m_pending = false;
    return true;
}

bool BatteryGuard::paused() const
{
    return m_pending && !m_ctl->isActive();
}

qint64 BatteryGuard::pausedRemainingSecs() const
{
    if (!m_snap.timed)
        return -1;
    return std::max<qint64>(0, QDateTime::currentDateTime().secsTo(m_snap.deadline));
}

bool BatteryGuard::endIfOver()
{
    ResumeResult result = ResumeResult::TargetGone;
    // Pilde beklerken süre doldu. Yıkıcı eylemi ŞİMDİ çalıştırmak
    // yanlış olur: kullanıcı "08:30'da kapan" dedi, saat 09:10.
    if (m_snap.timed && pausedRemainingSecs() <= 0)
        result = ResumeResult::Expired;
    else if (m_ctl->watchTargetAlive())
        return false;
    cancelPending();
    emit resumeFinished(result);
    return true;
}

void BatteryGuard::onDebounce()
{
    if (!m_pending || m_lastOnBattery)
        return;
    if (m_ctl->isActive()) {           // bu arada elle yeni oturum başlatılmış
        cancelPending();
        return;
    }
    if (endIfOver())
        return;
    cancelPending();
    // Never 0: that would mean "no time limit".
    const qint64 dur = m_snap.timed ? std::max<qint64>(1, pausedRemainingSecs()) : 0;
    m_episodeHandled = false;
    // dur duvar saatinden yeniden hesaplandı; kalan süre yeni oturumda kendi
    // türünde (Monotonic/Wall) sayılmaya devam eder. Uyarı süresi controller'da
    // oturumdan oturuma korunur.
    m_ctl->start(m_snap.screen, dur, m_snap.endAction, m_snap.clock);
    emit resumeFinished(m_ctl->isActive() ? ResumeResult::Resumed : ResumeResult::Failed);
}
