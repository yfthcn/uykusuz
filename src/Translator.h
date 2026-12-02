#pragma once

#include <QList>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

// JSON tabanlı çeviri.
//
// Only the embedded languages (:/lang/<code>.json: tr, en, hu) exist; no
// pack is read from outside the binary.
//
// TABAN İngilizce'dir: seçili dilde eksik ya da reddedilen anahtar en'e
// düşer. en aynı zamanda REFERANS'tır — geçerli anahtar kümesi ve her
// anahtarın yer tutucuları (%1, %2...) ondan gelir.
//
// Pack text is still validated before use (tools/check_lang.py applies the
// same rules in CI): unknown keys, placeholders that differ from the
// reference ('.arg()' would garble output), '<' (QLabel renders rich text)
// and control characters (terminal escape injection in the CLI) are rejected.
class Translator {
public:
    static constexpr int kFormat = 1;                 // bilinen en yeni paket biçimi
    static constexpr qint64 kMaxFileBytes = 256 * 1024;

    struct Pack {
        bool ok = false;
        QString error;
        QString name;                    // "_name"
        int format = 1;                  // "_format"
        QMap<QString, QString> strings;  // meta anahtarlar hariç
    };

    static Translator &instance();

    // Kurulu değilse ya da kod geçersizse en'e düşer; code() sonucu söyler.
    void setLanguage(const QString &code);
    QString t(const QString &key) const;
    QString code() const { return m_code; }

    // (code, display name) in embedded order: tr, en, hu.
    QList<QPair<QString, QString>> available() const;

    // İlk açılış dili: sistem dili kuruluysa o, değilse en.
    QString systemDefault() const;

    // ---- saf yardımcılar (testlenir) ----
    static Pack parsePack(const QByteArray &json);
    static Pack loadPackFile(const QString &path);
    static QMap<QString, QString> sanitize(const QMap<QString, QString> &reference,
                                           const QMap<QString, QString> &candidate,
                                           QStringList *rejected = nullptr);
    static QSet<int> placeholders(const QString &s);
    static QString bestMatch(const QStringList &uiLanguages, const QStringList &codes);
    static const QMap<QString, QString> &reference();   // gömülü en

private:
    Translator();
    static QString findFile(const QString &code);

    QMap<QString, QString> m_strings;
    QString m_code = QStringLiteral("en");
};

inline QString T(const QString &key) { return Translator::instance().t(key); }
