// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>

// /proc tabanlı süreç yardımcıları (Linux).
namespace ProcUtil {

// /proc/<pid>/stat 22. alanı (starttime, saat tıkı). Okunamazsa -1; süreç
// bitmiş ama üst süreci onu henüz toplamamışsa (zombi) da -1.
// PID'ler geri dönüştürülür; bir sürecin kimliği (pid, starttime) çiftidir.
qint64 pidStartTime(qint64 pid);

// pid hâlâ yaşıyor VE başlangıç zamanı beklenenle aynı mı.
// startTime <= 0 (kimlik bilinmiyor) ise eşleşme YOKTUR.
bool pidMatches(qint64 pid, qint64 startTime);

bool nameRunning(const QString &name);   // yalnızca çağıranın kendi süreçleri
// The first entry of names (list order) that runs, in one /proc scan with the
// same matching as nameRunning; empty if none runs.
QString firstRunning(const QStringList &names);
QStringList runningNames();   // kullanıcının süreçleri, benzersiz comm adları, sıralı
QStringList runningApps();    // yalnızca kurulu .desktop uygulamalarına karşılık gelenler
                              // (.desktop yoksa boş; geri düşüş çağıranda)

// Listede gösterilecek ad: dosya adı sürüm numarasıysa (Claude Code:
// .../claude/versions/2.1.358) comm; güncellemede değişen ad kaydedilmesin.
QString listName(const QString &exeBase, const QString &comm);

// Bir .desktop "Exec=" değerinden, çalışırken /proc'ta görünebilecek
// çalıştırılabilir tabanadlarını çıkarır (saf; test edilir).
//  - "env A=1 B=2 prog" -> prog (env ve atamalar atlanır)
//  - tırnaklı yol, %f/%U alan kodları
//  - "flatpak run ..." -> boş (sandbox içindeki süreç adı Exec'ten bilinemez)
//  - mutlak yol / PATH'teki ad symlink ise HEDEFİN adı da eklenir
//    (google-chrome-stable -> /opt/google/chrome/google-chrome)
QStringList execCandidates(const QString &execValue);

}  // namespace ProcUtil
