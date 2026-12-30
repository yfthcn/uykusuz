// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ArgSplit.h"
#include "CliOptions.h"

namespace {

// Değer alan seçenekler parser'ın kendi tablosundan türetilir (tek kaynak).
bool takesValue(const QString &opt)
{
    return CliOptions::valuedSwitches().contains(opt);
}

}  // namespace

namespace ArgSplit {

Result split(const QStringList &args)
{
    Result r;
    const qsizetype sep = args.indexOf(QStringLiteral("--"));
    if (sep < 0) {
        r.before = args;
        return r;
    }
    r.before = args.mid(0, sep);
    r.after = args.mid(sep + 1);
    return r;
}

CliView view(const QStringList &beforeArgs)
{
    CliView v;
    for (qsizetype i = 0; i < beforeArgs.size(); ++i) {
        const QString &a = beforeArgs.at(i);
        if (a.startsWith(QLatin1Char('-')) && a.size() > 1) {
            // "--opt=deger": değer token'ın içinde, sonraki token atlanmaz.
            const qsizetype eq = a.indexOf(QLatin1Char('='));
            const QString opt = eq > 0 ? a.left(eq) : a;
            v.options << opt;
            if (eq < 0 && takesValue(opt))
                ++i;                       // değeri atla — pozisyonel değildir
            continue;
        }
        if (v.command.isEmpty())
            v.command = a;
        // Diğer pozisyoneller burada sınıflandırılmaz; doğrulamayı
        // QCommandLineParser sonrası runCli yapar.
    }
    return v;
}

}  // namespace ArgSplit
