// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "InhibitorController.h"
#include "InhibitBackend.h"
#include "ProcUtil.h"
#include "Translator.h"

#include <QTimer>

#include <algorithm>

namespace {

// Bitiş zamanı tek bir dev zamanlayıcıya verilmez; en fazla bu kadarlık
// dilimlerle yeniden kurulur.
//
// Neden: QTimer aralığı int milisaniyedir. 597 saatin üstündeki bir süre
// int'e sığmayıp negatife döner, Qt de negatif aralığı reddetmeyip 1 ms'ye
// kırpar — yani "çok uzun süre" sessizce "hemen şimdi"ye dönüşür ve bitiş
// eylemi (uyku/kapatma) anında çalışır. Dilimleyerek kurmak hem taşmayı
// imkânsız kılar hem de her dilimde bitiş anını saatten yeniden hesapladığı
// için sistem saati değişimlerine karşı da dayanıklıdır.
constexpr int kDeadlineChunkMs = 60 * 60 * 1000;   // 1 saat

constexpr int kTickerIntervalMs = 1000;

// Süreç izleme periyodu. 2 sn'de bir tam /proc taraması ~4300 syscall'a mal
// oluyordu; 5 sn, "izlenen süreç bitti" tepkisini fark edilir ölçüde
// geciktirmeden bu maliyeti yarıdan aza indiriyor.
constexpr int kWatchIntervalMs = 5000;

}  // namespace

InhibitorController::InhibitorController(QObject *parent)
    : InhibitorController(InhibitBackend::create(), parent)
{
}

InhibitorController::InhibitorController(std::unique_ptr<InhibitBackend> backend,
                                         QObject *parent)
    : QObject(parent)
    , m_backend(std::move(backend))
{
    initTimers();
}

InhibitorController::~InhibitorController()
{
    m_backend->release();
}

void InhibitorController::initTimers()
{
    m_deadlineTimer = new QTimer(this);
    m_deadlineTimer->setSingleShot(true);
    connect(m_deadlineTimer, &QTimer::timeout, this, &InhibitorController::onDeadlineTick);

    m_warnTimer = new QTimer(this);
    m_warnTimer->setSingleShot(true);
    connect(m_warnTimer, &QTimer::timeout, this, &InhibitorController::onWarnTick);

    m_ticker = new QTimer(this);
    m_ticker->setInterval(kTickerIntervalMs);
    connect(m_ticker, &QTimer::timeout, this, &InhibitorController::onTick);

    m_watchTimer = new QTimer(this);
    m_watchTimer->setInterval(kWatchIntervalMs);
    connect(m_watchTimer, &QTimer::timeout, this, &InhibitorController::onWatchTick);
}

qint64 InhibitorController::remainingMs() const
{
    if (m_clock == Clock::Wall)
        return QDateTime::currentDateTime().msecsTo(m_deadline);
    return m_durationMs - m_elapsed.elapsed();
}

qint64 InhibitorController::remainingSecs() const
{
    if (!m_active || !m_timed)
        return -1;
    const qint64 s = remainingMs() / 1000;
    return s > 0 ? s : 0;
}

QDateTime InhibitorController::endTime() const
{
    if (!isTimed())
        return {};
    return m_clock == Clock::Wall ? m_deadline
                                  : QDateTime::currentDateTime().addMSecs(remainingMs());
}

QString InhibitorController::backendName() const
{
    return m_backend->name();
}

void InhibitorController::setEndWarning(qint64 secsBefore)
{
    m_warnSecs = secsBefore > 0 ? secsBefore : 0;
}

void InhibitorController::cancelEndAction()
{
    if (m_endAction == EndAction::Release)
        return;
    m_endAction = EndAction::Release;
    m_warnTimer->stop();
    emit endActionCancelled();
}

// Uyarı zamanlayıcısı da bitiş zamanlayıcısıyla aynı nedenle dilimlenir:
// uyarı noktasına kalan süre int milisaniyeyi aşabilir (bkz. kDeadlineChunkMs
// açıklaması) ve saat kaymalarına karşı her dilimde duvar saatinden yeniden
// hesaplanmalıdır.
void InhibitorController::armWarn()
{
    if (m_warnSecs <= 0 || m_endAction == EndAction::Release || m_warnFired)
        return;
    const qint64 ms = remainingMs() - m_warnSecs * 1000;
    if (ms <= 0) {
        // Süre zaten uyarı penceresinden kısa: uyarıyı hemen ver. Sessiz
        // kalmaktansa "2 dk sonra kapanacak" demek her zaman daha güvenli.
        // Ama start() içinde DEĞİL, bir sonraki olay turunda: dinleyiciler
        // önce oturumun başladığını duymalı (CLI uyarıyı "uyanık tutuluyor"
        // satırından önce basıyordu).
        m_warnTimer->start(0);
        return;
    }
    m_warnTimer->start(static_cast<int>(std::min<qint64>(ms, kDeadlineChunkMs)));
}

void InhibitorController::onWarnTick()
{
    if (!m_active || !m_timed || m_warnFired || m_endAction == EndAction::Release)
        return;
    if (remainingMs() > m_warnSecs * 1000) {
        armWarn();     // dilim bitti ama uyarı anı henüz gelmedi
        return;
    }
    m_warnFired = true;
    const qint64 left = remainingMs() / 1000;
    emit endActionWarning(m_endAction, left > 0 ? left : 0);
}

bool InhibitorController::setWatch(WatchMode mode, qint64 pid, const QString &name)
{
    m_watchMode = mode;
    m_watchPid = pid;
    m_watchName = name;
    // PID'ler geri dönüştürülür: izlenen süreç ölüp aynı PID başka bir sürece
    // verilirse engelleme sonsuza dek sürerdi. Kimliği başlangıç zamanıyla
    // birlikte sabitliyoruz — kimlik ALINAMADIYSA izleme hiç kurulmaz, çağıran
    // bunu kullanıcıya hata olarak yansıtır.
    m_watchPidStartTime = (mode == WatchMode::Pid) ? ProcUtil::pidStartTime(pid) : -1;
    if (mode == WatchMode::Pid && m_watchPidStartTime <= 0) {
        m_watchMode = WatchMode::None;
        return false;
    }
    return true;
}

bool InhibitorController::watchTargetAlive() const
{
    switch (m_watchMode) {
    case WatchMode::None: return true;
    case WatchMode::Pid:  return ProcUtil::pidMatches(m_watchPid, m_watchPidStartTime);
    case WatchMode::Name: return ProcUtil::nameRunning(m_watchName);
    }
    return true;
}

void InhibitorController::setUiTicksEnabled(bool on)
{
    m_uiTicks = on;
    if (!m_active || !m_timed) {
        m_ticker->stop();
        return;
    }
    if (on) {
        m_ticker->start();
        onTick();          // gizlilikten dönerken etiket bayat kalmasın
    } else {
        m_ticker->stop();
    }
}

void InhibitorController::armDeadline()
{
    const qint64 remMs = remainingMs();
    if (remMs <= 0) {
        m_deadlineTimer->start(0);
        return;
    }
    const qint64 slice = std::min<qint64>(remMs, kDeadlineChunkMs);
    m_deadlineTimer->start(static_cast<int>(slice));   // slice <= 1 saat, taşmaz
}

void InhibitorController::arm(qint64 durationSecs, Clock clock)
{
    m_timed = true;
    m_clock = clock;
    if (m_clock == Clock::Wall) {
        m_deadline = QDateTime::currentDateTime().addSecs(durationSecs);
    } else {
        m_elapsed.start();
        m_durationMs = durationSecs * 1000;
    }
    armDeadline();
    m_warnFired = false;
    armWarn();
    if (m_uiTicks)
        m_ticker->start();
}

void InhibitorController::start(bool screenLock, qint64 durationSecs,
                                 EndAction endAction, Clock clock)
{
    if (m_active)
        stop();

    const QString why = durationSecs > 0 ? T("why_timed") : T("why_indefinite");

    // Engelleme kurulamadıysa aktif duruma GEÇİLMEZ. Aksi hâlde tepside
    // "Aktif" yazarken makine uyur; uygulamanın tek işlevsel garantisi budur.
    if (!m_backend->acquire(screenLock, why)) {
        emit error(m_backend->lastError());
        return;
    }

    m_endAction = endAction;
    m_screenRequested = screenLock;
    m_active = true;
    m_clock = clock;
    if (durationSecs > 0)
        arm(durationSecs, clock);
    if (m_watchMode != WatchMode::None)
        m_watchTimer->start();

    emit activeChanged(true);
    emit remainingChanged(durationSecs > 0 ? durationSecs : 0, m_timed);

    // Uyku engeli tuttu ama ekran engeli tutmadıysa oturum sürer — yine de
    // kullanıcı "ekranım da açık kalacak" sanmamalı.
    if (screenLock && !m_backend->screenInhibited())
        emit error(m_backend->lastError().isEmpty() ? T("err_screen_inhibit")
                                                    : m_backend->lastError());
}

void InhibitorController::releaseAndDeactivate()
{
    m_deadlineTimer->stop();
    m_warnTimer->stop();
    m_ticker->stop();
    m_watchTimer->stop();
    m_backend->release();
    m_active = false;
    m_timed = false;
    m_finishing = false;
}

void InhibitorController::stop()
{
    if (!m_active)
        return;
    releaseAndDeactivate();
    emit activeChanged(false);
    emit remainingChanged(0, false);
}

void InhibitorController::finish(EndAction action)
{
    if (action == EndAction::Release) {
        stop();
        return;
    }
    m_watchTimer->stop();
    m_watchMode = WatchMode::None;
    if (m_warnSecs <= 0) {
        stop();                        // our own inhibitor would block the action
        perform(action);
        return;
    }
    if (!m_active) {
        start(m_screenRequested, m_warnSecs, action);
        if (!m_active) {
            emit endActionPerformed(action, false);
            return;
        }
    } else if (!m_timed || m_endAction != action || remainingMs() > m_warnSecs * 1000) {
        m_endAction = action;
        arm(m_warnSecs, Clock::Monotonic);
        emit remainingChanged(m_warnSecs, true);
    }                                  // else: the timer runs the action even sooner
    m_finishing = true;
}

void InhibitorController::onWatchTick()
{
    if (!watchTargetAlive())
        finish(m_endAction);
}

void InhibitorController::onTick()
{
    if (!m_timed)
        return;
    const qint64 secs = remainingMs() / 1000;
    emit remainingChanged(secs > 0 ? secs : 0, true);
}

void InhibitorController::onDeadlineTick()
{
    if (!m_active)
        return;
    // Süre henüz dolmadıysa bir dilim daha kur. Bu karşılaştırma, dilimleme
    // yanlış hesaplansa bile erken ateşlemeyi engelleyen ikinci savunmadır.
    if (remainingMs() > 0) {
        armDeadline();
        return;
    }

    const EndAction action = m_endAction;

    // Önce engellemeleri bırak: aksi halde kendi 'sleep' inhibitor'ımız
    // istediğimiz uykuyu bloke eder.
    releaseAndDeactivate();
    emit activeChanged(false);
    emit remainingChanged(0, false);
    perform(action);
}

void InhibitorController::perform(EndAction action)
{
    bool ok = true;
    switch (action) {
    case EndAction::Suspend:   ok = m_backend->suspend(); break;
    case EndAction::Hibernate: ok = m_backend->hibernate(); break;
    case EndAction::PowerOff:  ok = m_backend->powerOff(); break;
    case EndAction::Release:   break;
    }
    if (action != EndAction::Release)
        emit endActionPerformed(action, ok);
}
