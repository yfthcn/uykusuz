// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QVariant>

// A small subset of TOML 1.0 for config.toml and state.toml: one flat level of
// `key = value` lines. Keys are bare (A-Z a-z 0-9 _ -), dotted keys such as
// `update.check` are kept as one name. Values: basic strings with the TOML
// escapes, literal strings, decimal integers (qint64) and booleans. Comments
// and blank lines are allowed. Anything else (tables, arrays, floats, dates,
// multi-line strings) is a parse error with its line number, never a guess.
// shortcut: no tables or arrays, upgrade to a TOML library if a setting ever
// needs one.
namespace FlatToml {

struct Entry {
    QString key;
    QVariant value;   // QString, qint64 or bool
};

struct Document {
    QList<Entry> entries;   // in file order
    int errorLine = 0;      // 1-based; 0 = parsed without error
    QString error;          // short English reason, for logs and tests

    bool ok() const { return errorLine == 0; }
};

Document parse(const QByteArray &utf8);

// One `key = value` line per entry; parse(serialize(e)) gives e back.
QByteArray serialize(const QList<Entry> &entries);

}  // namespace FlatToml
