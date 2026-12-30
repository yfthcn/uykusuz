// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDateTime>
#include <QObject>

#include "InhibitorController.h"

class QTimer;

// Pil politikası: pile geçince bırak / uyar, "% altına düşünce bırak" eşiği,
// "prize takılınca kaldığı yerden devam".
//
// Neden ayrı sınıf: aynı politika eskiden MainWindow'da ve CLI'de iki ayrı
// kopya olarak yaşıyordu, testi yoktu ve kopyalar ayrışmıştı (CLI'de süre
// pilde dolunca sarılan komut öldürülüyordu). Pil durumunu kendisi OKUMAZ —
// olayları çağıran verir (GUI: BatteryMonitor sinyalleri, CLI: aynısı,
// testler: elle); böylece UPower olmadan sınanır.
//
// Duraklatılan oturumun kimliği (ekran, bitiş eylemi, saat türü, bitiş anı)
// CONTROLLER'dan fotoğraflanır, arayüz widget'larından değil: tepsiden hızlı
// başlatılan oturumda radyo butonları başka bir modu gösteriyor olabilir.
// İzleme hedefi (PID+başlangıç zamanı / ad) controller'da kalır; devamda
// setWatch yeniden ÇAĞRILMAZ — çağrılsaydı, duraklama sırasında geri
// dönüştürülen bir PID yeni başlangıç zamanıyla yabancı sürece kilitlenirdi.
class BatteryGuard : public QObject {
    Q_OBJECT
public:
    struct Policy {
        bool release = false;    // pile geçince bırak (false: yalnız uyar)
        int thresholdPct = 0;    // >0: release only once the percentage drops BELOW it
        bool resume = false;     // bırakırken duraklat, prize dönünce devam et
    };
    enum class Verdict { None, Warned, Released, Paused };
    Q_ENUM(Verdict)
    enum class ResumeResult { Resumed, Expired, TargetGone, Failed };
    Q_ENUM(ResumeResult)

    explicit BatteryGuard(InhibitorController *ctl, QObject *parent = nullptr);

    // AC titremesine karşı süzgeç (varsayılan 5 sn). Testler kısaltır.
    void setDebounceMs(int ms);
    // How often a paused session is checked for its end (default 5 s).
    void setPollMs(int ms);

    // Güç kaynağı değişti. AC geldiyse epizot kilidi açılır ve bekleyen
    // devam varsa süzgeç kurulur; pile dönüldüyse süzgeç iptal edilir.
    void powerChanged(bool onBattery);

    // What to do while an active session is on battery. Acts AT MOST ONCE
    // per episode (the time spent on battery): warn-only mode warns once, and
    // a percentage hovering around the threshold cannot release repeatedly.
    Verdict evaluate(bool onBattery, double percent, const Policy &policy);

    // Yeni oturum: epizot kilidi sıfırlanır (bekleyen devam ayrıca iptal edilir).
    void resetEpisode() { m_episodeHandled = false; }
    // Bekleyen devam varsa iptal eder; vardıysa true.
    bool cancelPending();

    // Oturum duraklatıldı ve prize takılınca devam edecek.
    bool paused() const;
    // Duraklatılan oturumun kalan süresi (duvar saatinden); süresizse -1.
    qint64 pausedRemainingSecs() const;

signals:
    // Süzgeç sonrası devam denemesinin sonucu; Expired and TargetGone also
    // come while still on battery. Bekleyen devam yokken ya da
    // bu arada elle yeni oturum başlatılmışsa yayınlanmaz.
    void resumeFinished(BatteryGuard::ResumeResult result);

private:
    void onDebounce();
    // The paused session is over (time up, target gone): ends it and says so.
    bool endIfOver();

    struct Snapshot {
        bool screen = false;
        InhibitorController::EndAction endAction = InhibitorController::EndAction::Release;
        InhibitorController::Clock clock = InhibitorController::Clock::Monotonic;
        bool timed = false;
        // DUVAR SAATİ: 30 dk pilde beklenirse o 30 dk süreden düşer —
        // "08:30'a kadar" sözü 08:30'a kadar kalır.
        QDateTime deadline;
    };

    InhibitorController *m_ctl = nullptr;
    QTimer *m_debounce = nullptr;
    QTimer *m_poll = nullptr;          // runs only while paused
    bool m_pending = false;
    bool m_episodeHandled = false;
    bool m_lastOnBattery = false;
    Snapshot m_snap;
};
