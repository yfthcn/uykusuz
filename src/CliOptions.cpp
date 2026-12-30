// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CliOptions.h"

QList<QCommandLineOption> CliOptions::all() const
{
    return { forOpt, untilOpt, pidOpt, nameOpt, screenOpt, endOpt, battOpt,
             battResumeOpt, warnOpt, jsonOpt, langOpt, guiOpt, hiddenOpt, yesOpt, keepDataOpt, dryRunOpt };
}

const QStringList &CliOptions::valuedSwitches()
{
    static const QStringList switches = [] {
        QStringList out;
        for (const QCommandLineOption &o : CliOptions().all()) {
            if (o.valueName().isEmpty())
                continue;
            for (const QString &n : o.names())
                out << (n.size() == 1 ? QStringLiteral("-") : QStringLiteral("--")) + n;
        }
        return out;
    }();
    return switches;
}
