// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "UpdateCheck.h"
#include "Version.h"
#include "Translator.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>
#include <QRegularExpression>

namespace {
constexpr int kTimeoutMs = 8000;
constexpr int kTotalTimeoutMs = 30000;
constexpr qint64 kMaxReplyBytes = 1024 * 1024;   // a release reply is a few kB
}

UpdateCheck::UpdateCheck(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
    // Aynı oturumda ikinci denetim için bağlantı önbelleği yeterli;
    // yönlendirme izlemeye gerek yok, api.github.com doğrudan yanıtlar.
    m_nam->setAutoDeleteReplies(true);
}

QList<int> UpdateCheck::parseVersion(const QString &tag)
{
    QString t = tag.trimmed();
    if (t.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        t.remove(0, 1);
    // "-rc1", "+meta" gibi kuyruklar karşılaştırma dışıdır: yayın etiketleri
    // düz x.y.z'dir, kuyruk görülürse sayısal kısım esas alınır.
    t = t.section(QRegularExpression(QStringLiteral("[-+]")), 0, 0);

    QList<int> out;
    const QStringList parts = t.split(QLatin1Char('.'));
    for (const QString &p : parts) {
        bool ok = false;
        const int n = p.toInt(&ok);
        if (!ok || n < 0)
            return {};   // sayı değilse etiket bozuk: karşılaştırılamaz
        out << n;
    }
    return out;
}

int UpdateCheck::compareVersions(const QString &a, const QString &b)
{
    const QList<int> va = parseVersion(a);
    const QList<int> vb = parseVersion(b);
    if (va.isEmpty() || vb.isEmpty())
        return 0;   // bozuk etiket "yeni sürüm var" yanlış alarmı üretmesin
    const qsizetype n = qMax(va.size(), vb.size());
    for (qsizetype i = 0; i < n; ++i) {
        const int x = i < va.size() ? va.at(i) : 0;
        const int y = i < vb.size() ? vb.at(i) : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}

bool UpdateCheck::isReleaseTag(const QString &tag)
{
    static const QRegularExpression re(
        QStringLiteral("\\A[vV]?[0-9]+(\\.[0-9]+)*([-+][0-9A-Za-z.+-]+)?\\z"));
    return tag.size() <= 64 && re.match(tag).hasMatch();
}

QString UpdateCheck::sanitizeReleaseUrl(const QString &url)
{
    static const QString fallback =
        QStringLiteral("https://github.com/" UYKUSUZ_REPO "/releases");
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || u.scheme() != QLatin1String("https"))
        return fallback;
    const QString host = u.host().toLower();
    if (host != QLatin1String("github.com")
        && !host.endsWith(QLatin1String(".github.com")))
        return fallback;
    return u.toString(QUrl::FullyEncoded);
}

void UpdateCheck::checkNow()
{
    if (m_busy)
        return;
    m_busy = true;

    QNetworkRequest req(QUrl(QStringLiteral(
        "https://api.github.com/repos/" UYKUSUZ_REPO "/releases/latest")));
    // GitHub API, User-Agent'sız istekleri reddeder.
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("uykusuz/" UYKUSUZ_VERSION));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setTransferTimeout(kTimeoutMs);
    // HTTP/1.1 only: Qt's workaround for CVE-2026-96432 and CVE-2026-95620 (HTTP/2).
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    // A renamed repository redirects within api.github.com; nothing else may.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::SameOriginRedirectPolicy);
    // Set by hand, so Qt runs no decompressor and the size limit holds.
    req.setRawHeader("Accept-Encoding", "identity");

    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxReplyBytes)
            reply->abort();          // finished() reports the error
    });
    // The transfer timeout restarts with every byte; this one does not.
    QTimer::singleShot(kTotalTimeoutMs, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply]{
        m_busy = false;
        const int http =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (http == 404) {
            emit noRelease();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            // Qt'nin metni tam URL'yi içerir ("Error transferring https://...
            // - server replied: Forbidden"): boşluksuz uzun URL etikette
            // kırılamaz ve kesilir. HTTP hatası kısa kodla raporlanır.
            emit failed(http >= 400 ? QStringLiteral("HTTP %1").arg(http)
                                 : reply->errorString());
            return;
        }
        // Progress comes every 100 ms, so a fast reply can end above the limit.
        if (reply->bytesAvailable() > kMaxReplyBytes) {
            emit failed(T("update_bad_reply"));
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        const QString tag = o.value(QStringLiteral("tag_name")).toString();
        const QString url = o.value(QStringLiteral("html_url")).toString();
        if (!isReleaseTag(tag)) {
            emit failed(T("update_bad_reply"));
            return;
        }
        const QString safeUrl = sanitizeReleaseUrl(url);
        const bool newer =
            compareVersions(QStringLiteral(UYKUSUZ_VERSION), tag) < 0;
        emit finished(newer, tag, safeUrl);
    });
}
