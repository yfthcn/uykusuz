// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FlatToml.h"

#include <QSet>
#include <QStringDecoder>

namespace FlatToml {

namespace {

bool isBareKeyChar(QChar c)
{
    const char16_t u = c.unicode();
    return (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')
        || u == '_' || u == '-';
}

bool isSpace(QChar c) { return c == QLatin1Char(' ') || c == QLatin1Char('\t'); }

// Reads one line from position `i`: a cursor plus the error it hit.
class LineParser {
public:
    explicit LineParser(const QString &line) : m_s(line) {}

    // Empty line or comment only: true and no entry.
    bool blank()
    {
        skipSpace();
        return atEnd() || peek() == QLatin1Char('#');
    }

    bool key(QString *out)
    {
        const qsizetype start = m_i;
        bool partHasChars = false;
        while (!atEnd()) {
            const QChar c = peek();
            if (isBareKeyChar(c)) {
                partHasChars = true;
            } else if (c == QLatin1Char('.')) {
                if (!partHasChars)
                    return fail(QStringLiteral("empty part in dotted key"));
                partHasChars = false;
            } else {
                break;
            }
            ++m_i;
        }
        if (m_i == start)
            return fail(peek() == QLatin1Char('[') ? QStringLiteral("tables are not supported")
                                                   : QStringLiteral("expected a bare key"));
        if (!partHasChars)
            return fail(QStringLiteral("empty part in dotted key"));
        *out = m_s.mid(start, m_i - start);
        return true;
    }

    bool equals()
    {
        skipSpace();
        if (atEnd() || peek() != QLatin1Char('='))
            return fail(QStringLiteral("expected '=' after the key"));
        ++m_i;
        skipSpace();
        return true;
    }

    bool value(QVariant *out)
    {
        if (atEnd() || peek() == QLatin1Char('#'))
            return fail(QStringLiteral("missing value"));
        const QChar c = peek();
        if (c == QLatin1Char('"'))
            return basicString(out);
        if (c == QLatin1Char('\''))
            return literalString(out);
        if (m_s.mid(m_i, 4) == QLatin1String("true") && wordEndsAt(m_i + 4)) {
            m_i += 4;
            *out = true;
            return true;
        }
        if (m_s.mid(m_i, 5) == QLatin1String("false") && wordEndsAt(m_i + 5)) {
            m_i += 5;
            *out = false;
            return true;
        }
        return integer(out);
    }

    bool end()
    {
        skipSpace();
        if (atEnd() || peek() == QLatin1Char('#'))
            return true;
        return fail(QStringLiteral("unexpected text after the value"));
    }

    QString error() const { return m_error; }

private:
    bool atEnd() const { return m_i >= m_s.size(); }
    QChar peek() const { return m_s.at(m_i); }
    void skipSpace()
    {
        while (!atEnd() && isSpace(peek()))
            ++m_i;
    }
    bool wordEndsAt(qsizetype pos) const
    {
        return pos >= m_s.size() || isSpace(m_s.at(pos)) || m_s.at(pos) == QLatin1Char('#');
    }
    bool fail(const QString &why)
    {
        m_error = why;
        return false;
    }

    bool basicString(QVariant *out)
    {
        if (m_s.mid(m_i, 3) == QLatin1String("\"\"\""))
            return fail(QStringLiteral("multi-line strings are not supported"));
        ++m_i;   // opening quote
        QString v;
        while (true) {
            if (atEnd())
                return fail(QStringLiteral("unterminated string"));
            const QChar c = peek();
            ++m_i;
            if (c == QLatin1Char('"'))
                break;
            if (c == QLatin1Char('\\')) {
                if (!escape(&v))
                    return false;
                continue;
            }
            const char16_t u = c.unicode();
            if ((u < 0x20 && u != '\t') || u == 0x7F)
                return fail(QStringLiteral("control character in string"));
            v.append(c);
        }
        *out = v;
        return true;
    }

    bool escape(QString *v)
    {
        if (atEnd())
            return fail(QStringLiteral("unterminated string"));
        const QChar e = peek();
        ++m_i;
        switch (e.unicode()) {
        case 'b': v->append(QChar(0x08)); return true;
        case 't': v->append(QLatin1Char('\t')); return true;
        case 'n': v->append(QLatin1Char('\n')); return true;
        case 'f': v->append(QChar(0x0C)); return true;
        case 'r': v->append(QLatin1Char('\r')); return true;
        case '"': v->append(QLatin1Char('"')); return true;
        case '\\': v->append(QLatin1Char('\\')); return true;
        case 'u': return unicodeEscape(4, v);
        case 'U': return unicodeEscape(8, v);
        default: return fail(QStringLiteral("invalid escape sequence"));
        }
    }

    bool unicodeEscape(int digits, QString *v)
    {
        const QString hex = m_s.mid(m_i, digits);
        bool ok = hex.size() == digits;
        for (const QChar h : hex) {
            const char16_t u = h.unicode();
            ok = ok && ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'));
        }
        const uint code = ok ? hex.toUInt(&ok, 16) : 0;
        // TOML: any Unicode scalar value, i.e. no surrogates and <= U+10FFFF.
        if (!ok || (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF)
            return fail(QStringLiteral("invalid unicode escape"));
        m_i += digits;
        const char32_t c32 = code;
        v->append(QString::fromUcs4(&c32, 1));
        return true;
    }

    bool literalString(QVariant *out)
    {
        if (m_s.mid(m_i, 3) == QLatin1String("'''"))
            return fail(QStringLiteral("multi-line strings are not supported"));
        ++m_i;
        const qsizetype close = m_s.indexOf(QLatin1Char('\''), m_i);
        if (close < 0)
            return fail(QStringLiteral("unterminated string"));
        const QString v = m_s.mid(m_i, close - m_i);
        for (const QChar c : v) {
            const char16_t u = c.unicode();
            if ((u < 0x20 && u != '\t') || u == 0x7F)
                return fail(QStringLiteral("control character in string"));
        }
        m_i = close + 1;
        *out = v;
        return true;
    }

    bool integer(QVariant *out)
    {
        const qsizetype start = m_i;
        if (!atEnd() && (peek() == QLatin1Char('+') || peek() == QLatin1Char('-')))
            ++m_i;
        const qsizetype digitsStart = m_i;
        while (!atEnd() && peek().unicode() >= '0' && peek().unicode() <= '9')
            ++m_i;
        const qsizetype digits = m_i - digitsStart;
        if (digits == 0 || !wordEndsAt(m_i))
            return fail(QStringLiteral("unsupported value (string, integer or boolean expected)"));
        if (digits > 1 && m_s.at(digitsStart) == QLatin1Char('0'))
            return fail(QStringLiteral("leading zeros are not allowed"));
        bool ok = false;
        const qint64 n = m_s.mid(start, m_i - start).toLongLong(&ok);
        if (!ok)
            return fail(QStringLiteral("integer out of range"));
        *out = n;
        return true;
    }

    const QString &m_s;
    qsizetype m_i = 0;
    QString m_error;
};

QString quoted(const QString &s)
{
    QString out = QStringLiteral("\"");
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        switch (u) {
        case '"': out += QLatin1String("\\\""); break;
        case '\\': out += QLatin1String("\\\\"); break;
        case '\b': out += QLatin1String("\\b"); break;
        case '\t': out += QLatin1String("\\t"); break;
        case '\n': out += QLatin1String("\\n"); break;
        case '\f': out += QLatin1String("\\f"); break;
        case '\r': out += QLatin1String("\\r"); break;
        default:
            if (u < 0x20 || u == 0x7F)
                out += QStringLiteral("\\u%1").arg(static_cast<uint>(u), 4, 16, QLatin1Char('0'));
            else
                out += c;
        }
    }
    out += QLatin1Char('"');
    return out;
}

}  // namespace

Document parse(const QByteArray &utf8)
{
    Document doc;
    QStringDecoder decode(QStringDecoder::Utf8);
    const QString text = decode(utf8);
    if (decode.hasError()) {
        // Report the first line that holds the bad byte sequence.
        int line = 1;
        for (const QByteArray &l : utf8.split('\n')) {
            QStringDecoder d(QStringDecoder::Utf8);
            (void)QString(d(l));
            if (d.hasError())
                break;
            ++line;
        }
        doc.errorLine = line;
        doc.error = QStringLiteral("invalid UTF-8");
        return doc;
    }

    QSet<QString> seen;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (qsizetype n = 0; n < lines.size(); ++n) {
        QString line = lines.at(n);
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        LineParser p(line);
        if (p.blank())
            continue;
        Entry e;
        const bool ok = p.key(&e.key) && p.equals() && p.value(&e.value) && p.end();
        QString why = p.error();
        if (ok && seen.contains(e.key))
            why = QStringLiteral("duplicate key");
        if (!why.isEmpty()) {
            doc.entries.clear();
            doc.errorLine = static_cast<int>(n + 1);
            doc.error = why;
            return doc;
        }
        seen.insert(e.key);
        doc.entries.append(e);
    }
    return doc;
}

QByteArray serialize(const QList<Entry> &entries)
{
    QString out;
    for (const Entry &e : entries) {
        out += e.key + QStringLiteral(" = ");
        if (e.value.typeId() == QMetaType::Bool)
            out += e.value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        else if (e.value.typeId() == QMetaType::LongLong)
            out += QString::number(e.value.toLongLong());
        else
            out += quoted(e.value.toString());
        out += QLatin1Char('\n');
    }
    return out.toUtf8();
}

}  // namespace FlatToml
