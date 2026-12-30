// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

// JSON tabanlı çeviri.
//
// Only the embedded languages (:/lang/<code>.json: tr, en, hu) exist; no
// pack is read from outside the binary, so their text is checked before it
// ships (TestTranslator, tools/check_lang.py), not at run time.
//
// TABAN İngilizce'dir: seçili dilde eksik anahtar en'e düşer.
class Translator {
public:
    static Translator &instance();

    // Any other code than an embedded one (also a path like "../x") falls
    // back to en; code() tells the result.
    void setLanguage(const QString &code);
    QString t(const QString &key) const;
    QString code() const { return m_code; }

    // (code, display name) in embedded order: tr, en, hu.
    QList<QPair<QString, QString>> available() const;

    // İlk açılış dili: sistem dili gömülüyse o, değilse en.
    QString systemDefault() const;

    // ---- saf yardımcılar (testlenir) ----
    // An embedded pack as it is, "_name" (display name) included; empty for
    // any other code.
    static QMap<QString, QString> pack(const QString &code);
    // English with the strings of `pack` on top.
    static QMap<QString, QString> withFallback(const QMap<QString, QString> &pack);
    static QString bestMatch(const QStringList &uiLanguages, const QStringList &codes);

private:
    Translator();

    QMap<QString, QString> m_strings;
    QString m_code = QStringLiteral("en");
};

inline QString T(const QString &key) { return Translator::instance().t(key); }
