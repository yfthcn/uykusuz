// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>

#include <functional>

class QJsonObject;
class QObject;

// Uykuyu/ekranı şu an kimin engellediğinin canlı listesi (logind
// ListInhibitors). Masaüstünden bağımsızdır: KDE, GNOME, XFCE aynı veriyi
// verir.
//
// Neden yalnızca bu: masaüstünün kendi güç/kilit AYARLARINI dosyadan okumak
// her masaüstü ve sürüm için ayrı bir şemayı kovalamak demekti (Plasma 5→6
// geçişinde powerdevil şeması değişti ve panel sessizce "Varsayılan" yazmaya
// başladı). Ayarların sahibi masaüstüdür; panel ayar sayfasını açan butonlar
// sunar, kopyasını göstermez.
struct Inhibitor {
    QString who;    // dış kaynaklı (kaydeden süreç belirler) → düz metin
    QString what;   // "sleep:idle:..."
    QString why;
    QString mode;   // "block" | "delay"
    uint uid = 0;
    uint pid = 0;

    QString displayLine() const;   // "who → what (why)" — düz metin
};

struct SystemStatus {
    bool ok = false;               // logind yanıt verdi mi
    QList<Inhibitor> inhibitors;   // yalnız "block" + sleep/idle

    // Makine tarafından okunur biçim (status --json). Anahtarlar SABİT
    // İngilizce'dir: script'ler kullanıcının diline göre kırılmamalı.
    QJsonObject toJson() const;
};

namespace StatusReader {
// Bloklayarak okur (CLI: tek seferlik, arayüz yok).
SystemStatus read();
// Bloklamadan okur (GUI paneli). done her durumda — yanıt, hata, zaman
// aşımı — TAM BİR KEZ ve olay döngüsünden çağrılır; context yok edilirse
// hiç çağrılmaz.
void readAsync(QObject *context, std::function<void(const SystemStatus &)> done);

// logind kaydını gösterilecekler arasına alır mı (saf, test edilebilir).
bool isRelevant(const QString &what, const QString &mode);
}
