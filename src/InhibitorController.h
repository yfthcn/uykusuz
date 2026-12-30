// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QDateTime>
#include <QElapsedTimer>
#include <QString>

#include <memory>

class QTimer;
class InhibitBackend;

// Zamanlayıcı + durum yönetimi (platform-bağımsız). Asıl inhibit işini
// InhibitBackend'e devreder.
class InhibitorController : public QObject {
    Q_OBJECT
public:
    enum class EndAction { Release, Suspend, Hibernate, PowerOff };
    Q_ENUM(EndAction)

    // Sürenin hangi saate bağlı olduğu:
    //  Monotonic: "--for 2h" — geçen süre; NTP/elle saat değişimi ETKİLEMEZ.
    //  Wall:      "--until 08:30" — duvar saati; 08:30 her koşulda 08:30'dur.
    // Yıkıcı süre sonu eylemleri için bu ayrım güvenlik meselesidir: duvar
    // saatine bağlı bir "2 saat", saat ileri alınınca erken kapatabilirdi.
    enum class Clock { Monotonic, Wall };
    Q_ENUM(Clock)

    // Süreç izleme: yok / PID (başlangıç zamanıyla kimliklenir) / süreç adı.
    enum class WatchMode { None, Pid, Name };
    Q_ENUM(WatchMode)

    explicit InhibitorController(QObject *parent = nullptr);
    // Backend enjeksiyonu — testlerin D-Bus'a çıkmadan sahte backend
    // verebilmesi için. Sahipliği devralır. The backend must not be null.
    explicit InhibitorController(std::unique_ptr<InhibitBackend> backend,
                                 QObject *parent = nullptr);
    ~InhibitorController() override;

    bool isActive() const { return m_active; }
    QString backendName() const;

    // Süreç izleme; start()'tan önce ayarla. Pid modunda süreç kimliği
    // (başlangıç zamanı) alınamazsa false döner ve izleme kurulmaz:
    // kimliksiz PID izlemek, geri dönüşüm yarışına açıktır.
    bool setWatch(WatchMode mode, qint64 pid, const QString &name);
    // İzlenen hedef hâlâ yaşıyor mu (izleme yoksa true). Kimlik setWatch'ta
    // sabitlenir; oturum durup yeniden başlasa da değişmez.
    bool watchTargetAlive() const;

    // durationSecs <= 0  => süresiz (elle durdurulana kadar)
    void start(bool screenLock, qint64 durationSecs, EndAction endAction,
               Clock clock = Clock::Monotonic);
    void stop();  // elle bırak

    // The work this session waited for is over: runs the action after the
    // warning time (a countdown that cancelEndAction or stop ends), or at once
    // when that is 0. Also works after the session was released or paused.
    void finish(EndAction action);
    // In that countdown: a power change must not drop the action.
    bool isFinishing() const { return m_finishing; }

    // Yıkıcı süre sonu eylemi (uyku/hazırda/kapat) için son uyarı.
    // secsBefore > 0 ise eylemden o kadar önce endActionWarning yayınlanır;
    // 0 = uyarı yok. start()'tan ÖNCE ayarlanır.
    void setEndWarning(qint64 secsBefore);

    // Uyarı üzerine kullanıcı vazgeçerse: süre sonu eylemi Release'e düşer,
    // geri sayım aynen sürer. Makine artık süre bitince yalnızca bırakılır.
    void cancelEndAction();
    EndAction endAction() const { return m_endAction; }

    // Çalışan oturumun gerçek kimliği. Pil duraklatması anlık görüntüyü
    // BURADAN alır, arayüz widget'larından değil: tepsiden hızlı başlatılan
    // bir oturumda radyo butonları başka bir modu gösteriyor olabilir.
    bool screenRequested() const { return m_screenRequested; }
    QString watchName() const { return m_watchName; }
    Clock clock() const { return m_clock; }
    bool isTimed() const { return m_active && m_timed; }

    // Kalan süre (sn). Süresizde -1. Duvar saatinden hesaplanır; arayüzün
    // 1 Hz etiketi kapalıyken bile (gizli pencere) doğrudur.
    qint64 remainingSecs() const;
    // When a timed session ends, on the wall clock; invalid otherwise.
    QDateTime endTime() const;

    // Geri sayım etiketi için 1 Hz sinyal üretimini aç/kapat (varsayılan
    // KAPALI: CLI dinlemez, GUI pencere görününce açar). Yalnızca arayüzü
    // ilgilendirir; bitiş anı buna bağlı DEĞİLDİR.
    void setUiTicksEnabled(bool on);

signals:
    void activeChanged(bool active);
    void remainingChanged(qint64 secs, bool timed);
    void endActionPerformed(InhibitorController::EndAction action, bool ok);
    // Yıkıcı eylemden secsLeft sn önce, oturum başına EN FAZLA BİR KEZ.
    void endActionWarning(InhibitorController::EndAction action, qint64 secsLeft);
    void endActionCancelled();
    void error(const QString &message);

private:
    void initTimers();
    void arm(qint64 durationSecs, Clock clock);
    void perform(EndAction action);
    void armDeadline();
    void armWarn();
    void onDeadlineTick();
    void onWarnTick();
    void onTick();
    void onWatchTick();
    void releaseAndDeactivate();

    std::unique_ptr<InhibitBackend> m_backend;
    bool m_active = false;
    bool m_timed = false;
    bool m_finishing = false;
    bool m_screenRequested = false;
    bool m_uiTicks = false;            // dinleyen (görünür pencere) yoksa uyanma yok
    EndAction m_endAction = EndAction::Release;

    WatchMode m_watchMode = WatchMode::None;
    qint64 m_watchPid = 0;
    qint64 m_watchPidStartTime = -1;   // PID geri dönüşümünü ayırt etmek için
    QString m_watchName;

    QDateTime m_deadline;              // Wall modunda geçerli
    Clock m_clock = Clock::Monotonic;
    QElapsedTimer m_elapsed;           // Monotonic modunda geçerli
    qint64 m_durationMs = 0;
    qint64 remainingMs() const;        // her iki modda tek gerçek kaynak
    qint64 m_warnSecs = 0;
    bool m_warnFired = false;
    QTimer *m_warnTimer = nullptr;
    QTimer *m_deadlineTimer = nullptr;
    QTimer *m_ticker = nullptr;
    QTimer *m_watchTimer = nullptr;
};
