#pragma once

#include <QString>
#include <QtGlobal>

// Test edilebilir saf süre ayrıştırma yardımcıları.
namespace TimeParse {

// Kabul edilen en uzun süre: 30 gün.
//
// Neden bir üst sınır var: süre milisaniyeye çevrilip zamanlayıcıya veriliyor.
// Sınırsız girdi hem qint64 çarpımını taşırır hem de "597 saat sonra kapat"
// gibi bir çağrının sessizce hataya dönüşmesine zemin hazırlar. 30 gün, bu
// aracın makul kullanımının çok üstünde ve her aritmetiğe rahatça sığıyor.
constexpr qint64 kMaxDurationSecs = 30LL * 24 * 3600;

// "90m", "2h", "3600" (eksiz=saniye) -> saniye. ok=false geçersizse.
// Taşan veya kMaxDurationSecs'i aşan girdiler geçersiz sayılır.
qint64 duration(const QString &v, bool *ok);

// "HH:mm" -> şimdiden o saate kadar saniye (geçmişse ertesi gün).
qint64 until(const QString &hhmm, bool *ok);

// Kalan süre için kısa, geçerli dilde metin: 60 sn altında "45 s", üstünde
// yukarı yuvarlanmış "~3 min". Uyarılar "~1 dk sonra" deyip 4 sn sonra
// kapatmasın diye saniye ayrımı yapılır.
QString approxLeft(qint64 secs);

}  // namespace TimeParse
