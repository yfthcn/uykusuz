#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QObject>
#include <QTimer>

#include <utility>

// Async D-Bus çağrısı; geri çağrı HER KOŞULDA tam bir kez ve olay
// döngüsünden (asla senkron) gelir.
//
// Neden kendi yardımcımız: veri yolu bağlı değilse (system bus olmayan
// container/chroot, oturum veri yolu olmayan başsız X) `asyncCall()` daha
// dönmeden "bitmiş + hatalı" bir çağrı verir. Qt 6.4'te bu durumda
// QDBusPendingCallWatcher::finished HİÇ yayınlanmaz (6.10'da yayınlanıyor).
// Yalnızca watcher'a güvenmek, pil kutularının ve sistem panelinin sonsuza dek
// "yükleniyor"da kalması ve bildirimlerin tepsi yedeğine hiç düşmemesi demekti.
namespace DBusAsync {

template <typename Fn>
void call(const QDBusConnection &bus, const QDBusMessage &msg, int timeoutMs,
          QObject *context, Fn &&done)
{
    // asyncCall const değil; QDBusConnection paylaşımlı tutamaçtır, kopya ucuz.
    QDBusConnection b = bus;
    const QDBusPendingCall pc = b.asyncCall(msg, timeoutMs);
    if (pc.isFinished()) {
        QTimer::singleShot(0, context, [pc, done = std::forward<Fn>(done)] {
            done(pc.reply());
        });
        return;
    }
    auto *w = new QDBusPendingCallWatcher(pc, context);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, context,
                     [w, done = std::forward<Fn>(done)] {
        w->deleteLater();
        done(w->reply());
    });
}

}  // namespace DBusAsync
