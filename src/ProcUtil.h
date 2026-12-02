#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>

// /proc tabanlı süreç yardımcıları (Linux).
namespace ProcUtil {

bool pidAlive(qint64 pid);

// /proc/<pid>/stat 22. alanı (starttime, saat tıkı). Okunamazsa -1.
// PID'ler geri dönüştürülür; bir sürecin kimliği (pid, starttime) çiftidir.
qint64 pidStartTime(qint64 pid);

// pid hâlâ yaşıyor VE başlangıç zamanı beklenenle aynı mı.
// startTime <= 0 (kimlik bilinmiyor) ise eşleşme YOKTUR.
bool pidMatches(qint64 pid, qint64 startTime);

bool nameRunning(const QString &name);   // yalnızca çağıranın kendi süreçleri
QStringList runningNames();   // kullanıcının süreçleri, benzersiz comm adları, sıralı
QStringList runningApps();    // yalnızca kurulu .desktop uygulamalarına karşılık gelenler
                              // (.desktop yoksa boş; geri düşüş çağıranda)

// Bir .desktop "Exec=" değerinden, çalışırken /proc'ta görünebilecek
// çalıştırılabilir tabanadlarını çıkarır (saf; test edilir).
//  - "env A=1 B=2 prog" -> prog (env ve atamalar atlanır)
//  - tırnaklı yol, %f/%U alan kodları
//  - "flatpak run ..." -> boş (sandbox içindeki süreç adı Exec'ten bilinemez)
//  - mutlak yol / PATH'teki ad symlink ise HEDEFİN adı da eklenir
//    (google-chrome-stable -> /opt/google/chrome/google-chrome)
QStringList execCandidates(const QString &execValue);

}  // namespace ProcUtil
