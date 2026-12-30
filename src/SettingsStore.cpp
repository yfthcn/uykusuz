// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SettingsStore.h"

#include "PathRegistry.h"
#include "Translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <limits>

namespace SettingsStore {

namespace {

const QString kLang = QStringLiteral("lang");
const QString kUpdateCheck = QStringLiteral("update.check");
// One comma-separated string: FlatToml has no arrays.
const QString kAutoApps = QStringLiteral("auto.apps");

constexpr QFileDevice::Permissions kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

// Reads and parses one file. Absent file: empty document, no issue.
FlatToml::Document readDocument(const QString &path, QList<Issue> *issues, bool *ok)
{
    *ok = true;
    QFile f(path);
    if (!f.exists())
        return {};
    if (!f.open(QIODevice::ReadOnly)) {
        *ok = false;
        if (issues)
            issues->append({ Issue::Kind::Unreadable, path, 0, {} });
        return {};
    }
    FlatToml::Document d = FlatToml::parse(f.readAll());
    if (!d.ok()) {
        *ok = false;
        if (issues)
            issues->append({ Issue::Kind::Parse, path, d.errorLine, {} });
    }
    return d;
}

// Atomic (temp file + rename), owner-only, and skipped when the content on
// disk is already the same.
bool writeIfChanged(const QString &path, const QByteArray &body)
{
    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == body) {
        current.close();
        return QFile::setPermissions(path, kOwnerOnly);
    }
    current.close();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    // Set on the temporary file before the rename: the file is never
    // readable by others, not even for a moment.
    if (!f.setPermissions(kOwnerOnly) || f.write(body) != body.size())
        return false;
    return f.commit();
}

void invalid(QList<Issue> *issues, const QString &path, const QString &key)
{
    if (issues)
        issues->append({ Issue::Kind::InvalidValue, path, 0, key });
}

}  // namespace

QString describe(const Issue &issue)
{
    switch (issue.kind) {
    case Issue::Kind::Parse:
        return T("settings_parse_error").arg(issue.path).arg(issue.line);
    case Issue::Kind::UnknownKey:
        return T("settings_unknown_key").arg(issue.path, issue.key);
    case Issue::Kind::InvalidValue:
        return T("settings_invalid_value").arg(issue.path, issue.key);
    case Issue::Kind::Unreadable:
        return T("settings_unreadable").arg(issue.path);
    }
    return {};
}

Config loadConfig(QList<Issue> *issues)
{
    const QString path = PathRegistry::path(PathRegistry::Kind::ConfigFile);
    bool ok = true;
    const FlatToml::Document d = readDocument(path, issues, &ok);
    Config c;
    if (!ok) {
        c.broken = true;
        return c;
    }
    for (const FlatToml::Entry &e : d.entries) {
        if (e.key == kLang) {
            if (e.value.typeId() == QMetaType::QString && !e.value.toString().isEmpty())
                c.lang = e.value.toString();
            else
                invalid(issues, path, e.key);
        } else if (e.key == kUpdateCheck) {
            const QString v = e.value.typeId() == QMetaType::QString ? e.value.toString() : QString();
            if (v == QLatin1String("off") || v == QLatin1String("auto"))
                c.updateCheck = v;
            else
                invalid(issues, path, e.key);
        } else if (e.key == kAutoApps) {
            if (e.value.typeId() != QMetaType::QString) {
                invalid(issues, path, e.key);
                continue;
            }
            const QStringList names = e.value.toString().split(QLatin1Char(','));
            for (const QString &n : names) {
                const QString name = n.trimmed();
                if (!name.isEmpty() && !c.autoApps.contains(name))
                    c.autoApps.append(name);
            }
        } else {
            c.unknown.append(e);
            if (issues)
                issues->append({ Issue::Kind::UnknownKey, path, 0, e.key });
        }
    }
    return c;
}

bool saveConfig(const Config &c)
{
    if (c.broken)
        return false;
    QList<FlatToml::Entry> out;
    if (!c.lang.isEmpty())
        out.append({ kLang, c.lang });
    out.append({ kUpdateCheck, c.updateCheck });
    if (!c.autoApps.isEmpty())
        out.append({ kAutoApps, c.autoApps.join(QLatin1Char(',')) });
    out.append(c.unknown);
    return writeIfChanged(PathRegistry::path(PathRegistry::Kind::ConfigFile),
                          FlatToml::serialize(out));
}

AppSettings loadState(QList<Issue> *issues)
{
    const QString path = PathRegistry::path(PathRegistry::Kind::StateFile);
    bool ok = true;
    const FlatToml::Document d = readDocument(path, issues, &ok);
    AppSettings a;
    for (const FlatToml::Entry &e : d.entries) {
        const bool isInt = e.value.typeId() == QMetaType::LongLong;
        const bool isBool = e.value.typeId() == QMetaType::Bool;
        const bool isText = e.value.typeId() == QMetaType::QString;
        const qint64 n = e.value.toLongLong();
        // Choice indexes (radio/combobox) fall back to the default when out of
        // range: a broken end-action index must not round to "power off".
        const auto choice = [&](int count, int *out) {
            if (isInt && n >= 0 && n < count)
                *out = static_cast<int>(n);
            else
                invalid(issues, path, e.key);
        };
        // Numbers are clamped to the range of their spin box.
        const auto bounded = [&](qint64 lo, qint64 hi, int *out) {
            if (isInt)
                *out = static_cast<int>(qBound(lo, n, hi));
            else
                invalid(issues, path, e.key);
        };
        const auto flag = [&](bool *out) {
            if (isBool)
                *out = e.value.toBool();
            else
                invalid(issues, path, e.key);
        };
        const auto text = [&](QString *out) {
            if (isText)
                *out = e.value.toString();
            else
                invalid(issues, path, e.key);
        };
        if (e.key == QLatin1String("mode")) choice(4, &a.mode);
        else if (e.key == QLatin1String("amount")) bounded(1, std::numeric_limits<int>::max(), &a.amount);
        else if (e.key == QLatin1String("unit_index")) choice(2, &a.unitIndex);
        else if (e.key == QLatin1String("until")) text(&a.until);
        else if (e.key == QLatin1String("process")) text(&a.procName);
        else if (e.key == QLatin1String("screen")) flag(&a.screen);
        else if (e.key == QLatin1String("battery")) flag(&a.battery);
        else if (e.key == QLatin1String("battery_threshold")) bounded(0, 100, &a.battThreshold);
        else if (e.key == QLatin1String("battery_resume")) flag(&a.battResume);
        else if (e.key == QLatin1String("end_warn_min")) bounded(0, 60, &a.endWarnMin);
        else if (e.key == QLatin1String("end_action")) choice(4, &a.endActionIndex);
        else if (issues) issues->append({ Issue::Kind::UnknownKey, path, 0, e.key });
    }
    return a;
}

bool saveState(const AppSettings &a)
{
    // state.toml belongs to the app, not the user: a broken one is replaced.
    const QList<FlatToml::Entry> out = {
        { QStringLiteral("mode"), qint64(a.mode) },
        { QStringLiteral("amount"), qint64(a.amount) },
        { QStringLiteral("unit_index"), qint64(a.unitIndex) },
        { QStringLiteral("until"), a.until },
        { QStringLiteral("process"), a.procName },
        { QStringLiteral("screen"), a.screen },
        { QStringLiteral("battery"), a.battery },
        { QStringLiteral("battery_threshold"), qint64(a.battThreshold) },
        { QStringLiteral("battery_resume"), a.battResume },
        { QStringLiteral("end_warn_min"), qint64(a.endWarnMin) },
        { QStringLiteral("end_action"), qint64(a.endActionIndex) },
    };
    return writeIfChanged(PathRegistry::path(PathRegistry::Kind::StateFile),
                          FlatToml::serialize(out));
}

}  // namespace SettingsStore
