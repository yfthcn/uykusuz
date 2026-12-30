// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDateTime>
#include <QString>
#include <QtTypes>

#include <optional>

// Test edilebilir saf süre ayrıştırma yardımcıları.
namespace TimeParse {

// Kabul edilen en uzun süre: 30 gün.
//
// Neden bir üst sınır var: süre milisaniyeye çevrilip zamanlayıcıya veriliyor.
// Sınırsız girdi hem qint64 çarpımını taşırır hem de "597 saat sonra kapat"
// gibi bir çağrının sessizce hataya dönüşmesine zemin hazırlar. 30 gün, bu
// aracın makul kullanımının çok üstünde ve her aritmetiğe rahatça sığıyor.
constexpr qint64 kMaxDurationSecs = 30LL * 24 * 3600;

// "90m", "2h", "3600" (eksiz=saniye) -> saniye; geçersizse boş.
// Taşan veya kMaxDurationSecs'i aşan girdiler geçersiz sayılır.
std::optional<qint64> duration(const QString &v);

// Seconds from now to the next time the clock shows `time`: rounded up, so
// never early and never 0 (0 means "indefinite" to InhibitorController).
// Exactly at `time` it is a whole day.
qint64 secsUntil(const QDateTime &now, QTime time);

// "HH:mm" -> şimdiden o saate kadar saniye (geçmişse ertesi gün); geçersizse boş.
std::optional<qint64> until(const QString &hhmm);

// Kalan süre için kısa, geçerli dilde metin: 60 sn altında "45 s", üstünde
// yukarı yuvarlanmış "~3 min". Uyarılar "~1 dk sonra" deyip 4 sn sonra
// kapatmasın diye saniye ayrımı yapılır.
QString approxLeft(qint64 secs);

}  // namespace TimeParse
