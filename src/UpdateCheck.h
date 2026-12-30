// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QList>

class QNetworkAccessManager;

// GitHub Releases üzerinden sürüm DENETİMİ — indirme/kurma yapmaz.
//
// Neden yalnız denetim: Linux'ta kendini değiştiren binary hem güvenlik
// (imza doğrulaması yok) hem paketleme (apt/AUR/Flatpak dosyaların sahibidir)
// açısından yanlıştır. Bu sınıf yalnızca "yeni sürüm var" der, indirme
// bağlantısını gösterir; gerisi kullanıcının ve paket yöneticisinin işidir.
//
// Gizlilik: ağa YALNIZCA kullanıcı isterse çıkılır — Hakkında'daki buton ya
// da varsayılanı KAPALI olan "açılışta denetle" ayarı. CLI asla denetlemez.
class UpdateCheck : public QObject {
    Q_OBJECT
public:
    explicit UpdateCheck(QObject *parent = nullptr);

    // "v1.2.3" / "1.2.3" → {1,2,3}. Sayısal olmayan kuyruk ("-rc1") atılır.
    static QList<int> parseVersion(const QString &tag);
    // <0: a eski, 0: eşit, >0: a yeni. Eksik bileşen 0 sayılır (1.4 == 1.4.0).
    static int compareVersions(const QString &a, const QString &b);

    // "v1.2.3", isteğe bağlı "-rc1" / "+meta" kuyruğu. Etiket bildirime de
    // yazılır ve bildirim servisi işaretleme çizebilir: başka karakter geçmez.
    static bool isReleaseTag(const QString &tag);

    // API'den gelen html_url yalnızca https + github.com (veya alt alan adı)
    // ise aynen geçer; aksi hâlde depo releases sayfasına düşülür. Dönen
    // değer HTML'e yazılırken YİNE DE kaçışlanır (savunma katmanlıdır).
    static QString sanitizeReleaseUrl(const QString &url);

    void checkNow();

signals:
    void finished(bool newer, const QString &latestTag, const QString &htmlUrl);
    // Depoda henüz yayın yok (ya da depo henüz herkese açık değil): GitHub
    // bu durumda 404 döner. Bu bir hata DEĞİLDİR; "denetim başarısız"
    // denmemeli.
    void noRelease();
    void failed(const QString &error);

private:
    QNetworkAccessManager *m_nam = nullptr;
    bool m_busy = false;
};
