// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProcUtil.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <unistd.h>
#include <sys/types.h>

namespace ProcUtil {

qint64 pidStartTime(qint64 pid)
{
    if (pid <= 0)
        return -1;
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QString line = QString::fromUtf8(f.readAll());

    // comm alanı (2. alan) parantez içindedir ve boşluk/parantez içerebilir;
    // bu yüzden SON ')' karakterinden sonrası ayrıştırılır.
    const qsizetype close = line.lastIndexOf(QLatin1Char(')'));
    if (close < 0)
        return -1;
    const QStringList rest =
        line.mid(close + 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);

    // rest[0] = 3. alan (state) olduğundan 20. alan (num_threads) => rest[17],
    // 22. alan (starttime) => rest[19].
    constexpr qsizetype kThreadsIndex = 17;
    constexpr qsizetype kStartTimeIndex = 19;
    if (rest.size() <= kStartTimeIndex)
        return -1;
    // Bitmiş süreç: üst süreci toplayana kadar /proc girdisi durur. Yalnız ana
    // iş parçacığı bitmişse durum yine Z'dir ama program çalışıyordur.
    if (QStringLiteral("ZXx").contains(rest.at(0)) && rest.at(kThreadsIndex).toInt() <= 1)
        return -1;
    bool ok = false;
    const qint64 st = rest.at(kStartTimeIndex).toLongLong(&ok);
    return ok ? st : -1;
}

bool pidMatches(qint64 pid, qint64 startTime)
{
    // Kimlik BİLİNMİYORSA eşleşme YOKTUR. Eskiden startTime alınamadığında
    // "PID yaşıyor" yeterli sayılıyordu; izlenen süreç tam kayıt anında ölüp
    // PID'si geri dönüştürülürse oturum yabancı bir sürece kilitlenirdi.
    // Bilinmeyen kimliği "bitti" saymak, en kötü ihtimalle erken bırakmadır —
    // sonsuza dek yanlış süreci izlemekten her zaman daha güvenlidir.
    if (startTime <= 0)
        return false;
    return pidStartTime(pid) == startTime;
}

static QString commOf(const QString &pidDir)
{
    QFile f("/proc/" + pidDir + "/comm");
    if (f.open(QIODevice::ReadOnly))
        return QString::fromUtf8(f.readAll()).trimmed();
    return {};
}

// /proc/<pid>/exe ya da cmdline[0] tabanadı (comm 15 karakterle kesildiği için daha güvenilir)
static QString exeBaseOf(const QString &pidDir)
{
    QString t = QFileInfo("/proc/" + pidDir + "/exe").symLinkTarget();
    // Çalışırken silinen/güncellenen ikilide çekirdek hedefe " (deleted)"
    // ekler (paket güncellemesinden sonra her uzun ömürlü uygulama).
    static const QString kDeleted = QStringLiteral(" (deleted)");
    if (t.endsWith(kDeleted))
        t.chop(kDeleted.size());
    if (!t.isEmpty())
        return QFileInfo(t).fileName();
    QFile f("/proc/" + pidDir + "/cmdline");
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray b = f.readAll();
        const qsizetype z = b.indexOf('\0');
        const QString first = QString::fromUtf8(z < 0 ? b : b.left(z));
        if (!first.isEmpty())
            return QFileInfo(first).fileName();
    }
    return {};
}

// Çağıranın KENDİ süreçlerini gezer; fn(pidDir) true dönerse tarama durur.
// Üç tarama (nameRunning, runningNames, runningApps) eskiden aynı döngüyü
// ayrı ayrı yazıyordu. Sınır ortaktır: başka kullanıcının süreci sayılsaydı
// "--name firefox" onun firefox'u yüzünden makineyi uyanık tutar ve o
// kullanıcının süreç adlarını sızdırırdı. QDirIterator sıralamaz (entryList
// varsayılanı ada göre sıralamaydı; sonuç zaten kümeye giriyordu).
template <typename Fn>
static void forEachOwnProcess(Fn &&fn)
{
    const uid_t me = ::getuid();
    QDirIterator it(QStringLiteral("/proc"), QDir::Dirs | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        it.next();
        const QString d = it.fileName();
        bool num = false;
        d.toUInt(&num);
        if (!num || it.fileInfo().ownerId() != me)
            continue;
        if (fn(d))
            return;
    }
}

static QStringList sortedList(const QSet<QString> &set)
{
    QStringList out(set.begin(), set.end());
    out.sort(Qt::CaseInsensitive);
    return out;
}

bool nameRunning(const QString &name)
{
    return !firstRunning({ name }).isEmpty();
}

QString firstRunning(const QStringList &names)
{
    qsizetype best = names.size();
    forEachOwnProcess([&](const QString &d) {
        const QString comm = commOf(d);
        const QString exe = exeBaseOf(d);
        // Only entries before the best match so far can improve it.
        for (qsizetype i = 0; i < best; ++i) {
            if (names.at(i) == comm || names.at(i) == exe) {
                // One extra read, only on a match: a zombie keeps its comm.
                if (pidStartTime(d.toLongLong()) > 0)
                    best = i;
                break;
            }
        }
        return best == 0;                  // ilk eşleşmede dur
    });
    return best < names.size() ? names.at(best) : QString();
}

QStringList runningNames()
{
    QSet<QString> names;
    forEachOwnProcess([&](const QString &d) {
        const QString c = commOf(d);
        if (!c.isEmpty())
            names.insert(c);
        return false;
    });
    return sortedList(names);
}

QStringList execCandidates(const QString &execValue)
{
    // Basit kabuk benzeri bölme: çift/tek tırnak gruplanır. Desktop Entry
    // kaçışlarının tamamı gerekmez; amaç yalnızca program adını bulmak.
    QStringList tokens;
    QString cur;
    QChar quote;
    for (const QChar c : execValue) {
        if (!quote.isNull()) {
            if (c == quote) quote = QChar();
            else cur += c;
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            quote = c;
        } else if (c.isSpace()) {
            if (!cur.isEmpty()) { tokens << cur; cur.clear(); }
        } else {
            cur += c;
        }
    }
    if (!cur.isEmpty())
        tokens << cur;

    qsizetype i = 0;
    if (i < tokens.size() && QFileInfo(tokens.at(i)).fileName() == QLatin1String("env")) {
        ++i;
        while (i < tokens.size()
               && (tokens.at(i).startsWith(QLatin1Char('-'))
                   || tokens.at(i).contains(QLatin1Char('=')))) {
            // "-u AD" / "-C DİZİN": seçeneğin argümanı da program değildir.
            const QString &opt = tokens.at(i);
            const bool takesArg = opt == QLatin1String("-u") || opt == QLatin1String("--unset")
                               || opt == QLatin1String("-C") || opt == QLatin1String("--chdir");
            i += takesArg ? 2 : 1;
        }
    }
    if (i >= tokens.size())
        return {};
    const QString prog = tokens.at(i);
    const QString base = QFileInfo(prog).fileName();
    if (base.isEmpty() || base.startsWith(QLatin1Char('%')))
        return {};
    if (base == QLatin1String("flatpak") || base == QLatin1String("snap")
        || base == QLatin1String("sh") || base == QLatin1String("bash"))
        return {};   // gerçek uygulama adı Exec'ten çıkarılamaz

    QStringList out { base };
    const QString path = prog.contains(QLatin1Char('/'))
        ? prog : QStandardPaths::findExecutable(prog);
    if (!path.isEmpty()) {
        const QString target = QFileInfo(path).canonicalFilePath();
        const QString tbase = QFileInfo(target).fileName();
        if (!tbase.isEmpty() && tbase != base)
            out << tbase;
    }
    return out;
}

// Kurulu .desktop dosyalarındaki çalıştırılabilir tabanadları
static QSet<QString> desktopBinaries()
{
    QSet<QString> bins;
    const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : dirs) {
        QDir d(dir);
        const QStringList files = d.entryList({ "*.desktop" }, QDir::Files);
        for (const QString &fn : files) {
            QFile f(d.filePath(fn));
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine()).trimmed();
                if (line.startsWith("Exec=") || line.startsWith("TryExec=")) {
                    for (const QString &b : execCandidates(line.section('=', 1)))
                        bins.insert(b);
                }
            }
        }
    }
    return bins;
}

QString listName(const QString &exeBase, const QString &comm)
{
    static const QRegularExpression version(QStringLiteral("^v?\\d+(\\.\\d+)+"));
    return !comm.isEmpty() && version.match(exeBase).hasMatch() ? comm : exeBase;
}

QStringList runningApps()
{
    const QSet<QString> apps = desktopBinaries();
    QSet<QString> out;
    if (apps.isEmpty())
        return {};   // geri düşüş çağıranda (runningNames), tek yerde
    forEachOwnProcess([&](const QString &d) {
        const QString base = exeBaseOf(d);
        if (!base.isEmpty() && apps.contains(base)) {
            out.insert(listName(base, commOf(d)));
            return false;
        }
        const QString comm = commOf(d);   // exe okunamazsa (ör. setuid)
        if (!comm.isEmpty() && apps.contains(comm))
            out.insert(comm);
        return false;
    });
    return sortedList(out);
}

} // namespace ProcUtil
