// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>

class QSystemTrayIcon;

// Masaüstü bildirimleri — doğrudan org.freedesktop.Notifications üzerinden.
//
// Neden tepsi değil: QSystemTrayIcon::showMessage tepsiye bağlıdır. Tepsi
// olmayan masaüstünde (vanilla GNOME) bildirim hiç görünmeyebilir — buna
// "2 dk sonra kapanacak, iptal et" uyarısı da dâhil. Notifications servisi
// KDE, GNOME, XFCE, Cinnamon'da ortaktır ve eylem butonu destekler: iptal
// doğrudan bildirimin üzerinden yapılabilir.
//
// Servis yoksa ya da çağrı başarısızsa tepsi balonuna düşülür (varsa).
//
// Her bildirim bir "etiket" (tag) taşır: aynı etiketli yeni bildirim
// öncekinin yerine geçer (yığılmaz), closeTag() ile kapatılabilir ve eylem
// geri bildirimi etiketle gelir.
class Notifier : public QObject {
    Q_OBJECT
public:
    enum class Urgency { Low = 0, Normal = 1, Critical = 2 };

    // (anahtar, görünen ad). "default" anahtarı bildirimin gövdesine
    // tıklamaktır; çoğu sunucu onu buton olarak çizmez.
    using Actions = QList<QPair<QString, QString>>;

    // service: bildirim sunucusunun veri yolu adı. Yalnızca testler değiştirir
    // (var olmayan bir adla başarısızlık yolu sunucu taklit etmeden sınanır).
    explicit Notifier(QSystemTrayIcon *fallbackTray, QObject *parent = nullptr,
                      const QString &service = QStringLiteral("org.freedesktop.Notifications"));

    // Aynı etiketle Notify yanıtı beklenirken gelen notify/closeTag anında
    // gönderilmez; yanıt gelince (replaces_id bilinince) uygulanır. Aksi hâlde
    // iki balon yığılır ya da kapatma yanıtı gelmemiş bildirimi ıskalardı
    // ("Pil moduna geçildi" + hemen "Bekleyen devam iptal edildi" gibi).
    void notify(const QString &tag, const QString &body,
                Urgency urgency = Urgency::Normal, int timeoutMs = 5000,
                const Actions &actions = {});
    void closeTag(const QString &tag);

signals:
    void actionInvoked(const QString &tag, const QString &actionKey);

private slots:
    void onActionInvoked(uint id, const QString &actionKey);
    void onClosed(uint id, uint reason);

protected:
    // Bildirim sunucusu yok ya da çağrı başarısız: tepsi balonu (varsa).
    // Sanal: testler tepsi yerine kaydeder.
    virtual void fallback(const QString &body, Urgency urgency, int timeoutMs);

private:
    void send(const QString &tag, const QString &body, Urgency urgency, int timeoutMs,
              const Actions &actions);
    void sendClose(uint id);

    struct Pending {              // uçuştaki Notify'dan sonra yapılacak iş
        enum class Kind { None, Notify, Close } kind = Kind::None;
        QString body;
        Urgency urgency = Urgency::Normal;
        int timeoutMs = 0;
        Actions actions;
    };

    QString m_service;
    QSystemTrayIcon *m_tray = nullptr;
    QHash<QString, uint> m_idByTag;        // sunucunun verdiği kimlikler
    QHash<QString, Pending> m_inFlight;    // Notify yanıtı beklenen etiketler
};
