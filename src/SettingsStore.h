// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "FlatToml.h"

#include <QList>
#include <QString>
#include <QStringList>

// Kullanıcı tercihlerinin kalıcılığı. Two files, both flat TOML, owner-only
// (0600), written atomically and only when their content changes:
//  - config.toml: what the user chose (language, update check). Created on the
//    first change; a file that does not parse is reported and never
//    overwritten.
//  - state.toml: last-used values of the main window, written on quit.
// Paths come from PathRegistry.

// Last-used UI values (state.toml).
struct AppSettings {
    int mode = 0;                // 0=süresiz 1=süre 2=saate kadar 3=süreç
    int amount = 1;
    int unitIndex = 0;           // 0=saat 1=dakika
    QString until;               // "HH:mm"
    QString procName;
    bool screen = false;
    bool battery = false;
    int battThreshold = 0;       // release below this battery % (0=off)
    bool battResume = false;     // prize dönünce kaldığı yerden devam
    int endWarnMin = 2;          // yıkıcı eylemden önce uyarı (dk, 0=kapalı)
    int endActionIndex = 0;
};

namespace SettingsStore {

// User preferences (config.toml).
struct Config {
    QString lang;                                   // empty = follow the system
    QString updateCheck = QStringLiteral("off");    // "off" | "auto"
    QStringList autoApps;                           // awake while one of these runs
    bool broken = false;                            // did not parse: never written
    QList<FlatToml::Entry> unknown;                 // kept as they are on write
};

struct Issue {
    enum class Kind { Parse, UnknownKey, InvalidValue, Unreadable };
    Kind kind;
    QString path;
    int line = 0;    // Parse
    QString key;     // UnknownKey, InvalidValue
};

// One translated line for logs and notifications.
QString describe(const Issue &issue);

Config loadConfig(QList<Issue> *issues);
// false: the file is broken (left as it is) or could not be written.
bool saveConfig(const Config &c);

AppSettings loadState(QList<Issue> *issues);
bool saveState(const AppSettings &s);

}  // namespace SettingsStore
