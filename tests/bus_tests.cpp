// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real window and the real command line on a private D-Bus daemon with
// fake logind, UPower, notification and tray services. Nothing reaches the
// desktop session: HOME, the XDG folders and both bus addresses are temporary,
// the platform is offscreen, and the fake logind has no Suspend, Hibernate or
// PowerOff method.
#include <QtTest>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusError>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QMessageBox>
#include <QMutex>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

#include "MainWindow.h"
#include "PathRegistry.h"
#include "Translator.h"

// ---- fake services (they live in their own thread: the app blocks on them) --

class FakeLogind : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.login1.Manager")
public slots:
    QDBusUnixFileDescriptor Inhibit(const QString &, const QString &, const QString &,
                                    const QString &) {
        const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        const QDBusUnixFileDescriptor out(fd);      // duplicates
        ::close(fd);
        return out;
    }
    // End actions are only written down: this bus is private.
    void Suspend(bool) { note(QStringLiteral("suspend")); }
    void Hibernate(bool) { note(QStringLiteral("hibernate")); }
    void PowerOff(bool) { note(QStringLiteral("poweroff")); }
public:
    QStringList actions() { const QMutexLocker l(&m_lock); return m_actions; }
    void clear() { const QMutexLocker l(&m_lock); m_actions.clear(); m_refuse = false; }
    void refuse() { const QMutexLocker l(&m_lock); m_refuse = true; }
private:
    void note(const QString &a) {
        const QMutexLocker l(&m_lock);
        m_actions << a;
        if (m_refuse)
            sendErrorReply(QDBusError::AccessDenied, QStringLiteral("refused"));
    }
    QMutex m_lock;
    QStringList m_actions;
    bool m_refuse = false;
signals:
    void PrepareForSleep(bool start);
};

class FakeUPower : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower")
    Q_PROPERTY(bool OnBattery READ onBattery CONSTANT)
public:
    bool onBattery() const { return true; }
};

class FakeTrayWatcher : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered CONSTANT)
public:
    bool hostRegistered() const { return true; }
public slots:
    void RegisterStatusNotifierItem(const QString &) {}
};

class FakeNotifications : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QStringList bodies() { const QMutexLocker l(&m_lock); return m_bodies; }
    void clear() { const QMutexLocker l(&m_lock); m_bodies.clear(); }
public slots:
    uint Notify(const QString &, uint, const QString &, const QString &, const QString &body,
                const QStringList &, const QVariantMap &, int) {
        const QMutexLocker l(&m_lock);
        m_bodies << body;
        return 1;
    }
    void CloseNotification(uint) {}
private:
    QMutex m_lock;
    QStringList m_bodies;
};

namespace {

constexpr auto kUPower = "org.freedesktop.UPower";
constexpr auto kTray   = "org.kde.StatusNotifierWatcher";

FakeNotifications *g_notes = nullptr;
FakeLogind *g_logind = nullptr;

QDBusConnection fakes() { return QDBusConnection(QStringLiteral("fakes")); }

}  // namespace

class TestOnPrivateBus : public QObject {
    Q_OBJECT

    // Runs the event loop until the app quits; 99 if it is still running
    // after three seconds.
    static int runUntilQuit() {
        QTimer watchdog;
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, qApp, []{ QCoreApplication::exit(99); });
        watchdog.start(3000);
        return QCoreApplication::exec();
    }
    static QPushButton *button(const QWidget *w, const QString &text) {
        for (QPushButton *b : w->findChildren<QPushButton *>())
            if (b->text() == text)
                return b;
        return nullptr;
    }
    static QAction *trayAction(const MainWindow &w, const QString &text) {
        for (const QMenu *m : w.findChildren<QMenu *>())
            for (QAction *a : m->actions())
                if (a->text() == text)
                    return a;
        return nullptr;
    }
    static bool stateSaved() {
        return QFile::exists(PathRegistry::path(PathRegistry::Kind::StateFile));
    }

    static void startCli(QProcess &p, const QList<QByteArray> &args) {
        QStringList all{ QStringLiteral("--lang"), QStringLiteral("en"), QStringLiteral("run") };
        for (const QByteArray &a : args)
            all << QString::fromUtf8(a);
        p.start(QStringLiteral(UYKUSUZ_BINARY), all);
    }
    // The exit code; -1 if it is still running after nine seconds.
    static int finishCli(QProcess &p) {
        QElapsedTimer t;
        t.start();
        while (p.state() != QProcess::NotRunning && t.elapsed() < 9000)
            QTest::qWait(50);
        if (p.state() == QProcess::NotRunning)
            return p.exitCode();
        p.kill();
        p.waitForFinished();
        return -1;
    }
    static int runCli(const QList<QByteArray> &args) {
        QProcess p;
        startCli(p, args);
        return finishCli(p);
    }

private slots:
    void init() {
        Translator::instance().setLanguage(QStringLiteral("en"));
        QFile::remove(PathRegistry::path(PathRegistry::Kind::StateFile));
        g_notes->clear();
        g_logind->clear();
    }
    void cleanup() {
        fakes().unregisterService(QLatin1String(kUPower));
        fakes().unregisterService(QLatin1String(kTray));
    }

    // ---- quitting: Qt 6 quit() closes the windows first and closeEvent may
    // refuse; an explicit Quit must not ask again ----

    void idleCloseWithoutTrayQuits() {
        QVERIFY(!QSystemTrayIcon::isSystemTrayAvailable());
        MainWindow w;
        w.show();
        QTimer::singleShot(0, &w, &QWidget::close);
        QCOMPARE(runUntilQuit(), 0);
        QVERIFY(stateSaved());
    }
    void stopAndQuitWithoutTrayQuits() {
        MainWindow w;
        w.show();
        w.handleIpc(QStringLiteral("START"));
        QVERIFY(w.handleIpc(QStringLiteral("STATUS")).startsWith(QStringLiteral("ACTIVE")));
        int questions = 0;
        QTimer clicker;
        connect(&clicker, &QTimer::timeout, &w, [&w, &questions]{
            for (const QMessageBox *box : w.findChildren<QMessageBox *>())
                if (QPushButton *b = button(box, T("btn_stop_quit")); b && box->isVisible() && ++questions)
                    b->click();
        });
        clicker.start(100);
        QTimer::singleShot(0, &w, &QWidget::close);
        QCOMPARE(runUntilQuit(), 0);
        QCOMPARE(questions, 1);
        QVERIFY(stateSaved());
    }
    // `uykusuz uninstall` waits for this one.
    void quitCommandWithActiveSessionQuits() {
        MainWindow w;
        w.show();
        w.handleIpc(QStringLiteral("START"));
        w.handleIpc(QStringLiteral("QUIT"));
        QCOMPARE(runUntilQuit(), 0);
        QVERIFY(stateSaved());
    }
    void uninstallWithActiveSessionQuits() {
        MainWindow w;
        w.show();
        w.handleIpc(QStringLiteral("START"));
        QTimer clicker;
        connect(&clicker, &QTimer::timeout, &w, [&w]{
            for (const QMessageBox *box : w.findChildren<QMessageBox *>()) {
                if (!box->isVisible())
                    continue;
                if (QPushButton *b = button(box, T("uninstall_ok_btn")))
                    b->click();
                else if (QAbstractButton *ok = box->button(QMessageBox::Ok))
                    ok->click();
            }
        });
        clicker.start(50);
        QTimer::singleShot(0, button(&w, T("uninstall_btn")), &QPushButton::click);
        QCOMPARE(runUntilQuit(), 0);
        QVERIFY(!stateSaved());                 // nothing is written back
    }
    void trayMenuQuitWithActiveSessionQuits() {
        MainWindow w;
        w.show();
        w.handleIpc(QStringLiteral("START"));
        QTimer::singleShot(0, trayAction(w, T("tray_quit")), &QAction::trigger);
        QCOMPARE(runUntilQuit(), 0);
        QVERIFY(stateSaved());
    }
    void trayQuitQuitsSilently() {
        QVERIFY(fakes().registerService(QLatin1String(kTray)));
        if (!QSystemTrayIcon::isSystemTrayAvailable())
            QSKIP("no D-Bus tray without the KDE platform theme");
        MainWindow w;
        w.show();
        QAction *quit = trayAction(w, T("tray_quit"));
        QVERIFY(quit);
        QTimer::singleShot(0, quit, &QAction::trigger);
        QCOMPARE(runUntilQuit(), 0);
        QVERIFY(stateSaved());
        QTest::qWait(200);
        QVERIFY2(!g_notes->bodies().contains(T("notify_close_msg")),
                 "Quit must not say the app is still in the tray");
    }

    // ---- start-up ----

    // The restored "while an app runs" mode comes with a filled list.
    void processModeIsRestoredWithItsList() {
        const auto processRadio = [](const MainWindow &w) {
            for (QRadioButton *r : w.findChildren<QRadioButton *>())
                if (r->text() == T("mode_process"))
                    return r;
            return static_cast<QRadioButton *>(nullptr);
        };
        const auto processCombo = [](const MainWindow &w) {
            for (QComboBox *c : w.findChildren<QComboBox *>())
                if (c->isEditable() && c->isEnabled() && c->count() > 0)
                    return c;
            return static_cast<QComboBox *>(nullptr);
        };
        {
            MainWindow w;
            QVERIFY(!processCombo(w));              // not needed yet: not filled
            processRadio(w)->setChecked(true);
            QVERIFY(processCombo(w));
            processCombo(w)->setEditText(QStringLiteral("some-app"));
            w.handleIpc(QStringLiteral("QUIT"));
            QCOMPARE(runUntilQuit(), 0);
        }
        MainWindow w;
        QVERIFY(processRadio(w)->isChecked());
        QVERIFY(processCombo(w));
        QCOMPARE(processCombo(w)->currentText(), QStringLiteral("some-app"));
    }

    // ---- texts ----

    // The tooltip names the end time, so it stays right without ticks.
    void trayTooltipNamesTheEndTime() {
        MainWindow w;             // hidden: no ticks
        w.findChild<QSpinBox *>()->setValue(1);
        for (QRadioButton *r : w.findChildren<QRadioButton *>())
            if (r->text() == T("mode_duration"))
                r->setChecked(true);
        const QDateTime before = QDateTime::currentDateTime().addSecs(3600);
        w.handleIpc(QStringLiteral("START"));
        const QDateTime after = QDateTime::currentDateTime().addSecs(3600);
        const QString tip = w.findChild<QSystemTrayIcon *>()->toolTip();
        QVERIFY2(tip.contains(before.toString(QStringLiteral("HH:mm")))
                     || tip.contains(after.toString(QStringLiteral("HH:mm"))),
                 qPrintable(tip));
        QVERIFY2(!tip.contains(QStringLiteral("01:00:00")), qPrintable(tip));
    }
    // The duration clock stops while the machine sleeps, so the end moves.
    void trayTooltipIsRefreshedAfterSleep() {
        MainWindow w;
        w.handleIpc(QStringLiteral("START"));
        auto *tray = w.findChild<QSystemTrayIcon *>();
        const QString tip = tray->toolTip();
        tray->setToolTip(QStringLiteral("stale"));
        emit g_logind->PrepareForSleep(true);
        emit g_logind->PrepareForSleep(false);
        QTRY_COMPARE(tray->toolTip(), tip);
    }
    void batteryTooltipFollowsTheLanguage() {
        MainWindow w;                               // no UPower on the bus
        const QString en = T("battery_unavailable");
        const auto withTip = [&w](const QString &tip) {
            int n = 0;
            for (const QWidget *c : w.findChildren<QWidget *>())
                n += c->toolTip() == tip;
            return n;
        };
        QTRY_COMPARE(withTip(en), 3);
        for (QComboBox *c : w.findChildren<QComboBox *>())
            if (const int i = c->findData(QStringLiteral("hu")); i >= 0)
                c->setCurrentIndex(i);
        QCOMPARE(Translator::instance().code(), QStringLiteral("hu"));
        QCOMPARE(withTip(en), 0);
        QCOMPARE(withTip(T("battery_unavailable")), 3);
    }

    // ---- command line ----

    // Already on battery at the start: released at once, and the process ends.
    void batteryStopOnBatteryExits() {
        QVERIFY(fakes().registerService(QLatin1String(kUPower)));
        QProcess p;
        p.start(QStringLiteral(UYKUSUZ_BINARY),
                { QStringLiteral("--lang"), QStringLiteral("en"), QStringLiteral("run"),
                  QStringLiteral("--battery-stop") });
        const bool ended = p.waitForFinished(4000);
        if (!ended) {
            p.kill();
            p.waitForFinished();
        }
        const QByteArray err = p.readAllStandardError();
        QVERIFY2(err.contains("switched to battery"), err.constData());
        QVERIFY2(ended, "released, but the process never ended");
        QCOMPARE(p.exitCode(), 0);
    }

    // The end action also runs when the command or the process ends.
    void endActionRunsAfterTheCommand() {
        QCOMPARE(runCli({ "--end", "suspend", "--warn", "0", "--", "sh", "-c", "exit 7" }), 7);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("suspend") });
    }
    void endActionRunsAfterTheWatchedProcess() {
        QProcess job;
        job.start(QStringLiteral("sleep"), { QStringLiteral("1") });
        QVERIFY(job.waitForStarted());
        const QByteArray pid = QByteArray::number(job.processId());
        QTimer::singleShot(1500, &job, [&job]{ job.waitForFinished(); });   // reap it
        QCOMPARE(runCli({ "--end", "poweroff", "--warn", "0", "--pid", pid }), 0);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("poweroff") });
    }
    // The time limit must not power off under a running command.
    void endActionWaitsForTheCommand() {
        QProcess p;
        startCli(p, { "--for", "1", "--end", "poweroff", "--warn", "0", "--", "sleep", "3" });
        QTest::qWait(2200);
        QCOMPARE(g_logind->actions(), QStringList());
        QCOMPARE(finishCli(p), 0);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("poweroff") });
    }
    // Interrupted by the user: no end action.
    void interruptedCommandSkipsTheEndAction() {
        QProcess p;
        startCli(p, { "--end", "poweroff", "--warn", "0", "--", "sleep", "20" });
        QTest::qWait(700);
        p.terminate();
        QCOMPARE(finishCli(p), 143);
        QCOMPARE(g_logind->actions(), QStringList());
    }
    // The countdown after the command can be cancelled.
    void countdownAfterTheCommandCanBeCancelled() {
        QProcess p;
        startCli(p, { "--end", "poweroff", "--warn", "1", "--", "true" });
        QTest::qWait(1200);
        QCOMPARE(p.state(), QProcess::Running);
        p.terminate();
        QCOMPARE(finishCli(p), 0);
        QVERIFY(p.readAllStandardError().contains("Ctrl+C"));
        QCOMPARE(g_logind->actions(), QStringList());
    }
    // Ends shortly before its time limit: warned about like any other.
    void commandEndingNearItsLimitIsCountedDown() {
        QProcess p;
        startCli(p, { "--for", "30", "--end", "poweroff", "--warn", "1", "--", "true" });
        QTest::qWait(1200);
        p.terminate();
        QCOMPARE(finishCli(p), 0);
        const QByteArray err = p.readAllStandardError();
        QVERIFY2(err.contains("Ctrl+C"), err.constData());
        QCOMPARE(g_logind->actions(), QStringList());
    }
    void endActionRunsAfterABatteryRelease_data() {
        QTest::addColumn<QList<QByteArray>>("options");
        QTest::newRow("released") << QList<QByteArray>{ "--battery-stop" };
        QTest::newRow("paused") << QList<QByteArray>{ "--battery-resume" };
        QTest::newRow("expired") << QList<QByteArray>{ "--battery-resume", "--for", "1" };
    }
    void endActionRunsAfterABatteryRelease() {
        QVERIFY(fakes().registerService(QLatin1String(kUPower)));
        QFETCH(const QList<QByteArray>, options);
        // "expired" has to outlast the five second check.
        const QByteArray secs = options.size() > 1 ? "6" : "1";
        QCOMPARE(runCli(options + QList<QByteArray>{ "--end", "poweroff", "--warn", "0",
                                                     "--", "sleep", secs }), 0);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("poweroff") });
    }
    // Ctrl+C in a terminal: the kernel sends it to uykusuz and the command.
    void terminalInterruptSkipsTheEndAction() {
        const int terminal = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
        QVERIFY(terminal >= 0 && ::grantpt(terminal) == 0 && ::unlockpt(terminal) == 0);
        const auto closer = qScopeGuard([terminal]{ ::close(terminal); });
        const QByteArray name = ::ptsname(terminal);
        QProcess p;
        p.setChildProcessModifier([name]{
            ::setsid();
            [[maybe_unused]] const int tty = ::open(name.constData(), O_RDWR);
        });
        startCli(p, { "--end", "poweroff", "--warn", "0", "--", "sleep", "20" });
        QTest::qWait(1000);
        QCOMPARE(::write(terminal, "\x03", 1), ssize_t(1));
        QCOMPARE(finishCli(p), 130);
        QCOMPARE(g_logind->actions(), QStringList());
    }
    void failedEndActionAfterTheCommandIsReported() {
        g_logind->refuse();
        QCOMPARE(runCli({ "--end", "suspend", "--warn", "0", "--", "true" }), 1);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("suspend") });
    }

    // Paused on battery: the session still ends when its time or target does.
    void pausedSessionEndsWithItsTime() {
        QVERIFY(fakes().registerService(QLatin1String(kUPower)));
        QCOMPARE(runCli({ "--battery-resume", "--for", "2", "--end", "suspend" }), 0);
        QCOMPARE(g_logind->actions(), QStringList());       // too late: not executed
    }
    void pausedSessionEndsWithItsProcess() {
        QVERIFY(fakes().registerService(QLatin1String(kUPower)));
        QProcess job;
        job.start(QStringLiteral("sleep"), { QStringLiteral("1") });
        QVERIFY(job.waitForStarted());
        const QByteArray pid = QByteArray::number(job.processId());
        QTimer::singleShot(1500, &job, [&job]{ job.waitForFinished(); });
        QCOMPARE(runCli({ "--battery-resume", "--end", "suspend", "--warn", "0", "--pid", pid }), 0);
        QCOMPARE(g_logind->actions(), QStringList{ QStringLiteral("suspend") });
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir sandbox;
    if (!sandbox.isValid())
        return 1;
    const auto dir = [&sandbox](const char *name) {
        const QString d = sandbox.filePath(QLatin1String(name));
        QDir().mkpath(d);
        QFile::setPermissions(d, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                     | QFileDevice::ExeOwner);
        return d.toLocal8Bit();
    };
    qputenv("HOME", dir("home"));
    qputenv("XDG_CONFIG_HOME", dir("home/.config"));
    qputenv("XDG_STATE_HOME", dir("home/.local/state"));
    qputenv("XDG_DATA_HOME", dir("home/.local/share"));
    qputenv("XDG_CACHE_HOME", dir("home/.cache"));
    qputenv("XDG_RUNTIME_DIR", dir("runtime"));
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Offscreen has no tray of its own; this theme, if installed, brings the
    // D-Bus one. Without it only trayQuitQuitsSilently is skipped.
    qputenv("QT_QPA_PLATFORMTHEME", "kde");

    // No service folders: nothing real is ever activated on this bus.
    QFile conf(sandbox.filePath(QStringLiteral("bus.conf")));
    if (!conf.open(QIODevice::WriteOnly))
        return 1;
    conf.write("<busconfig><type>session</type><listen>unix:dir="
               + sandbox.path().toLocal8Bit()
               + "</listen><policy context=\"default\"><allow send_destination=\"*\"/>"
                 "<allow eavesdrop=\"false\"/><allow own=\"*\"/></policy></busconfig>");
    conf.close();
    QProcess daemon;
    daemon.start(QStringLiteral("dbus-daemon"),
                 { QStringLiteral("--nofork"), QStringLiteral("--print-address"),
                   QStringLiteral("--config-file=") + conf.fileName() });
    if (!daemon.waitForStarted() || !daemon.waitForReadyRead(5000)) {
        fprintf(stderr, "skip - no dbus-daemon: %s\n", qPrintable(daemon.errorString()));
        return 77;                                 // ctest SKIP_RETURN_CODE
    }
    const QByteArray address = daemon.readAllStandardOutput().trimmed();
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", address);
    qputenv("DBUS_SESSION_BUS_ADDRESS", address);

    int status = 1;
    {
        QThread thread;
        FakeLogind logind;
        g_logind = &logind;
        FakeUPower upower;
        FakeTrayWatcher tray;
        FakeNotifications notes;
        g_notes = &notes;
        QDBusConnection bus = QDBusConnection::connectToBus(QString::fromLocal8Bit(address),
                                                            QStringLiteral("fakes"));
        const struct { const char *path; QObject *object; } objects[] = {
            { "/org/freedesktop/login1", &logind }, { "/org/freedesktop/UPower", &upower },
            { "/StatusNotifierWatcher", &tray }, { "/org/freedesktop/Notifications", &notes } };
        bool ok = bus.isConnected();
        for (const auto &o : objects) {
            o.object->moveToThread(&thread);
            ok = bus.registerObject(QLatin1String(o.path), o.object,
                                    QDBusConnection::ExportAllSlots
                                        | QDBusConnection::ExportAllSignals
                                        | QDBusConnection::ExportAllProperties) && ok;
        }
        ok = bus.registerService(QStringLiteral("org.freedesktop.login1")) && ok;
        ok = bus.registerService(QStringLiteral("org.freedesktop.Notifications")) && ok;
        thread.start();

        if (ok) {
            QApplication app(argc, argv);
            QApplication::setQuitOnLastWindowClosed(false);      // as in main.cpp
            TestOnPrivateBus t;
            status = QTest::qExec(&t, argc, argv);
        }
        for (const auto &o : objects)
            bus.unregisterObject(QLatin1String(o.path));
        thread.quit();
        thread.wait();
        QDBusConnection::disconnectFromBus(QStringLiteral("fakes"));
    }
    daemon.terminate();
    daemon.waitForFinished();
    return status;
}

#include "bus_tests.moc"
