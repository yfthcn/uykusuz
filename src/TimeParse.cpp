#include "TimeParse.h"
#include "Translator.h"

#include <QTime>
#include <QDateTime>

#include <limits>

namespace TimeParse {

qint64 duration(const QString &v, bool *ok)
{
    const auto fail = [ok]() -> qint64 { if (ok) *ok = false; return 0; };
    const auto pass = [ok](qint64 secs) -> qint64 { if (ok) *ok = true; return secs; };

    if (v.isEmpty())
        return fail();

    const QChar last = v.back();
    QString num = v;
    qint64 mult = 1;
    if (last == QLatin1Char('m'))      { mult = 60;   num.chop(1); }
    else if (last == QLatin1Char('h')) { mult = 3600; num.chop(1); }
    else if (last == QLatin1Char('s')) {              num.chop(1); }

    bool n = false;
    const qint64 val = num.toLongLong(&n);
    // 0 kabul edilmez: "--for 0" sessizce süresiz moda dönüşüyordu; kullanıcı
    // muhtemelen yazım hatası yaptı, açıkça reddetmek daha dürüst.
    if (!n || val <= 0)
        return fail();

    // Çarpmadan ÖNCE taşma kontrolü: val * mult işaretli taşması UB'dir,
    // -O3 altında derleyici sonradan yapılan bir kontrolü elemekte serbesttir.
    if (val > std::numeric_limits<qint64>::max() / mult)
        return fail();

    const qint64 secs = val * mult;
    if (secs > kMaxDurationSecs)
        return fail();

    return pass(secs);
}

qint64 until(const QString &hhmm, bool *ok)
{
    // Hem "08:30" hem "8:30" kabul edilir; yardım metni HH:mm der ama tek
    // haneli saat yazan kullanıcıyı reddetmek gereksiz sürtünme.
    QTime t = QTime::fromString(hhmm, QStringLiteral("HH:mm"));
    if (!t.isValid())
        t = QTime::fromString(hhmm, QStringLiteral("H:mm"));
    if (!t.isValid()) {
        if (ok) *ok = false;
        return 0;
    }
    if (ok) *ok = true;
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime target(now.date(), t);
    if (target <= now)
        target = target.addDays(1);
    return now.secsTo(target);
}

QString approxLeft(qint64 secs)
{
    if (secs < 60)
        return T("dur_secs").arg(secs > 0 ? secs : 0);
    return T("dur_mins").arg((secs + 59) / 60);
}

}  // namespace TimeParse
