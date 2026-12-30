// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCommandLineOption>
#include <QList>
#include <QStringList>

// CLI seçeneklerinin TEK tanımı. QCommandLineParser bundan kurulur ve
// ArgSplit değer alan seçenekleri bundan türetir.
//
// Neden: iki ayrı liste elle eş tutuluyordu. Parser'a eklenip ArgSplit'e
// eklenmeyen değerli bir seçeneğin değeri ilk pozisyonel (komut) sanılırdı:
// "run --yeni stop" çalışan GUI'ye STOP gönderirdi.
//
// Açıklamalar hiçbir yerde gösterilmez (yardım metni çeviri dosyasından
// gelir); yalnızca kaynakta okunurluk için kısa İngilizce tutulur.
struct CliOptions {
    QCommandLineOption forOpt { { "f", "for" }, "duration", "duration" };
    QCommandLineOption untilOpt { { "u", "until" }, "wall-clock time", "time" };
    QCommandLineOption pidOpt { { "p", "pid" }, "watch pid", "pid" };
    QCommandLineOption nameOpt { { "n", "name" }, "watch name", "name" };
    QCommandLineOption screenOpt { { "s", "screen" }, "also inhibit screen" };
    QCommandLineOption endOpt { { "e", "end" }, "suspend|hibernate|poweroff", "action" };
    QCommandLineOption battOpt { "battery-stop", "release on battery" };
    QCommandLineOption battResumeOpt { "battery-resume", "pause on battery, resume on AC" };
    QCommandLineOption warnOpt { "warn", "minutes before end action", "minutes", "2" };
    QCommandLineOption jsonOpt { "json", "machine-readable status" };
    QCommandLineOption langOpt { "lang", "language code", "code" };
    // --gui/--hidden yalnızca GUI yolunu seçer; CLI'de görülürse sessizce
    // kabul edilir ("uykusuz --hidden status" kullanım hatası değildir).
    QCommandLineOption guiOpt { "gui", "force GUI" };
    QCommandLineOption hiddenOpt { "hidden", "start in tray" };
    // uninstall
    QCommandLineOption yesOpt { "yes", "do not ask, delete settings too" };
    QCommandLineOption keepDataOpt { "keep-data", "do not ask, keep settings" };
    QCommandLineOption dryRunOpt { "dry-run", "only list what would be removed" };

    QList<QCommandLineOption> all() const;

    // Değer alan seçeneklerin komut satırı biçimleri: "-f", "--for", ...
    static const QStringList &valuedSwitches();
};
