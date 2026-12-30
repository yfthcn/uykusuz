// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Translator.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

namespace {

const QStringList kEmbeddedCodes = { QStringLiteral("tr"), QStringLiteral("en"),
                                     QStringLiteral("hu") };

}  // namespace

Translator &Translator::instance()
{
    static Translator t;
    return t;
}

Translator::Translator()
    : m_strings(pack(QStringLiteral("en")))
{
}

QMap<QString, QString> Translator::pack(const QString &code)
{
    QMap<QString, QString> out;
    if (!kEmbeddedCodes.contains(code))
        return out;
    QFile f(QStringLiteral(":/lang/%1.json").arg(code));
    if (!f.open(QIODevice::ReadOnly))
        return out;
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
        out.insert(it.key(), it.value().toString());
    return out;
}

QMap<QString, QString> Translator::withFallback(const QMap<QString, QString> &pack)
{
    QMap<QString, QString> out = Translator::pack(QStringLiteral("en"));
    out.insert(pack);
    return out;
}

void Translator::setLanguage(const QString &code)
{
    m_code = kEmbeddedCodes.contains(code) ? code : QStringLiteral("en");
    m_strings = withFallback(pack(m_code));
}

QString Translator::t(const QString &key) const
{
    return m_strings.value(key, key);
}

QList<QPair<QString, QString>> Translator::available() const
{
    QList<QPair<QString, QString>> out;
    for (const QString &c : kEmbeddedCodes)
        out.append({ c, pack(c).value(QStringLiteral("_name")) });
    return out;
}

QString Translator::bestMatch(const QStringList &uiLanguages, const QStringList &codes)
{
    for (QString lang : uiLanguages) {
        lang.replace(QLatin1Char('-'), QLatin1Char('_'));
        if (codes.contains(lang))
            return lang;                                    // "pt_BR"
        const QString base = lang.section(QLatin1Char('_'), 0, 0);
        if (codes.contains(base))
            return base;                                    // "hu_HU" -> "hu"
    }
    return QStringLiteral("en");
}

QString Translator::systemDefault() const
{
    return bestMatch(QLocale::system().uiLanguages(), kEmbeddedCodes);
}
