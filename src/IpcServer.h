// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QHash>
#include <QObject>
#include <QString>

#include <functional>

class QLocalServer;
class QLocalSocket;

// Tek-örnek IPC: çalışan GUI'ye satır tabanlı komut (SHOW/TOGGLE/STOP/START/
// STATUS/QUIT) ve tek satırlık yanıt (ACTIVE n | PAUSED n | IDLE | OK).
//
// main.cpp'den ayrıldı: çerçeveleme kuralları (parçalı satır, boyut sınırı,
// ömür) artık test edilebilir; bağlantı tamponu QObject özelliği yerine
// sunucunun kendi tablosunda tutulur.
namespace Ipc {

// $XDG_RUNTIME_DIR/uykusuz.sock, else /run/user/<uid>/uykusuz.sock, each
// only if that folder is absolute and private (own, real, 0700), else empty
// (IPC off); resolved by PathRegistry.
QString socketPath();

// send/query connect only to a socket file of this user at the path itself
// (no symlink) whose peer is this user; anything else counts as no GUI.

// Komutu iletir, yanıt beklemez. true = bağlanıldı ve yazıldı.
bool send(const QString &path, const QString &cmd, int connectMs = 300);

// Komutu iletir, tek satırlık yanıtı döndürür (GUI yok/yanıt yok: boş).
QString query(const QString &path, const QString &cmd, int connectMs = 300,
              int replyMs = 500);

// Asks a running GUI to quit (QUIT) and waits up to waitMs for its socket file
// to disappear. true = no instance is left (none was running, or it quit).
bool quitAndWait(const QString &path, int waitMs = 3000);

}  // namespace Ipc

class IpcServer : public QObject {
    Q_OBJECT
public:
    // Satır sonu görülmeden tutulabilecek en fazla bayt: aşan bağlantı düşer.
    static constexpr qsizetype kMaxLine = 256;
    // Satır sonu hiç göndermeyen bağlantının ömrü.
    static constexpr int kConnectionLifetimeMs = 2000;

    using Handler = std::function<QString(const QString &cmd)>;

    explicit IpcServer(Handler handler, QObject *parent = nullptr);

    // Bize ait bayat soketi temizler, yalnızca kullanıcıya açık dinler.
    bool listen(const QString &path);
    QString errorString() const;

private:
    void onNewConnection();
    void onReadyRead(QLocalSocket *c);

    QLocalServer *m_server = nullptr;
    Handler m_handler;
    QHash<QLocalSocket *, QByteArray> m_buffers;   // satır sonu bekleyen parçalar
};
