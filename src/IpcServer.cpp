// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "IpcServer.h"
#include "PathRegistry.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QThread>
#include <QTimer>

#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Ipc {

namespace {

// Talk only to a socket file of this user at the path itself (lstat: a
// symlink or a regular file is refused), and only to a peer of this user.
bool isOwnSocket(const QString &path)
{
    struct stat st {};
    return !path.isEmpty() && ::lstat(QFile::encodeName(path).constData(), &st) == 0
        && S_ISSOCK(st.st_mode) && st.st_uid == getuid();
}

bool peerIsOwnUser(const QLocalSocket &sock)
{
    struct ucred cred {};
    socklen_t len = sizeof cred;
    return ::getsockopt(static_cast<int>(sock.socketDescriptor()), SOL_SOCKET, SO_PEERCRED,
                        &cred, &len) == 0
        && cred.uid == getuid();
}

bool connectTrusted(QLocalSocket &sock, const QString &path, int connectMs)
{
    if (!isOwnSocket(path))
        return false;
    sock.connectToServer(path);
    if (!sock.waitForConnected(connectMs))
        return false;
    if (peerIsOwnUser(sock))
        return true;
    sock.abort();
    return false;
}

}  // namespace

QString socketPath()
{
    return PathRegistry::path(PathRegistry::Kind::Socket);
}

bool send(const QString &path, const QString &cmd, int connectMs)
{
    QLocalSocket sock;
    if (!connectTrusted(sock, path, connectMs))
        return false;
    sock.write(cmd.toUtf8() + "\n");
    sock.flush();
    sock.waitForBytesWritten(300);
    sock.disconnectFromServer();
    return true;
}

QString query(const QString &path, const QString &cmd, int connectMs, int replyMs)
{
    QLocalSocket sock;
    if (!connectTrusted(sock, path, connectMs))
        return {};
    sock.write(cmd.toUtf8() + "\n");
    sock.flush();
    // Yanıt da akıştır: ilk parça satırın tamamı olmayabilir ("ACTI" +
    // "VE 42\n"). Süre sınırı içinde satır sonuna kadar beklenir.
    const QDeadlineTimer deadline(replyMs);
    while (!sock.canReadLine()) {
        if (!sock.waitForReadyRead(static_cast<int>(deadline.remainingTime())))
            return {};
    }
    return QString::fromUtf8(sock.readLine()).trimmed();
}

bool quitAndWait(const QString &path, int waitMs)
{
    // No listener (no file, or a stale one): no instance is running.
    if (!send(path, QStringLiteral("QUIT")))
        return true;
    // QLocalServer removes its socket file when the GUI leaves its event loop.
    const QDeadlineTimer deadline(waitMs);
    while (QFileInfo::exists(path)) {
        if (deadline.hasExpired())
            return false;
        QThread::msleep(50);
    }
    return true;
}

}  // namespace Ipc

IpcServer::IpcServer(Handler handler, QObject *parent)
    : QObject(parent)
    , m_server(new QLocalServer(this))
    , m_handler(std::move(handler))
{
    connect(m_server, &QLocalServer::newConnection, this, &IpcServer::onNewConnection);
}

bool IpcServer::listen(const QString &path)
{
    // Bağlanılamayan bir soket dosyası artık kalmıştır — ama yalnızca BİZE
    // aitse silinir. Koşulsuz silmek, başka bir kullanıcının aynı adı işgal
    // ettiği durumda o dosyayı silmeye çalışıp sessizce başarısız olmaktı.
    const QFileInfo fi(path);
    if (fi.exists() && fi.ownerId() == getuid())
        QLocalServer::removeServer(path);
    // Soket yalnızca bu kullanıcıya açık olsun; varsayılanda izinler ortamın
    // umask'ına kalıyordu (ölçümde 0775 çıktı).
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    return m_server->listen(path);
}

QString IpcServer::errorString() const
{
    return m_server->errorString();
}

void IpcServer::onNewConnection()
{
    while (QLocalSocket *c = m_server->nextPendingConnection()) {
        // Yerel soket TCP gibi AKIŞTIR: tek write'ın tek read'de bütün gelmesi
        // garanti değildir. '\n' görülene dek tamponlanır; GUI iş parçacığında
        // waitFor* ile BEKLENMEZ (kötü niyetli/yavaş bir istemci arayüzü
        // donduramaz).
        m_buffers.insert(c, {});
        connect(c, &QLocalSocket::readyRead, this, [this, c] { onReadyRead(c); });
        connect(c, &QLocalSocket::disconnected, this, [this, c] {
            m_buffers.remove(c);
            c->deleteLater();
        });
        QTimer::singleShot(kConnectionLifetimeMs, c, [c] { c->disconnectFromServer(); });
    }
}

void IpcServer::onReadyRead(QLocalSocket *c)
{
    auto it = m_buffers.find(c);
    if (it == m_buffers.end())
        return;                           // yanıtlandı, kapanıyor
    it->append(c->readAll());
    const qsizetype nl = it->indexOf('\n');
    if (nl < 0) {
        if (it->size() > kMaxLine)
            c->disconnectFromServer();
        return;
    }
    const QString cmd = QString::fromUtf8(it->left(nl)).trimmed();
    m_buffers.erase(it);                  // bağlantı başına tek komut
    c->write(m_handler(cmd.isEmpty() ? QStringLiteral("SHOW") : cmd).toUtf8() + "\n");
    c->flush();
    c->disconnectFromServer();
}
