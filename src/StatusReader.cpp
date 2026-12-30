// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "StatusReader.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include "DBusAsync.h"
#include <QJsonArray>
#include <QJsonObject>

namespace {

// Varsayılan 25 sn'lik zaman aşımı yerine: CLI bunu bekler, GUI'nin async
// yolunda da panel bu kadar sonra "logind'e ulaşılamadı" der.
constexpr int kCallTimeoutMs = 2500;

QDBusMessage listInhibitorsCall()
{
    return QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("ListInhibitors"));
}

SystemStatus fromReply(const QDBusMessage &reply)
{
    SystemStatus s;
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return s;

    s.ok = true;
    const QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        Inhibitor i;
        arg.beginStructure();
        arg >> i.what >> i.who >> i.why >> i.mode >> i.uid >> i.pid;
        arg.endStructure();
        if (StatusReader::isRelevant(i.what, i.mode))
            s.inhibitors << i;
    }
    arg.endArray();
    return s;
}

}  // namespace

// Another program chose this text; the full value stays in status --json.
static QString shown(const QString &s)
{
    constexpr qsizetype kMax = 200;
    return s.size() > kMax ? s.left(kMax) + QStringLiteral("…") : s;
}

QString Inhibitor::displayLine() const
{
    // Biçimlendirme çeviriye tabi değildir; who/why dış kaynaklıdır ve
    // gösterim yerinde DÜZ METİN olarak ele alınır.
    if (why.isEmpty())
        return QStringLiteral("%1 → %2").arg(shown(who), what);
    return QStringLiteral("%1 → %2 (%3)").arg(shown(who), what, shown(why));
}

QJsonObject SystemStatus::toJson() const
{
    QJsonArray arr;
    for (const Inhibitor &i : inhibitors) {
        QJsonObject o;
        o.insert(QStringLiteral("who"), i.who);
        o.insert(QStringLiteral("what"), i.what);
        o.insert(QStringLiteral("why"), i.why);
        o.insert(QStringLiteral("mode"), i.mode);
        o.insert(QStringLiteral("uid"), static_cast<qint64>(i.uid));
        o.insert(QStringLiteral("pid"), static_cast<qint64>(i.pid));
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("logind"), ok);
    root.insert(QStringLiteral("inhibitors"), arr);
    return root;
}

namespace StatusReader {

bool isRelevant(const QString &what, const QString &mode)
{
    // "delay" kilitleri uykuyu yalnızca birkaç saniye geciktirir (ağ
    // yöneticileri vb.); "uyumuyor, neden?" sorusunun cevabı değildir.
    if (mode != QLatin1String("block"))
        return false;
    const QStringList parts = what.split(QLatin1Char(':'));
    return parts.contains(QLatin1String("sleep")) || parts.contains(QLatin1String("idle"));
}

SystemStatus read()
{
    return fromReply(QDBusConnection::systemBus().call(listInhibitorsCall(), QDBus::Block,
                                                       kCallTimeoutMs));
}

void readAsync(QObject *context, std::function<void(const SystemStatus &)> done)
{
    // Bağlantı yoksa (system bus olmayan ortam) geri çağrı yine olay
    // döngüsünden ve tam bir kez gelir — bkz. DBusAsync.
    DBusAsync::call(QDBusConnection::systemBus(), listInhibitorsCall(), kCallTimeoutMs,
                    context, [done = std::move(done)](const QDBusMessage &reply) {
        done(fromReply(reply));
    });
}

}  // namespace StatusReader
