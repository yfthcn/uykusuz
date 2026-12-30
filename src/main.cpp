// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QApplication>
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QProcess>
#include <QSocketNotifier>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QLocale>

#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <functional>
#include <optional>
#include <cstdio>
#include <utility>

#include "ArgSplit.h"
#include "IpcServer.h"
#include "CliOptions.h"
#include "TimeParse.h"
#include "TextSanitize.h"
#include "Translator.h"
#include "SettingsStore.h"
#include "InhibitorController.h"
#include "StatusReader.h"
#include "BatteryGuard.h"
#include "BatteryMonitor.h"
#include "ProcUtil.h"
#include "MainWindow.h"
#include "Version.h"
#include "PathRegistry.h"
#include "SelfPath.h"
#include "Installer.h"
#include "Uninstaller.h"

// ---- ortak ----

static void initI18n(const QString &forced = QString())
{
    QCoreApplication::setApplicationName("Uykusuz");
    auto &tr = Translator::instance();
    if (!forced.isEmpty()) {
        tr.setLanguage(forced);   // geçersiz/kurulu olmayan kodu en'e çevirir
        if (tr.code() != forced)
            fprintf(stderr, "%s\n",
                    T("cli_lang_missing").arg(TextSanitize::forTerminal(forced))
                        .toUtf8().constData());
        return;
    }
    // Kullanıcı hiç dil seçmediyse sistem dili (kuruluysa), yoksa en.
    QList<SettingsStore::Issue> issues;
    const QString saved = SettingsStore::loadConfig(&issues).lang;
    tr.setLanguage(saved.isEmpty() ? tr.systemDefault() : saved);
    // Reported after the language is set, so the report is in that language.
    for (const SettingsStore::Issue &i : issues)
        fprintf(stderr, "%s\n",
                TextSanitize::forTerminal(SettingsStore::describe(i)).toUtf8().constData());
}

// "--lang xx" ve "--lang=xx" biçimlerinin ikisini de tanır. Parser'dan önce
// koşan yollar (help, toggle/stop/start, GUI) için ortak yardımcı.
static QString langFromArgs(const QStringList &args)
{
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--lang") && i + 1 < args.size())
            return args.at(i + 1);
        if (a.startsWith(QLatin1String("--lang=")))
            return a.mid(7);
    }
    return {};
}

// ---- CLI ----

static bool isKnownCommand(const QString &c)
{
    return c == QLatin1String("run") || c == QLatin1String("status")
        || c == QLatin1String("help") || c == QLatin1String("toggle")
        || c == QLatin1String("stop") || c == QLatin1String("start")
        || c == QLatin1String("paths") || c == QLatin1String("install")
        || c == QLatin1String("uninstall");
}

static bool wantsHelp(const ArgSplit::CliView &v)
{
    return v.command == QLatin1String("help")
        || v.options.contains(QLatin1String("-h"))
        || v.options.contains(QLatin1String("--help"));
}

static bool wantsVersion(const ArgSplit::CliView &v)
{
    return v.options.contains(QLatin1String("-v"))
        || v.options.contains(QLatin1String("--version"));
}

static bool isCli(const ArgSplit::CliView &v)
{
    // "--gui" her durumda GUI'yi zorlar (argümanlı otomatik başlatma vb.).
    if (v.options.contains(QLatin1String("--gui")))
        return false;
    // Alt komut yalnızca İLK POZİSYONEL'dir; seçenek değerleri komut sayılmaz
    // ("run --name stop" bir STOP isteği değildir). GUI hiçbir pozisyonel
    // argüman almaz: bilinmeyen bir komut ("uykusuz stauts") GUI açmak yerine
    // CLI'de kullanım hatası (2) olarak raporlanır.
    return !v.command.isEmpty() || wantsHelp(v) || wantsVersion(v);
}

static void printHelp()
{
    printf("%s\n", T("cli_help").arg(QStringLiteral(UYKUSUZ_VERSION))
                       .toUtf8().constData());
}

// GUI çalışıyorsa kendi durumumuz; makine biçimi MainWindow::handleIpc'te.
struct SelfState {
    bool guiRunning = false;
    bool active = false;
    bool paused = false;      // pil duraklaması: prize takılınca devam edecek
    qint64 remaining = -1;
};

static SelfState querySelf()
{
    SelfState st;
    const QString r = Ipc::query(Ipc::socketPath(), QStringLiteral("STATUS"));
    if (r.isEmpty())
        return st;
    st.guiRunning = true;
    const QStringList parts = r.split(QLatin1Char(' '));
    const QString state = parts.value(0);
    if (state == QLatin1String("ACTIVE") || state == QLatin1String("PAUSED")) {
        st.active = state == QLatin1String("ACTIVE");
        st.paused = !st.active;
        bool ok = false;
        st.remaining = parts.value(1).toLongLong(&ok);
        if (!ok) st.remaining = -1;
    }
    return st;
}

static void printStatusJson()
{
    const SystemStatus s = StatusReader::read();
    const SelfState self = querySelf();

    QJsonObject uy;
    uy.insert(QStringLiteral("gui_running"), self.guiRunning);
    uy.insert(QStringLiteral("active"), self.active);
    uy.insert(QStringLiteral("paused"), self.paused);
    if (self.active || self.paused)
        uy.insert(QStringLiteral("remaining_secs"), self.remaining);  // -1 = süresiz

    QJsonObject root = s.toJson();
    root.insert(QStringLiteral("uykusuz"), uy);
    // who/why come from D-Bus; Qt writes their C1 and bidi controls raw.
    printf("%s\n", TextSanitize::escapeJsonControls(
                       QJsonDocument(root).toJson(QJsonDocument::Indented)).constData());
}

static QString clockText(qint64 secs)
{
    const qint64 h = secs / 3600, m = (secs % 3600) / 60, sec = secs % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(h, 2, 10, QChar('0')).arg(m, 2, 10, QChar('0')).arg(sec, 2, 10, QChar('0'));
}

static void printStatus()
{
    // who/why D-Bus'tan gelir; kontrol karakterleri terminal kaçış dizisi
    // enjeksiyonuna açıktır.
    const auto safe = [](const QString &v) {
        return TextSanitize::forTerminal(v).toUtf8();
    };

    const SystemStatus s = StatusReader::read();
    printf("%s\n", T("sys_inhibitors_header").toUtf8().constData());
    if (!s.ok)
        printf("  %s\n", T("sys_logind_unavailable").toUtf8().constData());
    else if (s.inhibitors.isEmpty())
        printf("  %s\n", T("sys_none").toUtf8().constData());
    for (const Inhibitor &i : s.inhibitors)
        printf("  • %s\n", safe(i.displayLine()).constData());

    const SelfState self = querySelf();
    QString mine;
    if (!self.guiRunning)
        mine = T("cli_self_gui_off");
    else if (self.paused)
        mine = T("cli_self_paused");
    else if (!self.active)
        mine = T("status_passive");
    else if (self.remaining < 0)
        mine = T("count_indef");          // zaten "Aktif · süresiz"
    else
        mine = T("status_active") + QStringLiteral(" · ") + clockText(self.remaining);
    printf("\nUykusuz: %s\n", mine.toUtf8().constData());
}

// Every registry entry and whether it exists: the user's audit tool.
static void printPaths()
{
    for (const PathRegistry::Entry &e : PathRegistry::entries()) {
        const QFileInfo fi(e.path);
        const bool exists = fi.exists() || fi.isSymLink();
        printf("%-16s %-8s %s  (%s)\n", PathRegistry::kindName(e.kind).toUtf8().constData(),
               T(exists ? "paths_exists" : "paths_missing").toUtf8().constData(),
               TextSanitize::forTerminal(e.path).toUtf8().constData(),
               e.createdBy.toUtf8().constData());
    }
}

static int runInstall()
{
    if (!SelfPath::isAppImage())
        printf("%s\n", T("install_not_release").toUtf8().constData());
    const Installer::Report r = Installer::install(SelfPath::get());
    int failed = 0;
    for (const Installer::FileResult &f : r.files) {
        const QByteArray path = TextSanitize::forTerminal(f.path).toUtf8();
        switch (f.outcome) {
        case Installer::FileResult::Outcome::Written:
            printf("%s\n", T("install_written").arg(QString::fromUtf8(path)).toUtf8().constData());
            break;
        case Installer::FileResult::Outcome::AlreadyInstalled:
            printf("%s\n", T("install_same").arg(QString::fromUtf8(path)).toUtf8().constData());
            break;
        case Installer::FileResult::Outcome::Failed:
            ++failed;
            fprintf(stderr, "%s\n", T("install_failed").arg(QString::fromUtf8(path)).toUtf8().constData());
            break;
        }
    }
    if (failed > 0) {
        fprintf(stderr, "%s\n", T("install_incomplete").arg(failed).toUtf8().constData());
        return 1;
    }
    printf("%s\n", T("install_done").toUtf8().constData());
    return 0;
}

// Enter means yes, as the question shows: [Y/n]. No answer at all (end of
// input: a script, a closed terminal) keeps the settings.
static bool askDeleteData()
{
    const QStringList dirs = Uninstaller::existingDataDirs();
    if (dirs.isEmpty())
        return true;
    printf("%s", T("uninstall_question")
                     .arg(TextSanitize::forTerminal(dirs.join(QStringLiteral(", "))),
                          QLocale::system().formattedDataSize(Uninstaller::dataSize()))
                     .toUtf8().constData());
    fflush(stdout);
    char buf[64] = {};
    if (!fgets(buf, sizeof buf, stdin)) {
        printf("\n");
        return false;
    }
    const QString a = QString::fromLocal8Bit(buf).trimmed().toLower();
    // n/no, h/hayır, n/nem
    return !(a.startsWith(QLatin1Char('n')) || a.startsWith(QLatin1Char('h')));
}

static int runUninstall(bool yes, bool keepData, bool dryRun)
{
    Uninstaller::Options o;
    o.dryRun = dryRun;
    o.removeData = !keepData;
    if (dryRun) {
        for (const Uninstaller::PlanItem &i : Uninstaller::plan(o)) {
            if (i.action == Uninstaller::Action::Absent)
                continue;
            const char *key = i.action == Uninstaller::Action::Keep ? "uninstall_would_keep"
                                                                     : "uninstall_would_remove";
            printf("%s\n", T(QLatin1String(key)).arg(TextSanitize::forTerminal(i.entry.path))
                               .toUtf8().constData());
        }
        return 0;
    }
    // Stop: a running GUI quits (and saves its state) before its files go.
    if (!Ipc::quitAndWait(Ipc::socketPath(), 3000))
        fprintf(stderr, "%s\n", T("uninstall_stop_failed").toUtf8().constData());
    if (!yes && !keepData)
        o.removeData = askDeleteData();

    const Uninstaller::Report r = Uninstaller::run(o);
    for (const QString &path : r.removed)
        printf("%s\n", T("uninstall_removed").arg(TextSanitize::forTerminal(path)).toUtf8().constData());
    for (const QString &path : r.kept)
        printf("%s\n", T("uninstall_kept").arg(TextSanitize::forTerminal(path)).toUtf8().constData());
    for (const Uninstaller::Leftover &l : r.leftovers)
        fprintf(stderr, "%s\n", T("uninstall_leftover")
                                    .arg(TextSanitize::forTerminal(Uninstaller::describe(l)))
                                    .toUtf8().constData());
    if (!r.ok()) {
        fprintf(stderr, "%s\n", T("uninstall_leftovers").arg(r.leftovers.size()).toUtf8().constData());
        return 1;
    }
    printf("%s\n", T(r.kept.isEmpty() ? "uninstall_done" : "uninstall_done_kept").toUtf8().constData());
    return 0;
}

// Sinyal işleyicide yalnızca async-signal-safe iş yapılır: sinyal numarası
// ve kaynağı bir boruya yazılır, olay döngüsü onu QSocketNotifier ile okur.
// Eskiden işleyici QMetaObject::invokeMethod çağırıyordu — bellek ayırır ve
// kilit alır; sinyal ana iş parçacığı malloc içindeyken gelirse kilitlenebilirdi.
static int g_signalPipe[2] = { -1, -1 };

static void onSignal(int sig, siginfo_t *info, void *)
{
    const int savedErrno = errno;
    // Kaynak: si_code > 0 çekirdek üretti (terminaldeki Ctrl+C = SI_KERNEL);
    // <= 0 bir süreç gönderdi (kill = SI_USER, sigqueue = SI_QUEUE, tgkill).
    // Kayıt 2 bayt; PIPE_BUF altındaki yazma atomiktir, okuyucu yarım görmez.
    const unsigned char rec[2] = { static_cast<unsigned char>(sig),
                                   static_cast<unsigned char>(info && info->si_code > 0) };
    [[maybe_unused]] const ssize_t n = ::write(g_signalPipe[1], rec, sizeof rec);
    errno = savedErrno;
}

// SIGINT/SIGTERM'i olay döngüsünde handler'a teslim eder: (sinyal, çekirdekten
// mi geldi). Boru kurulamazsa varsayılan davranış kalır (süreç ölür, engel
// fd'si çekirdekçe kapanır).
static void installSignalPipe(QObject *context,
                              std::function<void(int sig, bool fromKernel)> handler)
{
    if (::pipe2(g_signalPipe, O_CLOEXEC | O_NONBLOCK) != 0)
        return;
    auto *notifier = new QSocketNotifier(g_signalPipe[0], QSocketNotifier::Read, context);
    QObject::connect(notifier, &QSocketNotifier::activated, context,
                     [handler = std::move(handler)]{
        unsigned char rec[2] = {};
        while (::read(g_signalPipe[0], rec, sizeof rec) == static_cast<ssize_t>(sizeof rec))
            handler(rec[0], rec[1] != 0);
    });
    struct sigaction sa {};
    sa.sa_sigaction = onSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_SIGINFO;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
}

// Bir "run" oturumunun yaşam döngüsü durumu. Eskiden runCli içinde static
// yerel değişkenlerdi (lambda yakalama kısıtını aşmak için); lambdalar artık
// bu nesneye bağlanır.
struct CliSession {
    QCoreApplication *app = nullptr;
    // Sarılan komut varsa uygulamanın ömrü ONA bağlıdır, inhibit'e değil:
    // "--battery-stop" pil geçişinde ENGELLEMEYİ bırakır, İŞİ değil.
    QProcess *child = nullptr;
    int childRc = 0;
    bool endActionFailed = false;
    int caughtSignal = 0;          // sarılan komut sürerken gelen ilk sinyal

    // Pil politikası (yalnızca --battery-* verildiyse). Duraklama app'i
    // SONLANDIRMAZ: activeChanged→quit hattı bunu paused() ile ayırt eder.
    BatteryGuard *guard = nullptr;
    bool paused() const { return guard && guard->paused(); }

    bool childRunning() const { return child && child->state() != QProcess::NotRunning; }
    // Tüm çıkış kararları buradan geçer: sarılan komut sürerken app kapanırsa
    // QProcess yıkımı komutu ÖLDÜRÜR (yedekleme yarıda kesilir).
    // Queued: already on battery at the start, the session ends before exec(),
    // where a direct quit() is lost and the process would never end.
    void quitUnlessChild() const
    {
        if (!childRunning())
            QMetaObject::invokeMethod(app, []{ QCoreApplication::quit(); }, Qt::QueuedConnection);
    }
};

static int runCli(int argc, char **argv)
{
    // Durum satırları stdout'a, uyarılar stderr'e gider. stdout boruya/log
    // dosyasına yazarken tam tamponludur: "uyarı" satırı "uyanık tutuluyor"
    // satırından ÖNCE görünür ve sıra ters okunur. Satır tamponu bunu kapatır;
    // CLI çıktısı zaten satır satır ve seyrek, maliyeti yoktur.
    setvbuf(stdout, nullptr, _IOLBF, 0);
    QCoreApplication app(argc, argv);
    app.setApplicationVersion(UYKUSUZ_VERSION);
    CliSession s;
    s.app = &app;

    // "--" sonrası SARILAN KOMUTA aittir; parser dahil hiçbir tarama oraya
    // bakmaz. Aksi hâlde "uykusuz run -- ./betik.sh stop" çağrısı "stop"
    // komutu sanılır ve sarılan komut hiç çalışmaz.
    const ArgSplit::Result parts = ArgSplit::split(app.arguments());
    const ArgSplit::CliView cv =
        ArgSplit::view(parts.before.mid(1));   // argv[0] sınıflandırılmaz

    if (wantsHelp(cv)) {
        initI18n(langFromArgs(parts.before));
        printHelp();
        return 0;
    }
    if (wantsVersion(cv)) {
        printf("uykusuz %s\n", UYKUSUZ_VERSION);
        return 0;
    }

    // GUI'yi kontrol eden komutlar (çalışan pencereye iletilir)
    if (!isKnownCommand(cv.command)) {
        initI18n(langFromArgs(parts.before));
        fprintf(stderr, "%s\n",
                T("cli_unknown_cmd").arg(TextSanitize::forTerminal(cv.command))
                    .toUtf8().constData());
        return 2;
    }

    for (const auto &pair : { std::pair<const char*, const char*>{"toggle", "TOGGLE"},
                              {"stop", "STOP"}, {"start", "START"} }) {
        if (cv.command == QLatin1String(pair.first)) {
            initI18n(langFromArgs(parts.before));
            const QString sock = Ipc::socketPath();
            if (sock.isEmpty()) {
                fprintf(stderr, "%s\n", T("err_ipc_off").arg(getuid()).toUtf8().constData());
                return 1;
            }
            if (Ipc::send(sock, QString::fromLatin1(pair.second)))
                return 0;
            fprintf(stderr, "%s\n", T("cli_no_window").toUtf8().constData());
            return 1;
        }
    }

    QCommandLineParser p;
    p.addPositionalArgument("command", "run | status | paths | install | uninstall | help");
    const CliOptions opts;   // ArgSplit ile aynı tablo
    const QCommandLineOption &forOpt = opts.forOpt, &untilOpt = opts.untilOpt,
        &pidOpt = opts.pidOpt, &nameOpt = opts.nameOpt, &screenOpt = opts.screenOpt,
        &endOpt = opts.endOpt, &battOpt = opts.battOpt, &battResumeOpt = opts.battResumeOpt,
        &warnOpt = opts.warnOpt, &jsonOpt = opts.jsonOpt, &langOpt = opts.langOpt,
        &yesOpt = opts.yesOpt, &keepDataOpt = opts.keepDataOpt, &dryRunOpt = opts.dryRunOpt;
    p.addOptions(opts.all());
    // process() DEĞİL parse(): process() hata durumunda kendisi exit(1)
    // yapar; oysa belgelenmiş sözleşme "kullanım hatası = 2"dir.
    // Sarılan komut parser'a hiç girmez.
    if (!p.parse(parts.before)) {
        initI18n(langFromArgs(parts.before));
        fprintf(stderr, "%s\n",
                T("cli_usage_error").arg(TextSanitize::forTerminal(p.errorText())).toUtf8().constData());
        return 2;
    }

    initI18n(p.isSet(langOpt) ? p.value(langOpt) : QString());

    const QStringList pos = p.positionalArguments();
    const QString cmd = pos.isEmpty() ? QString() : pos.first();

    if (cmd.isEmpty()) { printHelp(); return 0; }
    // No free positionals after install/uninstall: "uninstall dry-run" must
    // not run a real uninstall.
    if ((cmd == "install" || cmd == "uninstall") && pos.size() > 1) {
        fprintf(stderr, "%s\n",
                T("cli_extra_args").arg(TextSanitize::forTerminal(pos.at(1))).toUtf8().constData());
        return 2;
    }
    if (cmd == "install")
        return runInstall();
    if (cmd == "uninstall") {
        if (p.isSet(yesOpt) && p.isSet(keepDataOpt)) {
            fprintf(stderr, "%s\n", T("cli_yes_keep_conflict").toUtf8().constData());
            return 2;
        }
        return runUninstall(p.isSet(yesOpt), p.isSet(keepDataOpt), p.isSet(dryRunOpt));
    }
    if (cmd == "paths") {
        printPaths();
        return 0;
    }
    if (cmd == "status") {
        if (p.isSet(jsonOpt)) printStatusJson();
        else printStatus();
        return 0;
    }
    if (cmd != "run") {
        fprintf(stderr, "%s\n", T("cli_unknown_cmd").arg(TextSanitize::forTerminal(cmd)).toUtf8().constData());
        return 2;
    }
    // "run" sonrası serbest pozisyonel yok; sarılan komut yalnızca "--" ile
    // verilir (yardım metniyle bire bir).
    if (pos.size() > 1) {
        fprintf(stderr, "%s\n",
                T("cli_extra_args").arg(TextSanitize::forTerminal(pos.at(1))).toUtf8().constData());
        return 2;
    }

    // süre
    if (p.isSet(forOpt) && p.isSet(untilOpt)) {
        fprintf(stderr, "%s\n", T("cli_for_until_conflict").toUtf8().constData());
        return 2;
    }
    std::optional<qint64> dur = 0;     // 0: no time limit
    if (p.isSet(forOpt))        dur = TimeParse::duration(p.value(forOpt));
    else if (p.isSet(untilOpt)) dur = TimeParse::until(p.value(untilOpt));
    if (!dur) {
        fprintf(stderr, "%s\n",
                T("cli_invalid_duration")
                    .arg(TimeParse::kMaxDurationSecs / 86400).toUtf8().constData());
        return 2;
    }

    // eylem
    auto ea = InhibitorController::EndAction::Release;
    if (p.isSet(endOpt)) {
        const QString e = p.value(endOpt).toLower();
        if (e == "suspend") ea = InhibitorController::EndAction::Suspend;
        else if (e == "hibernate") ea = InhibitorController::EndAction::Hibernate;
        else if (e == "poweroff") ea = InhibitorController::EndAction::PowerOff;
        else {
            fprintf(stderr, "%s\n", T("cli_end_invalid").toUtf8().constData());
            return 2;
        }
    }

    const QStringList cmdArgs = parts.after;   // sarılacak komut

    // One thing to wait for: the others would be silently ignored.
    if (int(p.isSet(pidOpt)) + int(p.isSet(nameOpt)) + int(!cmdArgs.isEmpty()) > 1) {
        fprintf(stderr, "%s\n", T("cli_wait_conflict").toUtf8().constData());
        return 2;
    }

    // pid modunda süreci baştan doğrula (gereksiz acquire olmasın)
    if (cmdArgs.isEmpty() && p.isSet(pidOpt)) {
        if (ProcUtil::pidStartTime(p.value(pidOpt).toLongLong()) <= 0) {
            fprintf(stderr, "%s\n",
                    T("cli_pid_dead").arg(TextSanitize::forTerminal(p.value(pidOpt))).toUtf8().constData());
            return 2;
        }
    }
    if (cmdArgs.isEmpty() && p.isSet(nameOpt)) {
        if (!ProcUtil::nameRunning(p.value(nameOpt))) {
            fprintf(stderr, "%s\n",
                    T("cli_name_dead").arg(TextSanitize::forTerminal(p.value(nameOpt))).toUtf8().constData());
            return 2;
        }
    }

    bool warnOk = false;
    const qint64 warnMin = p.value(warnOpt).toLongLong(&warnOk);
    if (!warnOk || warnMin < 0 || warnMin > 24LL * 60) {
        fprintf(stderr, "%s\n", T("cli_warn_invalid").toUtf8().constData());
        return 2;
    }

    InhibitorController ctl;

    QObject::connect(&ctl, &InhibitorController::error, &app, [](const QString &m){
        fprintf(stderr, "%s\n",
                T("cli_warn").arg(TextSanitize::forTerminal(m)).toUtf8().constData());
    });

    QObject::connect(&ctl, &InhibitorController::activeChanged, &app, [&s](bool a){
        if (!a && !s.paused())
            s.quitUnlessChild();
    });

    // #5: yıkıcı eylem başarısızsa çıkış kodu bunu YANSITMALI (man: 1).
    QObject::connect(&ctl, &InhibitorController::endActionPerformed, &app,
                     [&s](InhibitorController::EndAction a, bool ok){
        if (ok) return;
        s.endActionFailed = true;
        QString key = "notify_end_suspend_fail";
        if (a == InhibitorController::EndAction::Hibernate) key = "notify_end_hibernate_fail";
        else if (a == InhibitorController::EndAction::PowerOff) key = "notify_end_poweroff_fail";
        fprintf(stderr, "%s\n", T("cli_warn").arg(T(key)).toUtf8().constData());
    });

    QObject::connect(&ctl, &InhibitorController::endActionWarning, &app,
                     [](InhibitorController::EndAction a, qint64 secsLeft){
        QString actKey = "end_suspend";
        if (a == InhibitorController::EndAction::Hibernate) actKey = "end_hibernate";
        else if (a == InhibitorController::EndAction::PowerOff) actKey = "end_poweroff";
        fprintf(stderr, "%s\n",
                T("cli_end_warning_in").arg(T(actKey), TimeParse::approxLeft(secsLeft))
                    .toUtf8().constData());
    });

    // The command or the watched process is over.
    const auto finish = [&s, &ctl](InhibitorController::EndAction a) {
        if (s.guard)
            s.guard->cancelPending();
        ctl.finish(a);
        if (!ctl.isActive())
            s.quitUnlessChild();
    };

    // Sarılan komut sürerken sinyal uygulamayı KAPATMAZ: kapatmak QProcess
    // yıkımıyla komutu öldürür ve 0 döndürürdü. Kaynağa göre:
    //  - Bir süreç gönderdi (kill/sigqueue: yalnız bize geldi) → komuta
    //    AYNEN iletilir; iletilmeseydi komut sonsuza dek beklenirdi.
    //  - Çekirdek üretti (terminaldeki Ctrl+C) → çekirdek onu ön plan
    //    grubundaki komuta ZATEN yolladı; iletmek ikinci kopyadır ve birçok
    //    araç ikinci Ctrl+C'yi "zorla kapat" sayar (1.6.2 hatası). Yalnızca
    //    beklenir.
    // İkinci sinyal (her iki kaynakta) komutu zorla bitirir. Her durumda çıkış
    // kodu komutun kodudur.
    installSignalPipe(&app, [&s](int sig, bool fromKernel){
        if (!s.childRunning()) {
            s.app->quit();
            return;
        }
        if (s.caughtSignal != 0) {
            s.child->kill();
            return;
        }
        s.caughtSignal = sig;
        if (fromKernel)
            return;
        ::kill(static_cast<pid_t>(s.child->processId()), sig);
        fprintf(stderr, "%s\n", T("cli_signal_forwarded").toUtf8().constData());
    });

    // pil-durdurma / pil-devam
    BatteryMonitor *batt = nullptr;
    BatteryGuard::Policy battPolicy;
    battPolicy.release = true;          // CLI'de eşik yok: pile geçince bırak
    battPolicy.resume = p.isSet(battResumeOpt);
    const auto reportVerdict = [](BatteryGuard::Verdict v) {
        if (v == BatteryGuard::Verdict::Paused)
            fprintf(stderr, "%s\n", T("cli_battery_suspended").toUtf8().constData());
        else if (v == BatteryGuard::Verdict::Released)
            fprintf(stderr, "%s\n", T("cli_battery_release").toUtf8().constData());
    };
    if (p.isSet(battOpt) || battPolicy.resume) {
        batt = new BatteryMonitor(BatteryMonitor::Init::Blocking, &app);
        if (!batt->available())
            fprintf(stderr, "%s\n",
                    T("cli_warn").arg(T("battery_unavailable")).toUtf8().constData());
        s.guard = new BatteryGuard(&ctl, &app);
        QObject::connect(batt, &BatteryMonitor::onBatteryChanged, &app,
                         [&s, batt, battPolicy, reportVerdict](bool onBat){
            s.guard->powerChanged(onBat);
            if (onBat)
                reportVerdict(s.guard->evaluate(true, batt->percentage(), battPolicy));
        });
        QObject::connect(s.guard, &BatteryGuard::resumeFinished, &app,
                         [&s, finish, ea](BatteryGuard::ResumeResult r){
            switch (r) {
            case BatteryGuard::ResumeResult::Resumed:
                fprintf(stderr, "%s\n", T("cli_battery_resumed").toUtf8().constData());
                return;
            case BatteryGuard::ResumeResult::Expired:
                // Yıkıcı eylem ARTIK çalıştırılmaz (gecikmiş kapatma, kapatma değildir).
                // A running command still has its end action ahead.
                if (!s.childRunning() || ea == InhibitorController::EndAction::Release)
                    fprintf(stderr, "%s\n", T("notify_battery_expired").toUtf8().constData());
                break;
            case BatteryGuard::ResumeResult::TargetGone:
                finish(ea);
                return;
            case BatteryGuard::ResumeResult::Failed:
                break;
            }
            s.quitUnlessChild();
        });
    }

    // süreç izleme modunu controller'a bildir (pid/name). pid modunda kimlik
    // (başlangıç zamanı) burada sabitlenir; yukarıdaki kontrol ile
    // bu an arasında süreç öldüyse setWatch false döner ve oturum açılmaz —
    // kimliksiz PID izlemek geri dönüşüm yarışına açıktır.
    if (cmdArgs.isEmpty() && p.isSet(pidOpt)) {
        if (!ctl.setWatch(InhibitorController::WatchMode::Pid, p.value(pidOpt).toLongLong(),
                          QString())) {
            fprintf(stderr, "%s\n",
                    T("cli_pid_dead").arg(TextSanitize::forTerminal(p.value(pidOpt))).toUtf8().constData());
            return 2;
        }
    } else if (cmdArgs.isEmpty() && p.isSet(nameOpt)) {
        ctl.setWatch(InhibitorController::WatchMode::Name, 0, p.value(nameOpt));
    }

    ctl.setEndWarning(warnMin * 60);
    // "--for" geçen süredir (Monotonic: saat değişimi etkilemez);
    // "--until" duvar saatidir (Wall: 08:30 her koşulda 08:30).
    const auto clockKind = p.isSet(untilOpt) ? InhibitorController::Clock::Wall
                                             : InhibitorController::Clock::Monotonic;
    // With a command the timer only releases: the action waits for the command.
    ctl.start(p.isSet(screenOpt), *dur,
              cmdArgs.isEmpty() ? ea : InhibitorController::EndAction::Release, clockKind);
    if (!ctl.isActive()) {
        fprintf(stderr, "%s\n", T("cli_inhibit_failed").toUtf8().constData());
        return 1;
    }
    // --- komut sarma (-- cmd): süreç bitince bırak ---
    if (!cmdArgs.isEmpty()) {
        s.child = new QProcess(&app);
        s.child->setProcessChannelMode(QProcess::ForwardedChannels);
        QObject::connect(s.child, &QProcess::finished, &app,
                         [&s, finish, ea](int code, QProcess::ExitStatus status){
            // Sinyalle ölen komutun Qt'deki "kodu" sinyal numarasıdır (SIGINT=2,
            // belgelenmiş "kullanım hatası" ile çakışır). Kabuk kuralı: 128+n.
            s.childRc = status == QProcess::CrashExit ? 128 + code : code;
            // Interrupted by the user: no end action.
            finish(s.caughtSignal != 0 ? InhibitorController::EndAction::Release : ea);
        });
        printf("%s\n", T("cli_wrap_running")
                   .arg(TextSanitize::forTerminal(cmdArgs.join(' ')), ctl.backendName()).toUtf8().constData());
        s.child->start(cmdArgs.first(), cmdArgs.mid(1));
        if (!s.child->waitForStarted(3000)) {
            fprintf(stderr, "%s\n",
                    T("cli_start_failed").arg(TextSanitize::forTerminal(cmdArgs.first())).toUtf8().constData());
            ctl.stop();
            return 127;
        }
    } else if (p.isSet(pidOpt)) {
        printf("%s\n", T("cli_pid_running")
                   .arg(TextSanitize::forTerminal(p.value(pidOpt)), ctl.backendName()).toUtf8().constData());
    } else if (p.isSet(nameOpt)) {
        printf("%s\n", T("cli_name_running")
                   .arg(TextSanitize::forTerminal(p.value(nameOpt)), ctl.backendName()).toUtf8().constData());
    } else if (*dur > 0) {
        printf("%s\n", T("cli_timed_running")
                   .arg(QString::number(*dur), ctl.backendName()).toUtf8().constData());
    } else {
        printf("%s\n", T("cli_indef_running")
                   .arg(ctl.backendName()).toUtf8().constData());
    }

    // Makine ZATEN pildeyse onBatteryChanged hiç gelmez; mevcut durum şimdi
    // değerlendirilir (aksi hâlde --battery-stop sessizce etkisiz kalırdı).
    // Durum satırından SONRA: "duraklatıldı" bilgisi "uyanık tutuluyor"
    // satırının altında kalmalı, üstünde değil.
    if (batt && batt->onBattery()) {
        s.guard->powerChanged(true);
        reportVerdict(s.guard->evaluate(true, batt->percentage(), battPolicy));
    }

    const int rc = app.exec();
    printf("%s\n", T("cli_released").toUtf8().constData());
    if (s.endActionFailed)
        return 1;                     // man: yıkıcı eylem başarısız = çalışma hatası
    return s.child ? s.childRc : rc;
}

// ---- GUI ----

static int runGui(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationDisplayName("Uykusuz");
    app.setApplicationVersion(UYKUSUZ_VERSION);
    app.setDesktopFileName("uykusuz");
    QApplication::setQuitOnLastWindowClosed(false);

    const QStringList a = app.arguments();
    initI18n(langFromArgs(a));   // "--lang xx" ve "--lang=xx"

    // Zaten çalışan bir örnek varsa pencereyi öne getirmesini isteyip çık.
    const QString sockPath = Ipc::socketPath();
    if (Ipc::send(sockPath, QStringLiteral("SHOW"), 200))
        return 0;

    // Soket pencereden ÖNCE dinlenir: eşzamanlı ikinci açılış bizi bulsun.
    // Komutlar olay döngüsünden, yani pencere kurulduktan sonra işlenir.
    MainWindow *window = nullptr;
    IpcServer server([&window](const QString &cmd) { return window->handleIpc(cmd); });
    if (sockPath.isEmpty()) {
        fprintf(stderr, "%s\n", T("err_ipc_off").arg(getuid()).toUtf8().constData());
    } else if (!server.listen(sockPath)) {
        // Ölümcül değil: uygulama IPC'siz de çalışır, ama sessiz kalmaz.
        fprintf(stderr, "%s\n",
                T("err_ipc_listen").arg(server.errorString()).toUtf8().constData());
    }

    const bool hidden = a.contains("--hidden");
    MainWindow w;
    window = &w;

    if (hidden)
        w.startHidden();   // tepsi yoksa/gecikirse pencere küçültülmüş açılır
    else
        w.show();
    return app.exec();
}

int main(int argc, char *argv[])
{
    QStringList raw;
    raw.reserve(argc);
    for (int i = 1; i < argc; ++i)
        raw << QString::fromLocal8Bit(argv[i]);

    // CLI/GUI ayrımı da "--" öncesine bakar ve seçenek değerlerini atlar.
    return isCli(ArgSplit::view(ArgSplit::split(raw).before))
        ? runCli(argc, argv) : runGui(argc, argv);
}
