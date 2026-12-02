#include "Translator.h"
#include "LangCode.h"
#include "TextSanitize.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>

namespace {

const QString kEmbedded = QStringLiteral(":/lang");
const QStringList kEmbeddedCodes = { QStringLiteral("tr"), QStringLiteral("en"),
                                     QStringLiteral("hu") };

bool hasControlChars(const QString &s)
{
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        if (u == u'\n' || u == u'\t')
            continue;
        if (TextSanitize::isControl(u))
            return true;
    }
    return false;
}

}  // namespace

Translator &Translator::instance()
{
    static Translator t;
    return t;
}

Translator::Translator()
    : m_strings(reference())
{
}

const QMap<QString, QString> &Translator::reference()
{
    static const QMap<QString, QString> ref = [] {
        QFile f(kEmbedded + QStringLiteral("/en.json"));
        if (!f.open(QIODevice::ReadOnly))
            return QMap<QString, QString>();
        return parsePack(f.readAll()).strings;
    }();
    return ref;
}

Translator::Pack Translator::parsePack(const QByteArray &json)
{
    Pack p;
    if (json.size() > kMaxFileBytes) {
        p.error = QStringLiteral("too large");
        return p;
    }
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        p.error = QStringLiteral("not a JSON object");
        return p;
    }
    const QJsonObject obj = doc.object();
    p.format = obj.value(QStringLiteral("_format")).toInt(1);
    if (p.format < 1 || p.format > kFormat) {
        // Bilinmeyen (daha yeni) biçim: yarı anlayarak yüklemek yerine reddet.
        p.error = QStringLiteral("unsupported format %1").arg(p.format);
        return p;
    }
    p.name = obj.value(QStringLiteral("_name")).toString();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (it.key().startsWith(QLatin1Char('_')) || !it.value().isString())
            continue;
        p.strings.insert(it.key(), it.value().toString());
    }
    p.ok = true;
    return p;
}

Translator::Pack Translator::loadPackFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        Pack p;
        p.error = QStringLiteral("cannot open");
        return p;
    }
    // Boyut sınırı okumadan ÖNCE: dev bir dosya belleğe alınmaz.
    if (f.size() > kMaxFileBytes) {
        Pack p;
        p.error = QStringLiteral("too large");
        return p;
    }
    return parsePack(f.readAll());
}

QSet<int> Translator::placeholders(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("%(\\d+)"));
    QSet<int> out;
    auto it = re.globalMatch(s);
    while (it.hasNext())
        out.insert(it.next().captured(1).toInt());
    return out;
}

QMap<QString, QString> Translator::sanitize(const QMap<QString, QString> &reference,
                                            const QMap<QString, QString> &candidate,
                                            QStringList *rejected)
{
    QMap<QString, QString> out;
    for (auto it = candidate.cbegin(); it != candidate.cend(); ++it) {
        const QString &key = it.key();
        const QString &val = it.value();
        const bool ok = reference.contains(key)
            && !val.isEmpty()
            && !val.contains(QLatin1Char('<'))
            && !hasControlChars(val)
            && placeholders(val) == placeholders(reference.value(key));
        if (ok)
            out.insert(key, val);
        else if (rejected)
            *rejected << key;
    }
    return out;
}

QString Translator::findFile(const QString &code)
{
    const QString path = kEmbedded + QLatin1Char('/') + code + QStringLiteral(".json");
    return QFileInfo(path).isFile() ? path : QString();
}

void Translator::setLanguage(const QString &code)
{
    m_strings = reference();
    m_code = QStringLiteral("en");

    // The code goes straight into a path join; unvalidated,
    // "--lang ../../../x" would leave the resource directory.
    if (!LangCode::isValid(code) || code == QLatin1String("en"))
        return;

    const QString path = findFile(code);
    if (path.isEmpty())
        return;
    const Pack p = loadPackFile(path);
    if (!p.ok)
        return;

    const QMap<QString, QString> good = sanitize(reference(), p.strings);
    for (auto it = good.cbegin(); it != good.cend(); ++it)
        m_strings.insert(it.key(), it.value());
    m_code = code;
}

QString Translator::t(const QString &key) const
{
    return m_strings.value(key, key);
}

QList<QPair<QString, QString>> Translator::available() const
{
    QList<QPair<QString, QString>> out;
    for (const QString &c : kEmbeddedCodes) {
        const Pack p = loadPackFile(kEmbedded + QLatin1Char('/') + c + QStringLiteral(".json"));
        if (p.ok)
            out.append({ c, p.name.isEmpty() ? c : p.name });
    }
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
    QStringList codes;
    for (const auto &p : available())
        codes << p.first;
    return bestMatch(QLocale::system().uiLanguages(), codes);
}
