// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TextSanitize.h"

namespace TextSanitize {

bool isBidiControl(char16_t u)
{
    return (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069) || u == 0x200e
        || u == 0x200f || u == 0x061c;
}

bool isControl(char16_t u)
{
    return u < 0x20 || u == 0x7f || (u >= 0x80 && u < 0xa0);
}

QString forTerminal(const QString &s)
{
    QString out;
    out.reserve(s.size());
    for (const QChar c : s) {
        if (c == QLatin1Char('\t')) {
            out.append(c);
            continue;
        }
        if (isControl(c.unicode()) || isBidiControl(c.unicode()))
            continue;
        out.append(c);
    }
    return out;
}

QByteArray escapeJsonControls(const QByteArray &json)
{
    QString out;
    const QString in = QString::fromUtf8(json);
    out.reserve(in.size());
    for (const QChar c : in) {
        const char16_t u = c.unicode();
        // C0 is already escaped inside strings; the raw '\n' left is layout.
        if ((u >= 0x7f && isControl(u)) || isBidiControl(u))
            out += QStringLiteral("\\u%1").arg(static_cast<uint>(u), 4, 16, QLatin1Char('0'));
        else
            out.append(c);
    }
    return out.toUtf8();
}

}  // namespace TextSanitize
