// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QString>

// Dışarıdan gelen (D-Bus, /proc) metnin güvenli gösterimi.
namespace TextSanitize {

// Terminale basılmadan önce kontrol karakterlerini at. Sekme korunur;
// ESC, CR, LF, diğer C0 ve C1 karakterleri terminal kaçış dizisi
// enjeksiyonuna açık olduğu için silinir; bidi kontrolleri (U+202A-202E,
// U+2066-2069, U+200E, U+200F, U+061C) gösterilen metni yeniden sıraladığı
// için silinir. logind'e inhibitor kaydeden herhangi bir süreç
// "who" alanını serbestçe belirleyebiliyor.
QString forTerminal(const QString &s);

// C0, DEL and C1 (U+0080-U+009F; U+009B is a one-character CSI). Shared with
// the language-pack test, which allows '\n' and '\t' itself.
bool isControl(char16_t u);

// U+202A-202E, U+2066-2069, U+200E, U+200F, U+061C: they reorder shown text.
bool isBidiControl(char16_t u);

// QJsonDocument::toJson output with DEL, C1 and bidi controls written as
// \uXXXX escapes (Qt escapes only C0). Still valid JSON with the same values:
// outside strings toJson writes only ASCII, so every hit is inside a string.
QByteArray escapeJsonControls(const QByteArray &json);

}  // namespace TextSanitize
