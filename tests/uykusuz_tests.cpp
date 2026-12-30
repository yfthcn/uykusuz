// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>
#include <QCoreApplication>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>
#include <QRegularExpression>
#include <pthread.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <optional>

#include "TimeParse.h"
#include "Translator.h"
#include "ProcUtil.h"
#include "ArgSplit.h"
#include "AutoTrigger.h"
#include "CliOptions.h"
#include "Autostart.h"
#include "TextSanitize.h"
#include "InhibitBackend.h"
#include "InhibitorController.h"
#include "BatteryGuard.h"
#include "SettingsStore.h"
#include "StatusReader.h"
#include "BatteryMonitor.h"
#include "UpdateCheck.h"
#include "IpcServer.h"
#include "Notifier.h"
#include "PathRegistry.h"
#include "FlatToml.h"
#include "SelfPath.h"
#include "Installer.h"
#include "Uninstaller.h"
#include <QLocalServer>
#include <QLocalSocket>
#include <QThread>
#include <QElapsedTimer>
#include <QTimer>
#include <QStandardPaths>
#include <QTimeZone>
#include <QJsonObject>
#include <QProcess>
#include <QJsonArray>

// ---- TimeParse -------------------------------------------------------------
class TestTimeParse : public QObject {
    Q_OBJECT
private slots:
    void durations() {
        QCOMPARE(TimeParse::duration("90m"), qint64(5400));
        QCOMPARE(TimeParse::duration("2h"), qint64(7200));
        QCOMPARE(TimeParse::duration("3600"), qint64(3600));
        QCOMPARE(TimeParse::duration("45s"), qint64(45));
    }
    void invalidDurations() {
        QVERIFY(!TimeParse::duration("abc"));
        QVERIFY(!TimeParse::duration(""));
        QVERIFY(!TimeParse::duration("-5"));
        // REGRESYON: "--for 0" sessizce süresiz moda dönüşüyordu.
        QVERIFY(!TimeParse::duration("0"));
        QVERIFY(!TimeParse::duration("0h"));
    }

    // --- REGRESYON: çarpma taşması ---
    // "3000000000000000h" * 3600 qint64'e sığmaz; eskiden ok=true ile
    // negatif saniye dönüyordu (işaretli taşma = UB).
    void overflowingDurationIsRejected() {
        QVERIFY2(!TimeParse::duration("3000000000000000h"), "qint64 tasmasi gecerli sayilmamali");
        QVERIFY(!TimeParse::duration("2562047788015216h"));
        QVERIFY(!TimeParse::duration("1000000000000000000m"));
        QVERIFY(!TimeParse::duration("9223372036854775807"));
    }

    // --- REGRESYON: üst sınır (kritik bulgu #1'in ikinci savunma hattı) ---
    void durationAboveMaxIsRejected() {
        QVERIFY2(!TimeParse::duration(QString::number(TimeParse::kMaxDurationSecs + 1)), "kMaxDurationSecs ustu reddedilmeli");
        QCOMPARE(TimeParse::duration(QString::number(TimeParse::kMaxDurationSecs)), TimeParse::kMaxDurationSecs);   // tam sınır kabul edilir
    }

    void untilFuture() {
        const auto s = TimeParse::until("23:59");
        QVERIFY(s && *s > 0 && *s <= 24 * 3600);
    }
    // REGRESSION: rounded down, the last second before the target gave 0, and
    // 0 means "indefinite".
    void secsUntilRoundsUpAndIsNeverZero() {
        const QDate d(2026, 3, 10);
        const QTime target(8, 30);
        const auto at = [&](int h, int m, int s, int ms) {
            return TimeParse::secsUntil(QDateTime(d, QTime(h, m, s, ms), QTimeZone::utc()), target);
        };
        QCOMPARE(at(8, 29, 59, 500), qint64(1));
        QCOMPARE(at(8, 29, 59, 999), qint64(1));
        QCOMPARE(at(8, 29, 58, 999), qint64(2));
        QCOMPARE(at(8, 29, 0, 0), qint64(60));
        QCOMPARE(at(8, 30, 0, 0), qint64(86400));        // exactly now: tomorrow
        QCOMPARE(at(8, 30, 0, 1), qint64(86400));
        QCOMPARE(at(8, 30, 1, 0), qint64(86399));
        QCOMPARE(at(23, 30, 0, 0), qint64(9 * 3600));    // across midnight
        QCOMPARE(at(23, 59, 59, 700), qint64(8 * 3600 + 1801));
    }
    // Uyarı metni: 60 sn altında saniye, üstünde yukarı yuvarlanmış dakika.
    // REGRESYON: "--for 4 --warn 1" çıktısı "~1 dk sonra" diyordu.
    void approxLeftText() {
        Translator::instance().setLanguage("en");
        QCOMPARE(TimeParse::approxLeft(4), QString("4 s"));
        QCOMPARE(TimeParse::approxLeft(0), QString("0 s"));
        QCOMPARE(TimeParse::approxLeft(59), QString("59 s"));
        QCOMPARE(TimeParse::approxLeft(60), QString("~1 min"));
        QCOMPARE(TimeParse::approxLeft(61), QString("~2 min"));
        Translator::instance().setLanguage("tr");
        QCOMPARE(TimeParse::approxLeft(4), QString("4 sn"));
        QCOMPARE(TimeParse::approxLeft(120), QString("~2 dk"));
    }
    void untilInvalid() {
        QVERIFY(!TimeParse::until("nope"));
    }
    void untilSingleDigitHour() {
        // Yardım metni HH:mm der ama "8:30" da kabul edilir.
        const auto s = TimeParse::until("8:30");
        QVERIFY(s && *s > 0 && *s <= 24 * 3600);
    }
};

// ---- ArgSplit --------------------------------------------------------------
// REGRESYON: "--" sonrasindaki sarilan komut, CLI/yardim taramalarina
// karismamali.
class TestArgSplit : public QObject {
    Q_OBJECT
private slots:
    void noSeparator() {
        const auto r = ArgSplit::split({ "uykusuz", "run", "--for", "2h" });
        QCOMPARE(r.before, QStringList({ "uykusuz", "run", "--for", "2h" }));
        QVERIFY(r.after.isEmpty());
    }
    void separatorSplitsOnce() {
        const auto r = ArgSplit::split({ "uykusuz", "run", "--", "/bin/echo", "stop" });
        QCOMPARE(r.before, QStringList({ "uykusuz", "run" }));
        QCOMPARE(r.after, QStringList({ "/bin/echo", "stop" }));
    }
    void wrappedCommandKeepsItsOwnFlags() {
        // "-h" sarilan komuta ait; yardim ekrani tetiklememeli
        const auto r = ArgSplit::split({ "uykusuz", "run", "--", "/bin/echo", "-h" });
        QVERIFY(!r.before.contains("-h"));
        QCOMPARE(r.after, QStringList({ "/bin/echo", "-h" }));
    }
    void secondSeparatorBelongsToCommand() {
        const auto r = ArgSplit::split({ "uykusuz", "run", "--", "sh", "-c", "--", "x" });
        QCOMPARE(r.after, QStringList({ "sh", "-c", "--", "x" }));
    }
    void trailingSeparator() {
        const auto r = ArgSplit::split({ "uykusuz", "run", "--" });
        QVERIFY(r.after.isEmpty());
    }

    // --- REGRESYON: seçenek DEĞERLERİ komut sanılıyordu ---
    // "uykusuz run --name stop" çalışan GUI'ye STOP gönderiyordu,
    // "run --name help" yardım basıp çıkıyordu.
    void optionValuesAreNotCommands() {
        const auto v = ArgSplit::view({ "run", "--name", "stop" });
        QCOMPARE(v.command, QString("run"));
        QVERIFY(!v.options.contains("stop"));

        const auto v2 = ArgSplit::view({ "run", "-n", "help" });
        QCOMPARE(v2.command, QString("run"));

        const auto v3 = ArgSplit::view({ "run", "--for", "toggle" });
        QCOMPARE(v3.command, QString("run"));
    }
    void firstPositionalIsCommand() {
        const auto v = ArgSplit::view({ "--lang", "en", "status" });
        QCOMPARE(v.command, QString("status"));
        QVERIFY(v.options.contains("--lang"));
    }
    void equalsFormIsSelfContained() {
        const auto v = ArgSplit::view({ "--lang=en", "status" });
        QCOMPARE(v.command, QString("status"));
        QVERIFY(v.options.contains("--lang"));
    }
    void flagsAreCollected() {
        const auto v = ArgSplit::view({ "run", "-s", "--battery-stop", "-h" });
        QCOMPARE(v.command, QString("run"));
        QVERIFY(v.options.contains("-s"));
        QVERIFY(v.options.contains("--battery-stop"));
        QVERIFY(v.options.contains("-h"));
    }
    // Değer alan seçenekler TEK tablodan (CliOptions) gelir; parser da
    // ArgSplit de oradan kurulur. Eskiden iki elle eşlenen liste vardı —
    // parser'a eklenip ArgSplit'e eklenmeyen bir seçeneğin değeri komut
    // sanılırdı ("run --yeni stop" GUI'ye STOP gönderirdi).
    void valuedSwitchesComeFromParserTable() {
        const QStringList &v = CliOptions::valuedSwitches();
        for (const char *sw : { "-f", "--for", "-u", "--until", "-p", "--pid", "-n",
                                "--name", "-e", "--end", "--lang", "--warn" })
            QVERIFY2(v.contains(QLatin1String(sw)), sw);
        for (const char *sw : { "-s", "--screen", "--json", "--battery-stop",
                                "--battery-resume", "--gui", "--hidden" })
            QVERIFY2(!v.contains(QLatin1String(sw)), sw);
        const CliOptions o;
        for (const QCommandLineOption &opt : o.all()) {
            for (const QString &n : opt.names()) {
                const QString sw = (n.size() == 1 ? QStringLiteral("-") : QStringLiteral("--")) + n;
                QCOMPARE(v.contains(sw), !opt.valueName().isEmpty());
            }
        }
        QCOMPARE(ArgSplit::view({ "--warn", "5", "status" }).command, QString("status"));
    }
    void emptyArgs() {
        const auto v = ArgSplit::view({});
        QVERIFY(v.command.isEmpty());
        QVERIFY(v.options.isEmpty());
    }
};

// ---- TextSanitize ----------------------------------------------------------
// REGRESYON: D-Bus'tan gelen "who" alani ham olarak TTY'ye basiliyordu.
class TestTextSanitize : public QObject {
    Q_OBJECT
private slots:
    void stripsControlCharacters() {
        QCOMPARE(TextSanitize::forTerminal(QString("ab\x1b[31mc")), QString("ab[31mc"));
        QCOMPARE(TextSanitize::forTerminal(QString("a\rb\nc")), QString("abc"));
        QCOMPARE(TextSanitize::forTerminal(QString("a\tb")), QString("a\tb"));
        QCOMPARE(TextSanitize::forTerminal(QString("normal")), QString("normal"));
    }
    // C1 has its own CSI (U+009B): "\u009b31m" is ESC[31m on terminals that
    // read 8-bit controls.
    void stripsC1Controls() {
        QCOMPARE(TextSanitize::forTerminal(QStringLiteral(u"a\u009b31mb\u0085c\u0080\u009f")),
                 QStringLiteral(u"a31mbc"));
        QCOMPARE(TextSanitize::forTerminal(QStringLiteral(u"\u00a0\u00e9")),
                 QStringLiteral(u"\u00a0\u00e9"));
    }
    // Bidi controls reorder what the terminal shows (a path that reads
    // differently from what it is).
    void stripsBidiControls() {
        QCOMPARE(TextSanitize::forTerminal(QStringLiteral(
                     u"a\u202ab\u202bc\u202cd\u202de\u202ef\u2066g\u2067h\u2068i\u2069j"
                     u"\u200ek\u200fl\u061cm")),
                 QStringLiteral(u"abcdefghijklm"));
        // Neighbours stay: U+200D, U+2070, U+202F and an Arabic letter.
        QCOMPARE(TextSanitize::forTerminal(QStringLiteral(u"\u200d\u2069\u2070\u202f\u0627")),
                 QStringLiteral(u"\u200d\u2070\u202f\u0627"));
    }
    // `status --json`: QJsonDocument escapes C0 but writes C1 and bidi
    // controls as raw UTF-8. They become \uXXXX escapes; the value is kept.
    void escapesJsonControls() {
        const QString who = QStringLiteral(u"a\u009b\u202e\u007f\u00e9\u00a0b");
        QJsonObject o;
        o.insert(QStringLiteral("who"), who);
        const QByteArray out =
            TextSanitize::escapeJsonControls(QJsonDocument(o).toJson(QJsonDocument::Indented));
        QVERIFY2(!out.contains("\xc2\x9b"), out.constData());      // U+009B
        QVERIFY2(!out.contains("\xe2\x80\xae"), out.constData());  // U+202E
        QVERIFY2(!out.contains("\x7f"), out.constData());
        QVERIFY2(out.contains("\xc3\xa9" "\xc2\xa0"), out.constData());   // \u00e9, NBSP stay raw
        QJsonParseError err;
        const QJsonDocument back = QJsonDocument::fromJson(out, &err);
        QCOMPARE(err.error, QJsonParseError::NoError);
        QCOMPARE(back.object().value(QStringLiteral("who")).toString(), who);
    }
};

// ---- Autostart -------------------------------------------------------------
// REGRESYON: Exec satiri tirnaksiz ve % kacissizdi; yazma hatasi
// sessizce yutuluyordu.
class TestAutostart : public QObject {
    Q_OBJECT
private slots:
    void quotesPathAndEscapesPercent() {
        const QString line = Autostart::execLine("/home/a b/uykusuz%x");
        QCOMPARE(line, QString("Exec=\"/home/a b/uykusuz%%x\" --hidden"));
    }
    void writesAndRemoves() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("autostart/uykusuz.desktop");
        QVERIFY(!Autostart::isEnabled(path));
        QVERIFY2(Autostart::setEnabled(path, true, "/usr/bin/uykusuz"), "yazma basarili olmali");
        QVERIFY(Autostart::isEnabled(path));

        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString body = QString::fromUtf8(f.readAll());
        QVERIFY(body.contains("Exec=\"/usr/bin/uykusuz\" --hidden"));
        QVERIFY(body.startsWith("[Desktop Entry]"));
        f.close();

        QVERIFY(Autostart::setEnabled(path, false, "/usr/bin/uykusuz"));
        QVERIFY(!Autostart::isEnabled(path));
    }
    void reportsFailureInsteadOfSwallowing() {
        // yazilamayan yol => false donmeli (eskiden sessizce return ediliyordu)
        QVERIFY(!Autostart::setEnabled("/proc/olmaz/uykusuz.desktop", true, "/usr/bin/uykusuz"));
    }
    void defaultPathComesFromRegistry() {
        QCOMPARE(Autostart::defaultPath(), PathRegistry::path(PathRegistry::Kind::Autostart));
    }
};

// ---- SelfPath ----------------------------------------------------------------
// Inside an AppImage applicationFilePath() is the binary in the temporary
// mount; the file to install or point autostart at is $APPIMAGE. $APPIMAGE
// counts only when the running binary sits inside $APPDIR: a child of some
// other AppImage (a terminal in an AppImage editor) inherits both variables.
class TestSelfPath : public QObject {
    Q_OBJECT
    static constexpr const char *kAppImage = "/home/u/Downloads/uykusuz-2.1.0-linux-x86_64.AppImage";

    // SelfPath::get() and isAppImage() with APPIMAGE=kAppImage and the given APPDIR.
    static std::pair<QString, bool> withAppDir(const QString &appDir) {
        qputenv("APPIMAGE", kAppImage);
        qputenv("APPDIR", appDir.toLocal8Bit());
        const std::pair<QString, bool> r{SelfPath::get(), SelfPath::isAppImage()};
        qunsetenv("APPIMAGE");
        qunsetenv("APPDIR");
        return r;
    }
private slots:
    void appImageWinsInsideItsAppDir() {
        const auto [p, isAppImage] = withAppDir(QCoreApplication::applicationDirPath());
        QCOMPARE(p, QString(kAppImage));
        QVERIFY(isAppImage);
    }
    void inheritedAppImageWithUnrelatedAppDirIsIgnored() {
        const auto [p, isAppImage] = withAppDir(QStringLiteral("/tmp/.mount_editorXYZ"));
        QCOMPARE(p, QCoreApplication::applicationFilePath());
        QVERIFY(!isAppImage);
    }
    void appImageWithoutAppDirIsIgnored() {
        const auto [p, isAppImage] = withAppDir(QString());
        QCOMPARE(p, QCoreApplication::applicationFilePath());
        QVERIFY(!isAppImage);
    }
    void appDirThroughASymlinkStillMatches() {
        // applicationFilePath() is resolved (/proc/self/exe); a symlinked
        // TMPDIR must not turn a real AppImage into a "dev build".
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString link = tmp.filePath(QStringLiteral("mount"));
        QVERIFY(QFile::link(QCoreApplication::applicationDirPath(), link));
        const auto [p, isAppImage] = withAppDir(link);
        QCOMPARE(p, QString(kAppImage));
        QVERIFY(isAppImage);
    }
    void otherwiseTheRunningBinary() {
        qunsetenv("APPIMAGE");
        QCOMPARE(SelfPath::get(), QCoreApplication::applicationFilePath());
        QVERIFY(!SelfPath::isAppImage());
    }
};

// ---- Translator ------------------------------------------------------------
// main() enables QStandardPaths test mode: the config folder is
// ~/.qttest/config, not the real ~/.config.

class TestTranslator : public QObject {
    Q_OBJECT
private slots:
    void switchesLanguage() {
        auto &tr = Translator::instance();
        tr.setLanguage("en");
        QCOMPARE(tr.t("btn_start"), QString("Start"));
        tr.setLanguage("tr");
        QCOMPARE(tr.t("btn_start"), QString("Başlat"));
        QCOMPARE(tr.code(), QString("tr"));
    }
    void missingKeyFallsBackToKey() {
        Translator::instance().setLanguage("en");
        QCOMPARE(Translator::instance().t("__yok__"), QString("__yok__"));
    }
    // Taban artık İngilizce: kurulu olmayan dil en'e düşer (tr'ye değil).
    void unknownLangFallsBackToEn() {
        Translator::instance().setLanguage("zz");
        QCOMPARE(Translator::instance().code(), QString("en"));
        QCOMPARE(Translator::instance().t("btn_start"), QString("Start"));
    }
    // REGRESYON: --lang degeri dogrudan yol birlestirmeye giriyordu.
    // "../lang/tr" would reach a real pack if it were joined to the path.
    void onlyEmbeddedCodesAreAccepted() {
        auto &tr = Translator::instance();
        for (const char *code : { "../x", "../lang/tr", "../../../etc/passwd", "tr/../hu", "TR", "" }) {
            tr.setLanguage("tr");
            tr.setLanguage(QLatin1String(code));
            QVERIFY2(tr.code() == "en", code);
            QVERIFY2(tr.t("btn_start") == "Start", code);
            QVERIFY2(Translator::pack(QLatin1String(code)).isEmpty(), code);
        }
    }
    void missingKeyFallsBackToEnglish() {
        const auto s = Translator::withFallback({ { "btn_start", "Démarrer" } });
        QCOMPARE(s.value("btn_start"), QString("Démarrer"));
        QCOMPARE(s.value("btn_stop"), QString("Stop"));
    }
    void onlyEmbeddedLanguagesAreAvailable() {
        const auto langs = Translator::instance().available();
        QCOMPARE(langs.size(), 3);
        QCOMPARE(langs.at(0).first, QString("tr"));
        QCOMPARE(langs.at(1).first, QString("en"));
        QCOMPARE(langs.at(2).first, QString("hu"));
        QCOMPARE(langs.at(2).second, QString("Magyar"));
    }
    // External pack folders are gone: a pack in the former user folder is
    // neither listed nor loaded.
    void packOutsideResourcesIsIgnored() {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                            + "/uykusuz/lang";
        QVERIFY(QDir().mkpath(dir));
        QFile f(dir + "/de.json");
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{ \"_name\": \"Deutsch\", \"btn_start\": \"Starten\" }");
        f.close();
        auto &tr = Translator::instance();
        tr.setLanguage("de");
        QCOMPARE(tr.code(), QString("en"));
        for (const auto &p : tr.available())
            QVERIFY(p.first != "de");
        QFile::remove(f.fileName());
    }
    // Embedded packs are used as they are, so they must be complete and clean:
    // the same keys and placeholders as en ('.arg()' would garble the output),
    // no '<' (QLabel renders rich text) and no control character (terminal
    // escapes in the CLI). tools/check_lang.py applies the same rules.
    static QStringList problems(const QMap<QString, QString> &ref,
                                const QMap<QString, QString> &pack) {
        static const QRegularExpression re(QStringLiteral("%(\\d+)"));
        const auto placeholders = [](const QString &s) {
            QSet<QString> out;
            for (const QRegularExpressionMatch &m : re.globalMatch(s))
                out.insert(m.captured(1));
            return out;
        };
        QStringList bad;
        for (const QString &key : ref.keys())
            if (!pack.contains(key))
                bad << key;
        for (auto it = pack.cbegin(); it != pack.cend(); ++it) {
            const QString &v = it.value();
            const bool control = std::any_of(v.cbegin(), v.cend(), [](QChar c) {
                return c != u'\n' && c != u'\t' && TextSanitize::isControl(c.unicode());
            });
            if (!ref.contains(it.key()) || v.isEmpty() || v.contains(u'<') || control
                || placeholders(v) != placeholders(ref.value(it.key())))
                bad << it.key();
        }
        return bad;
    }
    void embeddedPacksAreCompleteAndClean() {
        const auto en = Translator::pack("en");
        QVERIFY(en.size() > 100);
        for (const char *code : { "tr", "en", "hu" }) {
            const QStringList bad = problems(en, Translator::pack(QLatin1String(code)));
            QVERIFY2(bad.isEmpty(), qPrintable(QLatin1String(code) + ": " + bad.join(", ")));
        }
    }
    void packRulesCatchBadText() {
        const QMap<QString, QString> ref = {
            { "a", "Hello %1" }, { "b", "Plain" }, { "c", "Two %1 %2" },
            { "d", "x" }, { "e", "y" }, { "f", "multi\nline" }, { "g", "z" } };
        const QMap<QString, QString> pack = {
            { "a", "Merhaba %1" },            // iyi
            { "b", "<a href='x'>tıkla</a>" }, // zengin metin
            { "c", "İki %1" },                // %2 eksik
            { "d", "\x1b[31mkırmızı" },       // terminal kaçışı
            { "e", "" },                      // boş
            { "f", "çok\nsatır" },            // \n serbest
            { "zz", "bilinmeyen" } };         // referansta yok; "g" eksik
        QCOMPARE(problems(ref, pack), QStringList({ "g", "b", "c", "d", "e", "zz" }));
    }
    void bestMatchFollowsSystemLocale() {
        const QStringList codes = { "tr", "en", "hu", "pt_BR" };
        QCOMPARE(Translator::bestMatch({ "hu-HU", "en-US" }, codes), QString("hu"));
        QCOMPARE(Translator::bestMatch({ "pt-BR" }, codes), QString("pt_BR"));
        QCOMPARE(Translator::bestMatch({ "de-DE", "de" }, codes), QString("en"));
        QCOMPARE(Translator::bestMatch({ "tr" }, codes), QString("tr"));
        QCOMPARE(Translator::bestMatch({}, codes), QString("en"));
    }
    // REGRESYON: backend hata mesajlari Qt tr() ile yazilmisti ama .ts/.qm
    // altyapisi yok => --lang en'de bile Turkce kaliyordu.
    void backendErrorKeysAreTranslated() {
        Translator::instance().setLanguage("en");
        QVERIFY(Translator::instance().t("err_sleep_inhibit") != QString("err_sleep_inhibit"));
        QVERIFY(Translator::instance().t("err_screen_inhibit") != QString("err_screen_inhibit"));
        Translator::instance().setLanguage("tr");
    }
};

// ---- ProcUtil --------------------------------------------------------------
class TestProcUtil : public QObject {
    Q_OBJECT
private slots:
    void bogusPidHasNoStartTime() {
        QCOMPARE(ProcUtil::pidStartTime(2147480000), qint64(-1));
        QCOMPARE(ProcUtil::pidStartTime(-1), qint64(-1));
        QCOMPARE(ProcUtil::pidStartTime(0), qint64(-1));
    }
    void namesNonEmpty() {
        QVERIFY(!ProcUtil::runningNames().isEmpty());
    }
    void unknownNameNotRunning() {
        QVERIFY(!ProcUtil::nameRunning("kesinlikle_yok_boyle_bir_surec_123"));
    }
    // The automatic session asks about several apps in one scan; the answer
    // follows the list order, not the /proc order.
    void listNameReplacesVersionNumbers() {
        QCOMPARE(ProcUtil::listName("2.1.358", "claude"), QString("claude"));
        QCOMPARE(ProcUtil::listName("v1.2.0-beta", "tool"), QString("tool"));
        QCOMPARE(ProcUtil::listName("2.1.358", ""), QString("2.1.358"));
        QCOMPARE(ProcUtil::listName("python3.13", "script"), QString("python3.13"));
        QCOMPARE(ProcUtil::listName("7z", "x"), QString("7z"));
        QCOMPARE(ProcUtil::listName("chrome", "Main"), QString("chrome"));
    }
    void firstRunningFollowsListOrder() {
        const QString self = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
        const QString unknown = QStringLiteral("kesinlikle_yok_boyle_bir_surec_123");
        QCOMPARE(ProcUtil::firstRunning({ unknown, self }), self);
        QCOMPARE(ProcUtil::firstRunning({ unknown }), QString());
        QCOMPARE(ProcUtil::firstRunning({}), QString());

        QProcess p;
        p.start(QStringLiteral("sleep"), { QStringLiteral("30") });
        QVERIFY(p.waitForStarted());
        QTRY_COMPARE(ProcUtil::firstRunning({ QStringLiteral("sleep"), self }), QString("sleep"));
        QCOMPARE(ProcUtil::firstRunning({ self, QStringLiteral("sleep") }), self);
        p.kill();
        p.waitForFinished();
    }
    // REGRESYON: PID yeniden kullanimi. starttime ile kimlik dogrulanmali.
    void startTimeIsStableAndUnique() {
        const qint64 a = ProcUtil::pidStartTime(getpid());
        QVERIFY2(a > 0, "kendi surecimizin starttime'i okunabilmeli");
        QCOMPARE(ProcUtil::pidStartTime(getpid()), a);
        QCOMPARE(ProcUtil::pidStartTime(2147480000), qint64(-1));
    }
    // REGRESYON: nameRunning() baska kullanicilarin sureclerini de
    // sayiyordu — "--name X" baskasinin X'i yuzunden makineyi uyanik tutardi.
    // Calisma aninda BIZE ait olmayan bir surec adi bulup onu soruyoruz.
    void nameRunningIgnoresOtherUsersProcesses() {
        const uid_t me = ::getuid();
        // Liste bir yerelde tutulmalı: begin()/end() ayrı ayrı çağrılardan
        // gelirse iki farklı geçici nesnenin yineleyicileri karışır.
        const QStringList myNames = ProcUtil::runningNames();
        const QSet<QString> mine(myNames.begin(), myNames.end());
        QString foreign;
        QDir proc("/proc");
        const QStringList dirs = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &d : dirs) {
            bool num = false; d.toInt(&num);
            if (!num) continue;
            if (QFileInfo("/proc/" + d).ownerId() == me) continue;
            QFile f("/proc/" + d + "/comm");
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QString c = QString::fromUtf8(f.readAll()).trimmed();
            // Aynı ad bizde de varsa ayrım ölçülemez; başka bir aday ara.
            if (c.isEmpty() || mine.contains(c)) continue;
            foreign = c;
            break;
        }
        if (foreign.isEmpty())
            QSKIP("bize ait olmayan ayirt edici bir surec adi bulunamadi");
        QVERIFY2(!ProcUtil::nameRunning(foreign),
                 qPrintable(QStringLiteral("baska kullanicinin sureci sayildi: %1").arg(foreign)));
    }

    // REGRESYON: paket güncellemesi çalışan ikiliyi silince /proc/<pid>/exe
    // hedefi "... (deleted)" olur. comm 15 karakterde kesildiği için uzun
    // adlı süreç hiç eşleşmiyor, "--name" oturumu uygulama açıkken bitiyordu.
    void deletedExecutableStillMatchesByName() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString name = QStringLiteral("uykusuz_test_sleeper_long");   // > 15
        const QString path = dir.filePath(name);
        // sleep bazı dağıtımlarda çoklu-çağrı ikilidir (argv[0]'a bakar);
        // sh + yerleşik "read" stdin açık kaldıkça çocuk süreç açmadan bekler.
        QVERIFY(QFile::copy(QFileInfo(QStringLiteral("/bin/sh")).canonicalFilePath(), path));
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                | QFileDevice::ExeOwner));
        QProcess p;
        p.start(path, { QStringLiteral("-c"), QStringLiteral("read x") });
        QVERIFY(p.waitForStarted());
        QVERIFY(ProcUtil::nameRunning(name));
        QVERIFY(QFile::remove(path));
        QVERIFY2(ProcUtil::nameRunning(name), "silinen ikili adıyla bulunmalı");
        QVERIFY(ProcUtil::runningNames().contains(name.left(15)));   // comm kesik
        p.kill();
        p.waitForFinished();
        QVERIFY(!ProcUtil::nameRunning(name));
    }

    // An exited child its parent has not reaped yet keeps its /proc entry.
    void zombieIsNotRunning() {
        const QByteArray name("uyk_zombie");
        const pid_t pid = ::fork();
        QVERIFY(pid >= 0);
        if (pid == 0) {
            ::prctl(PR_SET_NAME, name.constData());
            ::_exit(0);
        }
        siginfo_t info {};
        QCOMPARE(::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOWAIT), 0);   // exited, not reaped
        const bool listed = ProcUtil::runningNames().contains(QString::fromLatin1(name));
        const qint64 start = ProcUtil::pidStartTime(pid);
        const bool byName = ProcUtil::nameRunning(QString::fromLatin1(name));
        QCOMPARE(::waitpid(pid, nullptr, 0), pid);
        QVERIFY(listed);                          // the name was there to match
        QCOMPARE(start, qint64(-1));
        QVERIFY(!byName);
    }
    // The main thread is gone (state Z) but another thread still works.
    void programWithoutItsMainThreadIsRunning() {
        const pid_t pid = ::fork();
        QVERIFY(pid >= 0);
        if (pid == 0) {
            pthread_t t;
            if (::pthread_create(&t, nullptr, [](void *) -> void * { for (;;) ::pause(); }, nullptr) != 0)
                ::_exit(1);
            ::syscall(SYS_exit, 0);               // this thread only
        }
        const auto state = [pid] {
            QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
            const QByteArray s = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
            return s.mid(s.lastIndexOf(')') + 2, 1);
        };
        const bool leaderGone = QTest::qWaitFor([&]{ return state() == "Z"; }, 3000);
        const qint64 start = ProcUtil::pidStartTime(pid);
        ::kill(pid, SIGKILL);
        QCOMPARE(::waitpid(pid, nullptr, 0), pid);
        QVERIFY(leaderGone);
        QVERIFY(start > 0);
    }
    void pidMatchesRejectsWrongStartTime() {
        const qint64 st = ProcUtil::pidStartTime(getpid());
        QVERIFY(ProcUtil::pidMatches(getpid(), st));
        QVERIFY(!ProcUtil::pidMatches(getpid(), st + 1));   // PID geri donusturulmus gibi
        QVERIFY(!ProcUtil::pidMatches(2147480000, st));
    }
};

// ---- StatusReader (canlı inhibitor listesi) -------------------------------
class TestSystemStatus : public QObject {
    Q_OBJECT
private slots:
    void relevantFilter() {
        QVERIFY(StatusReader::isRelevant("sleep", "block"));
        QVERIFY(StatusReader::isRelevant("sleep:idle:handle-lid-switch", "block"));
        QVERIFY(StatusReader::isRelevant("idle", "block"));
        QVERIFY(!StatusReader::isRelevant("sleep", "delay"));       // birkaç sn gecikme
        QVERIFY(!StatusReader::isRelevant("shutdown", "block"));
        QVERIFY(!StatusReader::isRelevant("handle-power-key", "block"));
        QVERIFY(!StatusReader::isRelevant("sleepy", "block"));      // alt dize değil
    }
    // GUI paneli bloklamadan okur: geri çağrı logind olsa da olmasa da
    // (ok=false) TAM BİR KEZ gelir, kurucu beklemez.
    void readAsyncAlwaysCallsBackOnce() {
        QObject ctx;
        int calls = 0;
        StatusReader::readAsync(&ctx, [&calls](const SystemStatus &) { ++calls; });
        QCOMPARE(calls, 0);
        QTRY_COMPARE_WITH_TIMEOUT(calls, 1, 4000);
        QTest::qWait(100);
        QCOMPARE(calls, 1);
    }

    void jsonKeysAreStable() {
        SystemStatus s;
        s.ok = true;
        Inhibitor i;
        i.who = "firefox"; i.what = "idle"; i.why = "video"; i.mode = "block";
        i.uid = 1000; i.pid = 4242;
        s.inhibitors << i;
        const QJsonObject o = s.toJson();
        QCOMPARE(o.value("logind").toBool(), true);
        const QJsonObject first = o.value("inhibitors").toArray().at(0).toObject();
        for (const char *k : { "who", "what", "why", "mode", "uid", "pid" })
            QVERIFY2(first.contains(k), k);
        QCOMPARE(first.value("pid").toInt(), 4242);
    }
    void displayLine() {
        Inhibitor i;
        i.who = "Uykusuz"; i.what = "sleep";
        QCOMPARE(i.displayLine(), QString("Uykusuz → sleep"));
        i.why = "Süresiz oturum";
        QCOMPARE(i.displayLine(), QString("Uykusuz → sleep (Süresiz oturum)"));
        i.who = i.why = QString(100000, QLatin1Char('x'));
        QVERIFY(i.displayLine().size() < 500);
    }
};

// ---- BatteryMonitor --------------------------------------------------------
class TestBatteryMonitor : public QObject {
    Q_OBJECT
private slots:
    // GUI açılışı UPower'ı beklemez: async kurucu hemen döner, durumu
    // (UPower olsun olmasın) TAM BİR KEZ availableChanged ile bildirir.
    void asyncInitReportsOnce() {
        BatteryMonitor m(BatteryMonitor::Init::Async);
        QSignalSpy spy(&m, &BatteryMonitor::availableChanged);
        QVERIFY(!m.available());                 // henüz bilinmiyor
        QVERIFY(spy.wait(4000));
        QTest::qWait(100);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), m.available());
    }
    // CLI senkron başlar: kurucudan sonra durum zaten bilinir, sinyal gerekmez.
    void blockingInitIsImmediate() {
        BatteryMonitor m(BatteryMonitor::Init::Blocking);
        QSignalSpy spy(&m, &BatteryMonitor::availableChanged);
        QTest::qWait(100);
        QCOMPARE(spy.count(), 0);
    }
};

// ---- Süreç seçici: .desktop Exec ayrıştırma ------------------------------
class TestExecCandidates : public QObject {
    Q_OBJECT
private slots:
    void envAndArgsAreSkipped() {
        QCOMPARE(ProcUtil::execCandidates("env FOO=1 BAR=2 /usr/bin/nonexistent-prog --x %U").value(0),
                 QString("nonexistent-prog"));
        QCOMPARE(ProcUtil::execCandidates("/usr/bin/env -u X LANG=C nonexist2 %f").value(0),
                 QString("nonexist2"));
    }
    void quotedPath() {
        QCOMPARE(ProcUtil::execCandidates("\"/opt/My App/my-app\" %f").value(0),
                 QString("my-app"));
    }
    void unmappableLaunchersGiveNothing() {
        QVERIFY(ProcUtil::execCandidates("flatpak run org.example.App").isEmpty());
        QVERIFY(ProcUtil::execCandidates("sh -c \"foo\"").isEmpty());
        QVERIFY(ProcUtil::execCandidates("%U").isEmpty());
        QVERIFY(ProcUtil::execCandidates("").isEmpty());
        QVERIFY(ProcUtil::execCandidates("env A=1").isEmpty());
    }
    // google-chrome-stable -> /opt/google/chrome/google-chrome benzeri symlink
    void symlinkTargetIsAdded() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile real(dir.path() + "/real-binary");
        QVERIFY(real.open(QIODevice::WriteOnly));
        real.close();
        QVERIFY(QFile::link(dir.path() + "/real-binary", dir.path() + "/launcher"));
        const QStringList c = ProcUtil::execCandidates(dir.path() + "/launcher --new-window");
        QCOMPARE(c, QStringList({ "launcher", "real-binary" }));
    }
};

// ---- UpdateCheck sürüm karşılaştırma ----------------------------------------
// Ağ kodu test edilmez (GitHub'a çıkılmaz); yanlış "güncelleme var" alarmının
// tek kaynağı olan karşılaştırma mantığı saf fonksiyondur ve burada kilitlenir.
class TestUpdateCheck : public QObject {
    Q_OBJECT
private slots:
    void ordering() {
        QVERIFY(UpdateCheck::compareVersions("1.4.0", "1.5.0") < 0);
        QVERIFY(UpdateCheck::compareVersions("1.5.0", "1.4.9") > 0);
        QCOMPARE(UpdateCheck::compareVersions("1.5.0", "v1.5.0"), 0);
        QVERIFY(UpdateCheck::compareVersions("1.9.0", "1.10.0") < 0);  // sözlük değil sayı
        QCOMPARE(UpdateCheck::compareVersions("1.4", "1.4.0"), 0);     // eksik bileşen 0
        QVERIFY(UpdateCheck::compareVersions("2.0.0", "1.99.99") > 0);
    }
    void malformedTagsNeverClaimNewer() {
        // Bozuk etiket sıfır (eşit) döner: yanlış alarm üretmek, güncellemeyi
        // kaçırmaktan daha kötüdür (kullanıcı güveni).
        QCOMPARE(UpdateCheck::compareVersions("1.4.0", "banana"), 0);
        QCOMPARE(UpdateCheck::compareVersions("", "1.4.0"), 0);
    }
    void onlyPlainTagsAreAccepted() {
        for (const char *ok : { "v2.1.1", "2.2.0", "V1", "1.5.0-rc1", "1.5.0+build.7" })
            QVERIFY2(UpdateCheck::isReleaseTag(QLatin1String(ok)), ok);
        for (const char *bad : { "", "v", "banana", "9.9.9-<a href='x'>y</a>", "9.9.9-a b",
                                 "9.9.9\n", "9.9.9-&lt;", "1..2" })
            QVERIFY2(!UpdateCheck::isReleaseTag(QLatin1String(bad)), bad);
        QVERIFY(!UpdateCheck::isReleaseTag(QStringLiteral("1.0-") + QString(100, QLatin1Char('a'))));
    }
    void preReleaseTailIsIgnored() {
        QCOMPARE(UpdateCheck::compareVersions("1.5.0", "v1.5.0-rc1"), 0);
        QVERIFY(UpdateCheck::compareVersions("1.4.0", "1.5.0-rc1") < 0);
    }
    void urlSanitizerPinsToGithub() {
        QCOMPARE(UpdateCheck::sanitizeReleaseUrl(
                     "https://github.com/yfthcn/uykusuz/releases/tag/v9.9.9"),
                 QString("https://github.com/yfthcn/uykusuz/releases/tag/v9.9.9"));
        // https dışı, github dışı ve bozuk girdiler releases sayfasına düşer.
        QVERIFY(UpdateCheck::sanitizeReleaseUrl("http://github.com/x")
                    .startsWith("https://github.com/"));
        QVERIFY(UpdateCheck::sanitizeReleaseUrl("https://evil.com/github.com/x")
                    .endsWith("/releases"));
        QVERIFY(UpdateCheck::sanitizeReleaseUrl("https://notgithub.com.evil.io/x")
                    .endsWith("/releases"));
        QVERIFY(UpdateCheck::sanitizeReleaseUrl("").endsWith("/releases"));
    }

    void parseBasics() {
        QCOMPARE(UpdateCheck::parseVersion("v1.2.3"), (QList<int>{1,2,3}));
        QVERIFY(UpdateCheck::parseVersion("v1.x.3").isEmpty());
    }
};

// ---- InhibitorController (sahte backend ile) --------------------------------
namespace {
class FakeBackend : public InhibitBackend {
public:
    bool acquireShouldFail = false;
    bool screenShouldFail = false;
    bool suspendShouldFail = false;

    int acquireCount = 0;
    int releaseCount = 0;
    int suspendCount = 0;
    int hibernateCount = 0;
    int powerOffCount = 0;
    bool lastAlsoScreen = false;

    bool acquire(bool alsoScreen, const QString &) override {
        ++acquireCount;
        lastAlsoScreen = alsoScreen;
        if (acquireShouldFail) {
            m_lastError = QStringLiteral("sahte hata");
            return false;   // contract: a failed acquire holds nothing
        }
        m_screenInhibited = alsoScreen && !screenShouldFail;
        return true;
    }
    void release() override { ++releaseCount; m_screenInhibited = false; }
    bool suspend() override { ++suspendCount; return !suspendShouldFail; }
    bool hibernate() override { ++hibernateCount; return true; }
    bool powerOff() override { ++powerOffCount; return true; }
    bool screenInhibited() const override { return m_screenInhibited; }
    QString name() const override { return QStringLiteral("fake"); }

private:
    bool m_screenInhibited = false;
};
}  // namespace

class TestInhibitorController : public QObject {
    Q_OBJECT
private slots:
    // Pil duraklaması anlık görüntüyü controller'dan alır (arayüzden değil):
    // getter'lar çalışan oturumu doğru yansıtmalı.
    void sessionIdentityIsExposed() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        QVERIFY(!ctl.isTimed());
        ctl.setWatch(InhibitorController::WatchMode::Name, 0, QStringLiteral("rsync"));
        ctl.start(true, 600, InhibitorController::EndAction::Suspend,
                  InhibitorController::Clock::Wall);
        QVERIFY(ctl.isActive());
        QVERIFY(ctl.isTimed());
        QVERIFY(ctl.screenRequested());
        QCOMPARE(ctl.watchName(), QString("rsync"));
        QCOMPARE(ctl.clock(), InhibitorController::Clock::Wall);
        QCOMPARE(ctl.endAction(), InhibitorController::EndAction::Suspend);
        ctl.stop();
        QVERIFY(!ctl.isTimed());

        ctl.setWatch(InhibitorController::WatchMode::None, 0, QString());
        ctl.start(false, 0, InhibitorController::EndAction::Release);
        QVERIFY(!ctl.isTimed());              // süresiz
        QVERIFY(!ctl.screenRequested());
        QCOMPARE(ctl.clock(), InhibitorController::Clock::Monotonic);
        ctl.stop();
    }

    // --- REGRESYON (kritik #1): 597 saat ustu sureler QTimer'da int'e
    // tasip 1 ms'ye kirpiliyordu; bitis eylemi ANINDA calisiyordu. ---
    void veryLongDurationDoesNotFireImmediately() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));

        const qint64 fortyDays = 40LL * 24 * 3600;   // int ms'ye kesinlikle sigmaz
        ctl.start(false, fortyDays, InhibitorController::EndAction::PowerOff);
        QVERIFY(ctl.isActive());

        QTest::qWait(1500);

        QVERIFY2(ctl.isActive(), "uzun sureli oturum aninda bitmemeli");
        QCOMPARE(fake->powerOffCount, 0);
        QCOMPARE(fake->releaseCount, 0);
        ctl.stop();
    }

    // --- Süre sonu eylemi uyarısı ---
    void endWarningFiresBeforeAction() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));

        QSignalSpy warnSpy(&ctl, &InhibitorController::endActionWarning);
        QSignalSpy endSpy(&ctl, &InhibitorController::endActionPerformed);

        // 3 sn'lik oturum, 2 sn önce uyar => ~1. sn'de uyarı, 3. sn'de eylem.
        ctl.setEndWarning(2);
        ctl.start(false, 3, InhibitorController::EndAction::Suspend);

        QVERIFY2(warnSpy.wait(2500), "uyari eylemden ONCE gelmeli");
        QCOMPARE(endSpy.count(), 0);   // uyarı anında eylem henüz çalışmadı
        const auto args = warnSpy.takeFirst();
        QCOMPARE(args.at(0).value<InhibitorController::EndAction>(),
                 InhibitorController::EndAction::Suspend);
        QVERIFY(args.at(1).toLongLong() <= 2);

        QVERIFY2(endSpy.wait(4000), "eylem yine de zamaninda calismali");
        QCOMPARE(fake->suspendCount, 1);
    }

    void cancelPreventsEndAction() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));

        QSignalSpy warnSpy(&ctl, &InhibitorController::endActionWarning);
        QSignalSpy cancelSpy(&ctl, &InhibitorController::endActionCancelled);
        QSignalSpy activeSpy(&ctl, &InhibitorController::activeChanged);

        ctl.setEndWarning(2);
        ctl.start(false, 2, InhibitorController::EndAction::PowerOff);
        // süre == uyarı penceresi: uyarı start() içinde senkron da gelebilir
        QVERIFY(warnSpy.count() >= 1 || warnSpy.wait(1500));

        ctl.cancelEndAction();
        QCOMPARE(cancelSpy.count(), 1);
        QCOMPARE(ctl.endAction(), InhibitorController::EndAction::Release);

        // Süre dolsun: makine KAPANMAMALI, yalnızca bırakılmalı.
        QTRY_VERIFY_WITH_TIMEOUT(!ctl.isActive(), 4000);
        QCOMPARE(fake->powerOffCount, 0);
        QCOMPARE(fake->releaseCount, 1);
        Q_UNUSED(activeSpy);
    }

    // Süre uyarı penceresinden kısaysa uyarı HEMEN verilir (sessiz kalmaktansa
    // söylemek güvenli) — ama start() dönüp oturum "aktif" ilan edildikten
    // SONRA. REGRESYON: senkron yayınlanıyordu; CLI uyarıyı "uyanık
    // tutuluyor" satırından önce basıyordu.
    void warningImmediateWhenDurationShorterThanWindow() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        QSignalSpy warnSpy(&ctl, &InhibitorController::endActionWarning);
        QSignalSpy activeSpy(&ctl, &InhibitorController::activeChanged);
        ctl.setEndWarning(300);   // 5 dk uyarı, 4 sn oturum
        ctl.start(false, 4, InhibitorController::EndAction::Hibernate);
        QCOMPARE(activeSpy.count(), 1);
        QCOMPARE(warnSpy.count(), 0);            // start() içinde değil
        QVERIFY(warnSpy.wait(500));              // bir sonraki olay turunda
        QVERIFY(warnSpy.at(0).at(1).toLongLong() <= 4);
        ctl.stop();
    }

    // The watched work is over: warning, countdown, then the action.
    void finishCountsDownThenActs() {
        auto *fb = new FakeBackend;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        QSignalSpy warned(&ctl, &InhibitorController::endActionWarning);
        ctl.setEndWarning(1);
        ctl.start(false, 0, InhibitorController::EndAction::Suspend);
        ctl.finish(InhibitorController::EndAction::Suspend);
        QVERIFY(ctl.isActive() && ctl.isTimed() && ctl.isFinishing());
        QCOMPARE(fb->acquireCount, 1);          // the inhibitor is kept, not retaken
        QCOMPARE(fb->suspendCount, 0);
        QTRY_COMPARE(warned.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(fb->suspendCount, 1, 3000);
        QVERIFY(!ctl.isActive() && !ctl.isFinishing());
    }
    void finishCountdownCanBeStopped() {
        auto *fb = new FakeBackend;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        ctl.setEndWarning(1);
        ctl.start(false, 0, InhibitorController::EndAction::PowerOff);
        ctl.finish(InhibitorController::EndAction::PowerOff);
        ctl.stop();
        QTest::qWait(1300);
        QCOMPARE(fb->powerOffCount, 0);
    }
    // Released earlier (battery, time limit): the countdown takes it again.
    void finishAfterReleaseStillActs() {
        auto *fb = new FakeBackend;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        ctl.setEndWarning(1);
        ctl.finish(InhibitorController::EndAction::PowerOff);
        QVERIFY(ctl.isActive());
        QTRY_COMPARE_WITH_TIMEOUT(fb->powerOffCount, 1, 3000);
    }
    void finishWithoutInhibitorReportsFailure() {
        auto *fb = new FakeBackend;
        fb->acquireShouldFail = true;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        QSignalSpy done(&ctl, &InhibitorController::endActionPerformed);
        ctl.setEndWarning(1);
        ctl.finish(InhibitorController::EndAction::PowerOff);
        QCOMPARE(done.count(), 1);
        QCOMPARE(done.at(0).at(1).toBool(), false);
        QCOMPARE(fb->powerOffCount, 0);
    }
    // The time limit is nearer than the warning time: it is not moved back.
    void finishDoesNotExtendTheTimer() {
        auto *fb = new FakeBackend;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        ctl.setEndWarning(60);
        ctl.start(false, 10, InhibitorController::EndAction::Suspend);
        ctl.finish(InhibitorController::EndAction::Suspend);
        QVERIFY(ctl.remainingSecs() <= 10);
    }
    // The timer was only going to release: the action still gets its countdown.
    void finishNearAPlainTimerStillActs() {
        auto *fb = new FakeBackend;
        InhibitorController ctl{ std::unique_ptr<InhibitBackend>(fb) };
        QSignalSpy warned(&ctl, &InhibitorController::endActionWarning);
        ctl.setEndWarning(2);
        ctl.start(false, 1, InhibitorController::EndAction::Release);
        ctl.finish(InhibitorController::EndAction::PowerOff);
        QTRY_COMPARE(warned.count(), 1);
        QTest::qWait(1300);
        QCOMPARE(fb->powerOffCount, 0);         // the full warning time
        QTRY_COMPARE_WITH_TIMEOUT(fb->powerOffCount, 1, 3000);
    }
    void noWarningForPlainRelease() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        QSignalSpy warnSpy(&ctl, &InhibitorController::endActionWarning);
        ctl.setEndWarning(2);
        ctl.start(false, 1, InhibitorController::EndAction::Release);
        QTRY_VERIFY_WITH_TIMEOUT(!ctl.isActive(), 4000);
        QCOMPARE(warnSpy.count(), 0);   // yıkıcı olmayan bitişte uyarı gürültüdür
    }

    void remainingSecsFollowsWallClock() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        QCOMPARE(ctl.remainingSecs(), qint64(-1));            // pasif
        ctl.start(false, 3600, InhibitorController::EndAction::Release);
        const qint64 r = ctl.remainingSecs();
        QVERIFY(r >= 3598 && r <= 3600);
        ctl.stop();
        QCOMPARE(ctl.remainingSecs(), qint64(-1));
        ctl.start(false, 0, InhibitorController::EndAction::Release);
        QCOMPARE(ctl.remainingSecs(), qint64(-1));            // süresiz
        QVERIFY(!ctl.endTime().isValid());
        ctl.stop();
    }

    void endTimeForBothClocks() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        QVERIFY(!ctl.endTime().isValid());
        for (const auto clock : { InhibitorController::Clock::Monotonic,
                                  InhibitorController::Clock::Wall }) {
            const QDateTime from = QDateTime::currentDateTime().addSecs(7200);
            ctl.start(false, 7200, InhibitorController::EndAction::Release, clock);
            const QDateTime end = ctl.endTime();
            const QDateTime to = QDateTime::currentDateTime().addSecs(7200);
            QVERIFY(end >= from.addMSecs(-5) && end <= to.addMSecs(5));
            ctl.stop();
        }
    }

    // --- REGRESYON (inceleme #2): kimliği bilinmeyen PID "eşleşiyor" sayılıyordu ---
    void unknownPidIdentityNeverMatches() {
        const qint64 self = QCoreApplication::applicationPid();
        // Kimlik yoksa eşleşme yok: yaşayan sürece bile kilitlenilmez.
        QVERIFY(!ProcUtil::pidMatches(self, -1));
        QVERIFY(!ProcUtil::pidMatches(self, 0));
        // Gerçek kimlikle eşleşme sürer.
        const qint64 st = ProcUtil::pidStartTime(self);
        QVERIFY(st > 0);
        QVERIFY(ProcUtil::pidMatches(self, st));
    }

    void setWatchRefusesDeadPid() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        // Var olmayan PID: kimlik alınamaz, izleme kurulmamalı.
        QVERIFY(!ctl.setWatch(InhibitorController::WatchMode::Pid, 999999999, QString()));
        // İsim modu etkilenmez.
        QVERIFY(ctl.setWatch(InhibitorController::WatchMode::Name, 0, QStringLiteral("init")));
    }

    // Pil devamı izlenen hedefin hâlâ yaşadığını sorar (BatteryGuard).
    void watchTargetAliveFollowsMode() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        QVERIFY(ctl.watchTargetAlive());                       // izleme yok
        QVERIFY(ctl.setWatch(InhibitorController::WatchMode::Pid,
                             QCoreApplication::applicationPid(), QString()));
        QVERIFY(ctl.watchTargetAlive());
        ctl.setWatch(InhibitorController::WatchMode::Name, 0,
                     QStringLiteral("kesinlikle_yok_boyle_bir_surec_123"));
        QVERIFY(!ctl.watchTargetAlive());
    }

    // --- REGRESYON (inceleme #5): yıkıcı eylem başarısızlığı raporlanmalı ---
    void endActionFailureIsSignalled() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        fake->suspendShouldFail = true;
        InhibitorController ctl(std::move(backend));
        QSignalSpy endSpy(&ctl, &InhibitorController::endActionPerformed);
        ctl.start(false, 1, InhibitorController::EndAction::Suspend);
        QVERIFY(endSpy.wait(4000));
        const auto args = endSpy.takeFirst();
        QCOMPARE(args.at(1).toBool(), false);   // ok=false: CLI bunu rc=1 yapar
        QCOMPARE(fake->suspendCount, 1);
    }

    // --- İnceleme #1: --for artık geçen süredir, --until duvar saati ---
    void bothClockKindsReportSaneRemaining() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));

        ctl.start(false, 3600, InhibitorController::EndAction::Release,
                  InhibitorController::Clock::Monotonic);
        qint64 r = ctl.remainingSecs();
        QVERIFY(r >= 3598 && r <= 3600);
        ctl.stop();

        ctl.start(false, 3600, InhibitorController::EndAction::Release,
                  InhibitorController::Clock::Wall);
        r = ctl.remainingSecs();
        QVERIFY(r >= 3598 && r <= 3600);
        ctl.stop();
    }

    void monotonicSessionStillExpires() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        QSignalSpy activeSpy(&ctl, &InhibitorController::activeChanged);
        ctl.start(false, 1, InhibitorController::EndAction::Release,
                  InhibitorController::Clock::Monotonic);
        QTRY_VERIFY_WITH_TIMEOUT(!ctl.isActive(), 4000);
        Q_UNUSED(activeSpy);
    }

    void shortDurationStillFires() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));

        QSignalSpy endSpy(&ctl, &InhibitorController::endActionPerformed);
        ctl.start(false, 1, InhibitorController::EndAction::Suspend);
        QVERIFY(ctl.isActive());

        QVERIFY2(endSpy.wait(4000), "1 sn'lik sure dolmali");
        QCOMPARE(fake->suspendCount, 1);
        QVERIFY(!ctl.isActive());
        QCOMPARE(fake->releaseCount, 1);
    }

    // --- REGRESYON (#3): acquire() basarisizken oturum "aktif" gorunuyordu ---
    void failedAcquireDoesNotGoActive() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        fake->acquireShouldFail = true;
        InhibitorController ctl(std::move(backend));

        QSignalSpy errSpy(&ctl, &InhibitorController::error);
        QSignalSpy activeSpy(&ctl, &InhibitorController::activeChanged);

        ctl.start(false, 0, InhibitorController::EndAction::Release);

        QVERIFY2(!ctl.isActive(), "engelleme kurulmadiysa aktif olunmamali");
        QCOMPARE(errSpy.count(), 1);
        for (const auto &args : activeSpy)
            QVERIFY2(!args.at(0).toBool(), "activeChanged(true) yayilmamali");
    }

    // --- REGRESYON (#7): ekran engeli sessizce basarisiz oluyordu ---
    void screenInhibitFailureIsReported() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        fake->screenShouldFail = true;
        InhibitorController ctl(std::move(backend));

        QSignalSpy errSpy(&ctl, &InhibitorController::error);
        ctl.start(true, 0, InhibitorController::EndAction::Release);

        QVERIFY2(ctl.isActive(), "uyku engeli tuttugu icin oturum aktif kalmali");
        QCOMPARE(errSpy.count(), 1);   // ama kullanici uyarilmali
        ctl.stop();
    }

    void screenInhibitSuccessIsQuiet() {
        auto backend = std::make_unique<FakeBackend>();
        InhibitorController ctl(std::move(backend));
        QSignalSpy errSpy(&ctl, &InhibitorController::error);
        ctl.start(true, 0, InhibitorController::EndAction::Release);
        QCOMPARE(errSpy.count(), 0);
        ctl.stop();
    }

    void stopReleasesBackend() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));
        ctl.start(false, 0, InhibitorController::EndAction::Release);
        ctl.stop();
        QCOMPARE(fake->releaseCount, 1);
        QVERIFY(!ctl.isActive());
    }

    // Varsayılan: dinleyen yoksa saniyelik uyanma yok. REGRESYON: varsayılan
    // açıktı ve CLI hiç kapatmıyordu — süreli her CLI oturumu dinleyicisi
    // olmayan bir sinyal için saniyede bir uyanıyordu.
    void uiTicksAreOffByDefault() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        QSignalSpy remSpy(&ctl, &InhibitorController::remainingChanged);
        ctl.start(false, 3600, InhibitorController::EndAction::Release);
        QCOMPARE(remSpy.count(), 1);             // start() anındaki tek bildirim
        QTest::qWait(1300);
        QCOMPARE(remSpy.count(), 1);
        ctl.setUiTicksEnabled(true);              // GUI pencere görününce açar
        QTRY_VERIFY_WITH_TIMEOUT(remSpy.count() >= 3, 2500);
        ctl.stop();
    }

    // UI ticker'i durdurmak deadline'i etkilememeli (performans #11 duzeltmesi)
    void pausingUiTicksKeepsDeadline() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));

        QSignalSpy endSpy(&ctl, &InhibitorController::endActionPerformed);
        ctl.start(false, 1, InhibitorController::EndAction::Suspend);
        ctl.setUiTicksEnabled(false);

        QVERIFY2(endSpy.wait(4000), "ticker kapaliyken de sure dolmali");
        QCOMPARE(fake->suspendCount, 1);
    }
};


// ---- BatteryGuard (pil duraklatma/devam politikası) -------------------------
// Eskiden MainWindow ve CLI'de iki ayrı kopya olarak yaşıyordu ve testi yoktu.
// Sahte backend ile: D-Bus'a/UPower'a çıkılmaz, pil olayları elle verilir.
class TestBatteryGuard : public QObject {
    Q_OBJECT
    using Guard = BatteryGuard;
    using EA = InhibitorController::EndAction;
    using Clock = InhibitorController::Clock;

    static Guard::Policy releasePolicy(int threshold = 0) {
        Guard::Policy p;
        p.release = true;
        p.thresholdPct = threshold;
        return p;
    }
    static Guard::Policy resumePolicy(int threshold = 0) {
        Guard::Policy p = releasePolicy(threshold);
        p.resume = true;
        return p;
    }
private slots:
    void releasesOnBattery() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, releasePolicy()), Guard::Verdict::Released);
        QVERIFY(!ctl.isActive());
        QVERIFY(!g.paused());
    }
    void nothingWhenOnAcOrIdle() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        QCOMPARE(g.evaluate(true, 80, releasePolicy()), Guard::Verdict::None);  // pasif
        ctl.start(false, 0, EA::Release);
        QCOMPARE(g.evaluate(false, 80, releasePolicy()), Guard::Verdict::None); // AC
        QVERIFY(ctl.isActive());
        ctl.stop();
    }
    // "Pilde bırak" kapalı: epizot başına tek uyarı; AC dönünce yeniden silahlanır.
    void warnsOncePerEpisode() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        Guard::Policy warnOnly;
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, warnOnly), Guard::Verdict::Warned);
        QCOMPARE(g.evaluate(true, 79, warnOnly), Guard::Verdict::None);
        g.powerChanged(false);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 78, warnOnly), Guard::Verdict::Warned);
        QVERIFY(ctl.isActive());              // uyarı oturumu bırakmaz
        ctl.stop();
    }
    // Threshold N: on battery the session is kept while the percentage is N
    // or more and released once it drops below N.
    void thresholdReleasesOnlyBelowIt() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 50, releasePolicy(20)), Guard::Verdict::None);
        QVERIFY(ctl.isActive());
        QCOMPARE(g.evaluate(true, 20, releasePolicy(20)), Guard::Verdict::None);   // equal: kept
        QVERIFY(ctl.isActive());
        QCOMPARE(g.evaluate(true, 19.5, releasePolicy(20)), Guard::Verdict::Released);
        QVERIFY(!ctl.isActive());
    }
    // Below the threshold but on AC: nothing happens.
    void thresholdIgnoredOnAc() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        ctl.start(false, 0, EA::Release);
        QCOMPARE(g.evaluate(false, 5, releasePolicy(20)), Guard::Verdict::None);
        QVERIFY(ctl.isActive());
        ctl.stop();
    }
    // Threshold 0 is "off": release on battery at any percentage.
    void zeroThresholdReleasesAtAnyPercent() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 100, releasePolicy(0)), Guard::Verdict::Released);
        QVERIFY(!ctl.isActive());
    }
    // Warn-only mode warns when switching to battery; the threshold gates
    // only the release.
    void warnOnlyIgnoresThreshold() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        Guard::Policy warnOnly;
        warnOnly.thresholdPct = 20;
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, warnOnly), Guard::Verdict::Warned);
        QCOMPARE(g.evaluate(true, 10, warnOnly), Guard::Verdict::None);
        QVERIFY(ctl.isActive());
        ctl.stop();
    }
    // Oturumun kimliği controller'dan fotoğraflanır ve aynen geri kurulur.
    void pauseAndResumeRestoresIdentity() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(true, 3600, EA::Suspend, Clock::Wall);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, resumePolicy()), Guard::Verdict::Paused);
        QVERIFY(!ctl.isActive());
        QVERIFY(g.paused());
        const qint64 rem = g.pausedRemainingSecs();
        QVERIFY(rem >= 3598 && rem <= 3600);

        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QCOMPARE(done.at(0).at(0).value<Guard::ResumeResult>(), Guard::ResumeResult::Resumed);
        QVERIFY(ctl.isActive());
        QVERIFY(!g.paused());
        QVERIFY(ctl.screenRequested());
        QCOMPARE(ctl.endAction(), EA::Suspend);
        QCOMPARE(ctl.clock(), Clock::Wall);
        QVERIFY(ctl.remainingSecs() >= 3597);
        ctl.stop();
    }
    void indefiniteSessionPausesAsIndefinite() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, resumePolicy()), Guard::Verdict::Paused);
        QCOMPARE(g.pausedRemainingSecs(), qint64(-1));
        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QVERIFY(ctl.isActive());
        QVERIFY(!ctl.isTimed());
        ctl.stop();
    }
    // Threshold and resume together (1.6.3 behaviour): the session is kept
    // while the percentage is at or above N, paused once it drops below N,
    // and resumed when AC returns.
    void thresholdGatesPauseThenResumesOnAc() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 50, resumePolicy(20)), Guard::Verdict::None);
        QVERIFY(ctl.isActive());
        QVERIFY(!g.paused());
        QCOMPARE(g.evaluate(true, 19, resumePolicy(20)), Guard::Verdict::Paused);
        QVERIFY(!ctl.isActive());
        QVERIFY(g.paused());
        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QCOMPARE(done.at(0).at(0).value<Guard::ResumeResult>(), Guard::ResumeResult::Resumed);
        QVERIFY(ctl.isActive());
        ctl.stop();
    }
    // AC titremesi: süzgeç bitmeden pile dönülürse devam edilmez.
    void acFlapDoesNotResume() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(100);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        g.powerChanged(false);
        g.powerChanged(true);
        QTest::qWait(300);
        QCOMPARE(done.count(), 0);
        QVERIFY(g.paused());
        QVERIFY(!ctl.isActive());
    }
    // The debounce waits before resuming: no resume right after AC returns.
    void resumeWaitsForDebounce() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(200);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        g.powerChanged(false);
        QTest::qWait(50);
        QCOMPARE(done.count(), 0);
        QVERIFY(g.paused());
        QVERIFY(done.wait(1000));
        QVERIFY(ctl.isActive());
        ctl.stop();
    }
    // REGRESYON: pilde beklerken süre dolarsa yıkıcı eylem ÇALIŞTIRILMAZ.
    void expiredWhilePausedSkipsEndAction() {
        auto backend = std::make_unique<FakeBackend>();
        FakeBackend *fake = backend.get();
        InhibitorController ctl(std::move(backend));
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 1, EA::PowerOff);
        g.powerChanged(true);
        QCOMPARE(g.evaluate(true, 80, resumePolicy()), Guard::Verdict::Paused);
        QTest::qWait(1300);
        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QCOMPARE(done.at(0).at(0).value<Guard::ResumeResult>(), Guard::ResumeResult::Expired);
        QVERIFY(!ctl.isActive());
        QVERIFY(!g.paused());
        QCOMPARE(fake->powerOffCount, 0);
    }
    // Still on battery: the session must not wait for AC to end.
    void pausedSessionEndsOnBattery() {
        InhibitorController ctl{ std::make_unique<FakeBackend>() };
        BatteryGuard guard(&ctl);
        guard.setPollMs(20);
        QSignalSpy spy(&guard, &BatteryGuard::resumeFinished);
        ctl.start(false, 1, InhibitorController::EndAction::Release);
        QCOMPARE(guard.evaluate(true, 50, { .release = true, .thresholdPct = 0, .resume = true }),
                 BatteryGuard::Verdict::Paused);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 3000);
        QCOMPARE(spy.at(0).at(0).value<BatteryGuard::ResumeResult>(),
                 BatteryGuard::ResumeResult::Expired);
        QVERIFY(!guard.paused());
        QTest::qWait(100);
        QCOMPARE(spy.count(), 1);
    }
    // Unplugged during the countdown: the end action is not dropped.
    void countdownIgnoresTheBattery() {
        InhibitorController ctl{ std::make_unique<FakeBackend>() };
        BatteryGuard guard(&ctl);
        ctl.setEndWarning(60);
        ctl.start(false, 0, InhibitorController::EndAction::PowerOff);
        ctl.finish(InhibitorController::EndAction::PowerOff);
        QCOMPARE(guard.evaluate(true, 50, { .release = true, .thresholdPct = 0, .resume = false }),
                 BatteryGuard::Verdict::None);
        QVERIFY(ctl.isActive());
    }
    void cancelPendingPreventsResume() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        QVERIFY(g.cancelPending());
        QVERIFY(!g.cancelPending());          // ikinci kez: bekleyen yok
        QVERIFY(!g.paused());
        g.powerChanged(false);
        QTest::qWait(100);
        QCOMPARE(done.count(), 0);
        QVERIFY(!ctl.isActive());
    }
    void goneWatchTargetIsNotResumed() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.setWatch(InhibitorController::WatchMode::Name, 0,
                     QStringLiteral("kesinlikle_yok_boyle_bir_surec_123"));
        ctl.start(false, 0, EA::Release);
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QCOMPARE(done.at(0).at(0).value<Guard::ResumeResult>(), Guard::ResumeResult::TargetGone);
        QVERIFY(!ctl.isActive());
    }
    // Uyarıda iptal edilen yıkıcı eylem devamda geri GELMEZ.
    void cancelledEndActionStaysCancelled() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(false, 3600, EA::PowerOff);
        ctl.cancelEndAction();
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        g.powerChanged(false);
        QVERIFY(done.wait(1000));
        QCOMPARE(ctl.endAction(), EA::Release);
        ctl.stop();
    }
    // Duraklamadan sonra elle başlatılan oturum: bekleyen devam onu ezmez.
    void manualStartWinsOverPendingResume() {
        InhibitorController ctl(std::make_unique<FakeBackend>());
        Guard g(&ctl);
        g.setDebounceMs(0);
        QSignalSpy done(&g, &Guard::resumeFinished);
        ctl.start(true, 0, EA::Release);
        g.powerChanged(true);
        g.evaluate(true, 80, resumePolicy());
        ctl.start(false, 600, EA::Release);   // kullanıcı yeni oturum açtı
        QVERIFY(!g.paused());                 // aktifken "bekliyor" değildir
        g.powerChanged(false);
        QTest::qWait(100);
        QCOMPARE(done.count(), 0);
        QVERIFY(!ctl.screenRequested());      // yeni oturum korunur
        QVERIFY(ctl.isTimed());
        ctl.stop();
    }
};

// ---- AutoTrigger -----------------------------------------------------------
class TestAutoTrigger : public QObject {
    Q_OBJECT
private:
    // The probe sees whatever the test puts here; the timer stays out of the
    // way unless a test shortens the interval.
    QStringList m_running;
    int m_probes = 0;
    AutoTrigger::Probe probe() {
        return [this](const QStringList &apps) {
            ++m_probes;
            for (const QString &a : apps)
                if (m_running.contains(a))
                    return a;
            return QString();
        };
    }
private slots:
    void init() { m_running.clear(); m_probes = 0; }

    void startsOnLaunchAndStopsWhenAllClosed() {
        AutoTrigger t(probe());
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        t.setApps({ "obs", "vlc" });
        t.check();
        QCOMPARE(start.count(), 0);
        m_running = QStringList{ "vlc" };
        t.check();
        QCOMPARE(start.count(), 1);
        QCOMPARE(start.at(0).at(0).toString(), QString("vlc"));
        QVERIFY(t.owns());
        t.setBusy(true);
        m_running = QStringList{ "obs" };     // another listed app keeps it going
        t.check();
        QCOMPARE(start.count(), 1);
        QCOMPARE(stop.count(), 0);
        m_running.clear();
        t.check();
        t.check();
        QCOMPARE(stop.count(), 1);
        QVERIFY(!t.owns());
    }
    void timerChecksByItself() {
        AutoTrigger t(probe());
        t.setIntervalMs(5);
        connect(&t, &AutoTrigger::startRequested, &t, [&]{ t.setBusy(true); });   // as MainWindow
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        m_running = QStringList{ "obs" };
        t.setApps({ "obs" });
        QTRY_COMPARE(start.count(), 1);
    }
    // A manual session is never touched; when it ends on its own the
    // automatic one takes over at the next check, never inside setBusy():
    // that would start a session right before the end action's suspend.
    void manualSessionIsLeftAloneThenTakenOver() {
        AutoTrigger t(probe());
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        t.setApps({ "obs" });
        t.setBusy(true);
        m_running = QStringList{ "obs" };
        t.check();
        m_running.clear();
        t.check();
        QCOMPARE(start.count(), 0);
        QCOMPARE(stop.count(), 0);
        m_running = QStringList{ "obs" };
        t.setBusy(false);
        QCOMPARE(start.count(), 0);
        t.check();
        QCOMPARE(start.count(), 1);
    }
    // The outcome is known without looking: a manual session is not touched.
    void manualSessionCostsNoProbe() {
        AutoTrigger t(probe());
        t.setApps({ "obs" });
        t.setBusy(true);
        m_running = QStringList{ "obs" };
        t.check();
        QCOMPARE(m_probes, 0);
        t.suppress();                         // needs the answer, and so does the next check
        t.check();
        QCOMPARE(m_probes, 2);
        m_running.clear();
        t.check();                            // the app closed: no longer suppressed
        m_running = QStringList{ "obs" };
        t.setBusy(false);
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        t.check();
        QCOMPARE(start.count(), 1);
    }
    void suppressHoldsUntilTheAppCloses() {
        AutoTrigger t(probe());
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        t.setApps({ "obs", "vlc" });
        m_running = QStringList{ "obs" };
        t.check();
        t.setBusy(true);
        t.setBusy(false);
        t.suppress();
        QVERIFY(!t.owns());
        t.check();
        m_running = QStringList{ "vlc" };     // one listed app still runs
        t.check();
        QCOMPARE(start.count(), 1);
        m_running.clear();
        t.check();
        QCOMPARE(stop.count(), 0);            // the user already ended it
        m_running = QStringList{ "obs" };
        t.check();
        QCOMPARE(start.count(), 2);
    }
    // Stopping while no listed app runs suppresses nothing: an app opened
    // before the next check, or listed later, must still start a session.
    void suppressWithoutRunningAppDoesNotStick() {
        AutoTrigger t(probe());
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        t.setApps({ "obs" });
        t.suppress();
        m_running = QStringList{ "obs" };
        t.check();
        QCOMPARE(start.count(), 1);

        AutoTrigger off(probe());
        QSignalSpy later(&off, &AutoTrigger::startRequested);
        off.suppress();                       // feature off: list is empty
        off.setApps({ "obs" });
        off.check();
        QCOMPARE(later.count(), 1);
    }
    void suppressInsideStartRequestedSticks() {
        AutoTrigger t(probe());
        int starts = 0;
        connect(&t, &AutoTrigger::startRequested, &t, [&]{ ++starts; t.suppress(); });
        t.setApps({ "obs" });
        m_running = QStringList{ "obs" };
        t.check();
        t.check();
        QCOMPARE(starts, 1);
        QVERIFY(!t.owns());
    }
    void disownedSessionIsNotStopped() {
        AutoTrigger t(probe());
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        t.setApps({ "obs" });
        m_running = QStringList{ "obs" };
        t.check();
        t.setBusy(true);
        t.disown();
        QVERIFY(!t.owns());
        m_running.clear();
        t.check();
        QCOMPARE(stop.count(), 0);
    }
    // Battery-paused: busy and still owned.
    void pausedSessionEndsWithTheApp() {
        AutoTrigger t(probe());
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        t.setApps({ "obs" });
        m_running = QStringList{ "obs" };
        t.check();
        t.setBusy(true);
        m_running.clear();
        t.check();
        QCOMPARE(stop.count(), 1);
    }
    void emptyListStopsOnceAndNeverWakes() {
        AutoTrigger t(probe());
        t.setIntervalMs(5);
        connect(&t, &AutoTrigger::startRequested, &t, [&]{ t.setBusy(true); });   // as MainWindow
        QSignalSpy start(&t, &AutoTrigger::startRequested);
        QSignalSpy stop(&t, &AutoTrigger::stopRequested);
        m_running = QStringList{ "obs" };
        t.setApps({ "obs" });
        QTRY_COMPARE(start.count(), 1);
        t.setApps({});
        QCOMPARE(stop.count(), 1);
        const int probes = m_probes;
        QTest::qWait(60);
        QCOMPARE(m_probes, probes);
        QCOMPARE(stop.count(), 1);
        QVERIFY(!t.findChild<QTimer *>()->isActive());
    }
};

// ---- PathRegistry ----------------------------------------------------------
namespace {
// Sets or unsets environment variables for one scope and restores them.
class ScopedEnv {
public:
    void set(const char *name, const QByteArray &value) {
        remember(name);
        qputenv(name, value);
    }
    void unset(const char *name) {
        remember(name);
        qunsetenv(name);
    }
    ~ScopedEnv() {
        for (auto it = m_saved.cbegin(); it != m_saved.cend(); ++it) {
            if (it->has_value())
                qputenv(it.key().constData(), **it);
            else
                qunsetenv(it.key().constData());
        }
    }
private:
    void remember(const char *name) {
        if (m_saved.contains(name))
            return;
        m_saved.insert(name, qEnvironmentVariableIsSet(name)
                                 ? std::optional<QByteArray>(qgetenv(name)) : std::nullopt);
    }
    QMap<QByteArray, std::optional<QByteArray>> m_saved;
};

QSet<QString> registryPaths()
{
    QSet<QString> out;
    for (const PathRegistry::Entry &e : PathRegistry::entries())
        out.insert(e.path);
    return out;
}
}  // namespace

class TestPathRegistry : public QObject {
    Q_OBJECT
private slots:
    void defaultsFollowHome() {
        ScopedEnv env;
        env.set("HOME", "/home/u");
        for (const char *v : { "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME" })
            env.unset(v);
        QTemporaryDir run;   // 0700, like a real runtime folder
        env.set("XDG_RUNTIME_DIR", run.path().toLocal8Bit());
        using K = PathRegistry::Kind;
        QCOMPARE(PathRegistry::path(K::Binary), QString("/home/u/.local/bin/uykusuz"));
        QCOMPARE(PathRegistry::path(K::ConfigFile),
                 QString("/home/u/.config/kaktusdev/uykusuz/config.toml"));
        QCOMPARE(PathRegistry::path(K::StateFile),
                 QString("/home/u/.local/state/kaktusdev/uykusuz/state.toml"));
        QCOMPARE(PathRegistry::path(K::Desktop),
                 QString("/home/u/.local/share/applications/uykusuz.desktop"));
        QCOMPARE(PathRegistry::path(K::Autostart),
                 QString("/home/u/.config/autostart/uykusuz.desktop"));
        QCOMPARE(PathRegistry::path(K::Socket), run.path() + QStringLiteral("/uykusuz.sock"));
    }
    void xdgVariablesWin() {
        ScopedEnv env;
        env.set("HOME", "/home/u");
        env.set("XDG_CONFIG_HOME", "/c");
        env.set("XDG_STATE_HOME", "/s");
        env.set("XDG_DATA_HOME", "/d");
        using K = PathRegistry::Kind;
        QCOMPARE(PathRegistry::path(K::ConfigFile), QString("/c/kaktusdev/uykusuz/config.toml"));
        QCOMPARE(PathRegistry::path(K::StateDir), QString("/s/kaktusdev/uykusuz/"));
        QCOMPARE(PathRegistry::path(K::Icon),
                 QString("/d/icons/hicolor/scalable/apps/uykusuz.svg"));
        QCOMPARE(PathRegistry::path(K::Autostart), QString("/c/autostart/uykusuz.desktop"));
        // XDG has no variable for the binary: always ~/.local/bin.
        QCOMPARE(PathRegistry::path(K::Binary), QString("/home/u/.local/bin/uykusuz"));
    }
    // XDG Base Directory: a relative value is invalid and must be ignored.
    void relativeXdgValueIsIgnored() {
        ScopedEnv env;
        env.set("HOME", "/home/u");
        env.set("XDG_CONFIG_HOME", "rel/cfg");
        QCOMPARE(PathRegistry::path(PathRegistry::Kind::ConfigFile),
                 QString("/home/u/.config/kaktusdev/uykusuz/config.toml"));
    }
    // A shared temporary folder lets another user plant the socket first.
    // Without XDG_RUNTIME_DIR only /run/user/<uid> is used (when private),
    // else there is no socket at all. Only lstat touches the real folder.
    void socketNeverFallsBackToTemp() {
        QTemporaryDir tmp;
        ScopedEnv env;
        env.unset("XDG_RUNTIME_DIR");
        env.set("TMPDIR", tmp.path().toLocal8Bit());
        const QString sock = PathRegistry::path(PathRegistry::Kind::Socket);
        QVERIFY2(!sock.startsWith(QDir::tempPath()), qPrintable(sock));
        QVERIFY2(!sock.startsWith(QLatin1String("/tmp/")), qPrintable(sock));
        const QString runUser = QStringLiteral("/run/user/%1").arg(getuid());
        QCOMPARE(sock, PathRegistry::isPrivateDir(runUser) ? runUser + QStringLiteral("/uykusuz.sock")
                                                           : QString());
        // No socket, no entry: `paths` and uninstall do not list an empty path.
        for (const PathRegistry::Entry &e : PathRegistry::entries())
            QVERIFY(!e.path.isEmpty());
    }
    // XDG_RUNTIME_DIR is trusted only when absolute and private; otherwise
    // the same rule as without it: /run/user/<uid> if private, else IPC off.
    void relativeRuntimeDirIsIgnored() {
        QTemporaryDir tmp;   // 0700: private, so only the relative form is wrong
        const QString rel = QDir::current().relativeFilePath(tmp.path());
        QVERIFY2(QDir::isRelativePath(rel) && PathRegistry::isPrivateDir(rel), qPrintable(rel));
        ScopedEnv env;
        env.set("XDG_RUNTIME_DIR", rel.toLocal8Bit());
        const QString sock = PathRegistry::path(PathRegistry::Kind::Socket);
        QVERIFY2(!sock.startsWith(rel), qPrintable(sock));
        const QString runUser = QStringLiteral("/run/user/%1").arg(getuid());
        QCOMPARE(sock, PathRegistry::isPrivateDir(runUser) ? runUser + QStringLiteral("/uykusuz.sock")
                                                           : QString());
    }
    void nonPrivateRuntimeDirIsIgnored() {
        QTemporaryDir tmp;
        const QString dir = tmp.filePath("run");
        QVERIFY(QDir().mkdir(dir));
        const auto owner = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        QVERIFY(QFile::setPermissions(dir, owner | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                               | QFileDevice::ReadOther | QFileDevice::ExeOther));
        ScopedEnv env;
        env.set("XDG_RUNTIME_DIR", dir.toLocal8Bit());
        const QString sock = PathRegistry::path(PathRegistry::Kind::Socket);
        QVERIFY2(!sock.startsWith(dir), qPrintable(sock));
        const QString runUser = QStringLiteral("/run/user/%1").arg(getuid());
        QCOMPARE(sock, PathRegistry::isPrivateDir(runUser) ? runUser + QStringLiteral("/uykusuz.sock")
                                                           : QString());
        QVERIFY(QFile::setPermissions(dir, owner));                 // 0700: used
        QCOMPARE(PathRegistry::path(PathRegistry::Kind::Socket), dir + QStringLiteral("/uykusuz.sock"));
    }
    void privateDirMeansOwnRealDirMode0700() {
        QTemporaryDir tmp;
        const QString dir = tmp.filePath("run");
        QVERIFY(QDir().mkdir(dir));
        const auto owner = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        QVERIFY(QFile::setPermissions(dir, owner));
        QVERIFY(PathRegistry::isPrivateDir(dir));
        QVERIFY(QFile::setPermissions(dir, owner | QFileDevice::ReadGroup | QFileDevice::ExeGroup));
        QVERIFY(!PathRegistry::isPrivateDir(dir));                  // group can look in
        QVERIFY(QFile::setPermissions(dir, owner));
        const QString link = tmp.filePath("link");
        QVERIFY(QFile::link(dir, link));
        QVERIFY(!PathRegistry::isPrivateDir(link));                 // symlink, even to a good one
        const QString file = tmp.filePath("file");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(QFile::setPermissions(file, owner));
        QVERIFY(!PathRegistry::isPrivateDir(file));                 // not a folder
        QVERIFY(!PathRegistry::isPrivateDir(tmp.filePath("none")));
        QVERIFY(!PathRegistry::isPrivateDir(QString()));
        // Another user's folder (root's home; mostly 0700 as well).
        const QFileInfo root(QStringLiteral("/root"));
        if (getuid() != 0 && root.isDir() && root.ownerId() == 0)
            QVERIFY(!PathRegistry::isPrivateDir(root.filePath()));
    }
    void pathsAreUniqueAndKindsNamed() {
        const QList<PathRegistry::Entry> all = PathRegistry::entries();
        QCOMPARE(registryPaths().size(), all.size());
        QSet<QString> names;
        for (const PathRegistry::Entry &e : all) {
            QVERIFY(!e.createdBy.isEmpty());
            QCOMPARE(e.path.endsWith(QLatin1Char('/')), e.isDir);
            names.insert(PathRegistry::kindName(e.kind));
        }
        QCOMPARE(names.size(), all.size());
    }
    // Künye rule: [install] is the same list as the registry (the künye
    // record itself and the files inside config/state folders excepted).
    void kunyeInstallListMatchesRegistry() {
        ScopedEnv env;
        env.set("HOME", "/home/u");
        for (const char *v : { "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME" })
            env.unset(v);
        QTemporaryDir run;
        env.set("XDG_RUNTIME_DIR", run.path().toLocal8Bit());

        QFile f(QStringLiteral(UYKUSUZ_SOURCE_DIR "/kunye.toml"));
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        bool inInstall = false;
        QSet<QString> kunye;
        static const QRegularExpression quoted(QStringLiteral("\"((?:~|\\$XDG_RUNTIME_DIR)/[^\"]*)\""));
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QLatin1Char('[')))
                inInstall = line == QLatin1String("[install]");
            if (!inInstall || line.startsWith(QLatin1Char('#')))
                continue;
            const QRegularExpressionMatch m = quoted.match(line);
            if (!m.hasMatch())
                continue;
            QString p = m.captured(1);
            p.replace(QRegularExpression(QStringLiteral("^~/")), QStringLiteral("/home/u/"));
            p.replace(QStringLiteral("$XDG_RUNTIME_DIR/"), run.path() + QLatin1Char('/'));
            kunye.insert(p);
        }
        QSet<QString> reg;
        using K = PathRegistry::Kind;
        for (const PathRegistry::Entry &e : PathRegistry::entries())
            if (e.kind != K::KunyeRecord && e.kind != K::ConfigFile && e.kind != K::StateFile)
                reg.insert(e.path);
        QCOMPARE(kunye, reg);
    }
};

// ---- FlatToml ----------------------------------------------------------------
class TestFlatToml : public QObject {
    Q_OBJECT
private:
    static QVariant value(const FlatToml::Document &d, const QString &key) {
        for (const FlatToml::Entry &e : d.entries)
            if (e.key == key)
                return e.value;
        return {};
    }
private slots:
    void parsesTypesCommentsAndDottedKeys() {
        const FlatToml::Document d = FlatToml::parse(
            "# header comment\n"
            "\n"
            "lang = \"tr\"   # trailing comment\n"
            "  amount=42\n"
            "neg = -7\n"
            "zero = 0\n"
            "screen = true\n"
            "battery = false\n"
            "update.check = \"auto\"\n"
            "path = 'C:\\dir # not a comment'\n");
        QVERIFY2(d.ok(), qPrintable(d.error));
        QCOMPARE(d.entries.size(), 8);
        QCOMPARE(d.entries.at(0).key, QString("lang"));
        QCOMPARE(value(d, "lang"), QVariant(QString("tr")));
        QCOMPARE(value(d, "amount"), QVariant(qint64(42)));
        QCOMPARE(value(d, "neg"), QVariant(qint64(-7)));
        QCOMPARE(value(d, "zero"), QVariant(qint64(0)));
        QCOMPARE(value(d, "screen"), QVariant(true));
        QCOMPARE(value(d, "battery"), QVariant(false));
        QCOMPARE(value(d, "update.check"), QVariant(QString("auto")));
        QCOMPARE(value(d, "path"), QVariant(QString("C:\\dir # not a comment")));
    }
    void decodesEscapes() {
        const FlatToml::Document d = FlatToml::parse(
            "s = \"q\\\"b\\\\n\\t\\n\\u00e7\\U0001F600 # x\"\n");
        QVERIFY2(d.ok(), qPrintable(d.error));
        QCOMPARE(value(d, "s").toString(),
                 QString::fromUtf8("q\"b\\n\t\n\xc3\xa7\xf0\x9f\x98\x80 # x"));
    }
    void acceptsCrlfAndMissingFinalNewline() {
        const FlatToml::Document d = FlatToml::parse("a = 1\r\nb = \"x\"");
        QVERIFY2(d.ok(), qPrintable(d.error));
        QCOMPARE(value(d, "a"), QVariant(qint64(1)));
        QCOMPARE(value(d, "b"), QVariant(QString("x")));
    }
    void malformedInputReportsLine_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<int>("line");
        QTest::newRow("missing =") << QByteArray("ok = 1\nlang \"tr\"\n") << 2;
        QTest::newRow("empty value") << QByteArray("a =\n") << 1;
        QTest::newRow("empty key") << QByteArray("= 3\n") << 1;
        QTest::newRow("key with space") << QByteArray("a b = 1\n") << 1;
        QTest::newRow("quoted key") << QByteArray("\"a\" = 1\n") << 1;
        QTest::newRow("unterminated string") << QByteArray("a = 1\n\nb = \"open\n") << 3;
        QTest::newRow("unterminated literal") << QByteArray("b = 'open\n") << 1;
        QTest::newRow("bad escape") << QByteArray("s = \"a\\xb\"\n") << 1;
        QTest::newRow("short unicode escape") << QByteArray("s = \"\\u12\"\n") << 1;
        QTest::newRow("surrogate escape") << QByteArray("s = \"\\uD800\"\n") << 1;
        QTest::newRow("raw control char") << QByteArray("s = \"a\x01" "b\"\n") << 1;
        QTest::newRow("table header") << QByteArray("a = 1\n[update]\n") << 2;
        QTest::newRow("duplicate key") << QByteArray("a = 1\nb = 2\na = 3\n") << 3;
        QTest::newRow("text after value") << QByteArray("a = 1 2\n") << 1;
        QTest::newRow("text after string") << QByteArray("a = \"x\" y\n") << 1;
        QTest::newRow("leading zero") << QByteArray("a = 01\n") << 1;
        QTest::newRow("int overflow") << QByteArray("a = 9223372036854775808\n") << 1;
        QTest::newRow("float") << QByteArray("a = 1.5\n") << 1;
        QTest::newRow("bare word") << QByteArray("a = yes\n") << 1;
        QTest::newRow("array") << QByteArray("a = [1]\n") << 1;
        QTest::newRow("multi-line string") << QByteArray("a = \"\"\"x\"\"\"\n") << 1;
        QTest::newRow("invalid utf-8") << QByteArray("a = \"\xff\"\n") << 1;
        QTest::newRow("empty dotted part") << QByteArray("update..check = 1\n") << 1;
    }
    void malformedInputReportsLine() {
        QFETCH(QByteArray, text);
        QFETCH(int, line);
        const FlatToml::Document d = FlatToml::parse(text);
        QVERIFY(!d.ok());
        QCOMPARE(d.errorLine, line);
        QVERIFY(!d.error.isEmpty());
    }
    void roundTripKeepsEveryValue() {
        const QList<FlatToml::Entry> in = {
            { "plain", QString("rsync") },
            { "tricky", QString::fromUtf8("a\"b\\c\nd\te # f 'g' \x01 \xc3\xbc\xf0\x9f\x98\x80") },
            { "empty", QString() },
            { "big", qint64(9223372036854775807LL) },
            { "small", qint64(-9223372036854775807LL - 1) },
            { "yes", true },
            { "no", false },
            { "update.check", QString("off") },
        };
        const QByteArray text = FlatToml::serialize(in);
        const FlatToml::Document d = FlatToml::parse(text);
        QVERIFY2(d.ok(), qPrintable(d.error + QLatin1String(": ") + QString::fromUtf8(text)));
        QCOMPARE(d.entries.size(), in.size());
        for (qsizetype i = 0; i < in.size(); ++i) {
            QCOMPARE(d.entries.at(i).key, in.at(i).key);
            QCOMPARE(d.entries.at(i).value, in.at(i).value);
        }
    }
};

// ---- IPC (tek örnek soketi) ---------------------------------------------------
namespace {
// Yanıtı İKİ PARÇADA yazan sahte GUI: istemci yarım satırı yanıt saymamalı.
// Ayrı iş parçacığında koşar; Ipc::query bloklayarak bekler.
class SplitReplyServer {
public:
    explicit SplitReplyServer(const QString &path) {
        m_server = new QLocalServer;
        m_server->moveToThread(&m_thread);
        m_thread.start();
        QMetaObject::invokeMethod(m_server, [this, path] {
            m_server->listen(path);
            QObject::connect(m_server, &QLocalServer::newConnection, m_server, [this] {
                QLocalSocket *c = m_server->nextPendingConnection();
                c->write("ACTI");
                c->flush();
                QTimer::singleShot(150, c, [c] {
                    c->write("VE 42\n");
                    c->flush();
                });
            });
        }, Qt::BlockingQueuedConnection);
    }
    ~SplitReplyServer() {
        QMetaObject::invokeMethod(m_server, [this] { delete m_server; },
                                  Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
private:
    QThread m_thread;
    QLocalServer *m_server = nullptr;
};
// Fake GUI for QUIT: answers OK and, if it obeys, closes (and so removes its
// socket file) a little later, like the real app leaving its event loop.
class QuitServer {
public:
    QuitServer(const QString &path, bool obeys) {
        m_server = new QLocalServer;
        m_server->moveToThread(&m_thread);
        m_thread.start();
        QMetaObject::invokeMethod(m_server, [this, path, obeys] {
            m_server->listen(path);
            QObject::connect(m_server, &QLocalServer::newConnection, m_server, [this, obeys] {
                QLocalSocket *c = m_server->nextPendingConnection();
                QObject::connect(c, &QLocalSocket::readyRead, c, [this, c, obeys] {
                    if (!c->canReadLine())
                        return;
                    const bool quit = c->readLine().trimmed() == "QUIT";
                    c->write("OK\n");
                    c->flush();
                    if (quit && obeys)
                        QTimer::singleShot(300, m_server, [this] { m_server->close(); });
                });
            });
        }, Qt::BlockingQueuedConnection);
    }
    ~QuitServer() {
        QMetaObject::invokeMethod(m_server, [this] { delete m_server; },
                                  Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
private:
    QThread m_thread;
    QLocalServer *m_server = nullptr;
};
}  // namespace

class TestIpc : public QObject {
    Q_OBJECT
private slots:
    void serverFramesLinesAcrossWrites() {
        QTemporaryDir dir;
        QStringList seen;
        IpcServer srv([&seen](const QString &cmd) { seen << cmd; return QStringLiteral("OK"); });
        const QString path = dir.filePath("s.sock");
        QVERIFY(srv.listen(path));

        QLocalSocket c;
        c.connectToServer(path);
        QTRY_COMPARE(c.state(), QLocalSocket::ConnectedState);
        c.write("STA");                     // satır parçalı gelir
        c.flush();
        QTest::qWait(50);
        QVERIFY(seen.isEmpty());            // satır sonu görülmeden işlenmez
        c.write("TUS\n");
        c.flush();
        QTRY_VERIFY(c.canReadLine());
        QCOMPARE(c.readLine(), QByteArray("OK\n"));
        QCOMPARE(seen, QStringList({ "STATUS" }));
    }
    void emptyLineMeansShow() {
        QTemporaryDir dir;
        QStringList seen;
        IpcServer srv([&seen](const QString &cmd) { seen << cmd; return QStringLiteral("OK"); });
        const QString path = dir.filePath("s.sock");
        QVERIFY(srv.listen(path));
        QLocalSocket c;
        c.connectToServer(path);
        QTRY_COMPARE(c.state(), QLocalSocket::ConnectedState);
        c.write("\n");
        c.flush();
        QTRY_COMPARE(seen, QStringList({ "SHOW" }));
    }
    // Satır sonu göndermeyen istemci tamponu şişiremez, arayüzü bekletemez.
    void overlongLineIsDropped() {
        QTemporaryDir dir;
        int calls = 0;
        IpcServer srv([&calls](const QString &) { ++calls; return QStringLiteral("OK"); });
        const QString path = dir.filePath("s.sock");
        QVERIFY(srv.listen(path));
        QLocalSocket c;
        c.connectToServer(path);
        QTRY_COMPARE(c.state(), QLocalSocket::ConnectedState);
        c.write(QByteArray(IpcServer::kMaxLine + 10, 'A'));
        c.flush();
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QLocalSocket::UnconnectedState, 1500);
        QCOMPARE(calls, 0);
    }
    void socketIsOwnerOnly() {
        QTemporaryDir dir;
        IpcServer srv([](const QString &) { return QStringLiteral("OK"); });
        const QString path = dir.filePath("s.sock");
        QVERIFY(srv.listen(path));
        const QFileDevice::Permissions p = QFileInfo(path).permissions();
        QVERIFY(!(p & (QFileDevice::ReadGroup | QFileDevice::WriteGroup
                       | QFileDevice::ReadOther | QFileDevice::WriteOther)));
    }
    // REGRESYON: istemci ilk parçada dönüp "ACTI" okuyabiliyordu.
    void queryWaitsForWholeLine() {
        QTemporaryDir dir;
        const QString path = dir.filePath("s.sock");
        SplitReplyServer srv(path);
        QCOMPARE(Ipc::query(path, QStringLiteral("STATUS")), QString("ACTIVE 42"));
    }
    void quitWaitsUntilTheInstanceIsGone() {
        QTemporaryDir dir;
        const QString path = dir.filePath("s.sock");
        QuitServer srv(path, true);
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(Ipc::quitAndWait(path, 3000));
        QVERIFY(!QFileInfo::exists(path));
    }
    // An instance that ignores QUIT (e.g. 2.0) is reported, after a bounded wait.
    void quitGivesUpOnAStubbornInstance() {
        QTemporaryDir dir;
        const QString path = dir.filePath("s.sock");
        QuitServer srv(path, false);
        QElapsedTimer t;
        t.start();
        QVERIFY(!Ipc::quitAndWait(path, 600));
        QVERIFY(t.elapsed() < 3000);
        QVERIFY(QFileInfo::exists(path));
    }
    void quitWithoutInstanceSucceeds() {
        QTemporaryDir dir;
        QVERIFY(Ipc::quitAndWait(dir.filePath("yok.sock"), 600));
    }
    void queryWithoutServerIsEmpty() {
        QTemporaryDir dir;
        QVERIFY(Ipc::query(dir.filePath("yok.sock"), QStringLiteral("STATUS")).isEmpty());
        QVERIFY(!Ipc::send(dir.filePath("yok.sock"), QStringLiteral("STOP")));
    }
    // The client talks only to a socket file of this user at the path itself:
    // not through a symlink, not to a regular file, not with no path (IPC off).
    void clientRefusesWhatIsNotOurSocket() {
        QTemporaryDir dir;
        const QString real = dir.filePath("s.sock");
        QLocalServer srv;
        QVERIFY(srv.listen(real));
        QVERIFY(Ipc::send(real, QStringLiteral("SHOW")));    // the control case
        const QString link = dir.filePath("link.sock");
        QVERIFY(QFile::link(real, link));
        QVERIFY(!Ipc::send(link, QStringLiteral("STOP")));
        QVERIFY(Ipc::query(link, QStringLiteral("STATUS"), 300, 100).isEmpty());
        const QString file = dir.filePath("file.sock");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(!Ipc::send(file, QStringLiteral("STOP")));
        QVERIFY(!Ipc::send(QString(), QStringLiteral("STOP")));
        QVERIFY(Ipc::quitAndWait(QString(), 100));
    }
};

// ---- Notifier (bildirimler) ---------------------------------------------------
// Var olmayan bir servis adıyla Notify her ortamda hata döner (oturum veri
// yolu varsa ServiceUnknown, yoksa DBusAsync'in anlık hatası): tepsi yedeği
// yolu D-Bus sunucusu taklit etmeden sınanır. Yedek, tepsi yerine kaydedilir.
namespace {
class RecordingNotifier : public Notifier {
public:
    RecordingNotifier()
        : Notifier(nullptr, nullptr, QStringLiteral("net.kaktusdev.uykusuz.test.NoSuchService")) {}
    QStringList shown;
protected:
    void fallback(const QString &body, Urgency, int) override { shown << body; }
};
}  // namespace

class TestNotifier : public QObject {
    Q_OBJECT
private slots:
    void failedNotifyFallsBack() {
        RecordingNotifier n;
        n.notify(QStringLiteral("t"), QStringLiteral("A"));
        QTRY_COMPARE(n.shown, QStringList({ "A" }));
    }
    // REGRESYON (1.6.2): ilk Notify başarısız olunca, yanıt beklenirken
    // kuyruğa giren aynı etiketli bildirim sessizce kayboluyordu.
    void queuedNotifyAlsoFallsBack() {
        RecordingNotifier n;
        n.notify(QStringLiteral("t"), QStringLiteral("A"));
        n.notify(QStringLiteral("t"), QStringLiteral("B"));   // A uçuşta
        QTRY_COMPARE(n.shown, QStringList({ "A", "B" }));
        QTest::qWait(100);
        QCOMPARE(n.shown.size(), 2);
    }
    // Yanıt beklenirken kapatılan bildirim yedeğe de düşmez.
    void closedBeforeReplyIsNotShown() {
        RecordingNotifier n;
        n.notify(QStringLiteral("t"), QStringLiteral("A"));
        n.closeTag(QStringLiteral("t"));
        QTest::qWait(300);
        QVERIFY(n.shown.isEmpty());
    }
};

// ---- SettingsStore -----------------------------------------------------
// config.toml (preferences) and state.toml (last-used values) in temporary
// XDG folders; the real home is never reached.
namespace {
QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void writeFile(const QString &path, const QByteArray &body)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(body);
}
bool ownerOnly(const QString &path)
{
    const QFileDevice::Permissions p = QFile::permissions(path);
    return p.testFlag(QFileDevice::ReadOwner) && p.testFlag(QFileDevice::WriteOwner)
        && !(p & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                  | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther));
}
}  // namespace

class TestSettingsStore : public QObject {
    Q_OBJECT
private:
    QTemporaryDir m_dir;
    ScopedEnv *m_env = nullptr;
    QString configPath() const { return PathRegistry::path(PathRegistry::Kind::ConfigFile); }
    QString statePath() const { return PathRegistry::path(PathRegistry::Kind::StateFile); }
private slots:
    void init() {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.path()).removeRecursively();
        QDir().mkpath(m_dir.path());
        m_env = new ScopedEnv;
        m_env->set("XDG_CONFIG_HOME", m_dir.filePath("config").toLocal8Bit());
        m_env->set("XDG_STATE_HOME", m_dir.filePath("state").toLocal8Bit());
    }
    void cleanup() { delete m_env; m_env = nullptr; }

    // An absent file means "all defaults", and loading never creates it.
    void absentConfigMeansDefaults() {
        QList<SettingsStore::Issue> issues;
        const SettingsStore::Config c = SettingsStore::loadConfig(&issues);
        QVERIFY(c.lang.isEmpty());
        QCOMPARE(c.updateCheck, QString("off"));
        QVERIFY(!c.broken);
        QVERIFY(issues.isEmpty());
        QVERIFY(!QFile::exists(configPath()));
    }
    void configRoundTripIsOwnerOnly() {
        SettingsStore::Config c;
        c.lang = QStringLiteral("hu");
        c.updateCheck = QStringLiteral("auto");
        QVERIFY(SettingsStore::saveConfig(c));
        QVERIFY(ownerOnly(configPath()));
        QList<SettingsStore::Issue> issues;
        const SettingsStore::Config back = SettingsStore::loadConfig(&issues);
        QVERIFY(issues.isEmpty());
        QCOMPARE(back.lang, QString("hu"));
        QCOMPARE(back.updateCheck, QString("auto"));
    }
    void autoAppsRoundTrip() {
        SettingsStore::Config c;
        QVERIFY(SettingsStore::saveConfig(c));
        QVERIFY(!readAll(configPath()).contains("auto.apps"));   // only when set
        c.autoApps = QStringList{ QStringLiteral("obs"), QStringLiteral("My App") };
        QVERIFY(SettingsStore::saveConfig(c));
        const QByteArray body = readAll(configPath());
        QVERIFY2(body.contains("auto.apps = \"obs,My App\""), body.constData());
        QList<SettingsStore::Issue> issues;
        const SettingsStore::Config back = SettingsStore::loadConfig(&issues);
        QVERIFY(issues.isEmpty());
        QCOMPARE(back.autoApps, (QStringList{ "obs", "My App" }));
    }
    void autoAppsAreTrimmedAndUnique() {
        writeFile(configPath(), "auto.apps = \" obs ,, vlc,obs , \"\n");
        QList<SettingsStore::Issue> issues;
        QCOMPARE(SettingsStore::loadConfig(&issues).autoApps, (QStringList{ "obs", "vlc" }));
        QVERIFY(issues.isEmpty());
        writeFile(configPath(), "auto.apps = \"\"\n");
        QVERIFY(SettingsStore::loadConfig(&issues).autoApps.isEmpty());
        QVERIFY(issues.isEmpty());
    }
    void autoAppsWrongTypeIsReported() {
        writeFile(configPath(), "auto.apps = 3\n");
        QList<SettingsStore::Issue> issues;
        QVERIFY(SettingsStore::loadConfig(&issues).autoApps.isEmpty());
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.at(0).kind, SettingsStore::Issue::Kind::InvalidValue);
        QCOMPARE(issues.at(0).key, QString("auto.apps"));
    }
    // A config the user broke by hand is reported and never overwritten.
    void parseErrorIsReportedAndFileKept() {
        const QByteArray broken("lang = \"tr\"\nupdate.check = \"auto\n");
        writeFile(configPath(), broken);
        QList<SettingsStore::Issue> issues;
        SettingsStore::Config c = SettingsStore::loadConfig(&issues);
        QVERIFY(c.broken);
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.at(0).kind, SettingsStore::Issue::Kind::Parse);
        QCOMPARE(issues.at(0).line, 2);
        QCOMPARE(issues.at(0).path, configPath());
        QVERIFY(c.lang.isEmpty());                 // nothing half-read
        c.lang = QStringLiteral("en");
        QVERIFY(!SettingsStore::saveConfig(c));
        QCOMPARE(readAll(configPath()), broken);
    }
    void unknownKeysAreReportedAndKept() {
        writeFile(configPath(), "lang = \"tr\"\nfuture = 3\n");
        QList<SettingsStore::Issue> issues;
        SettingsStore::Config c = SettingsStore::loadConfig(&issues);
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.at(0).kind, SettingsStore::Issue::Kind::UnknownKey);
        QCOMPARE(issues.at(0).key, QString("future"));
        c.lang = QStringLiteral("hu");
        QVERIFY(SettingsStore::saveConfig(c));
        const QByteArray body = readAll(configPath());
        QVERIFY2(body.contains("future = 3"), body.constData());
        QVERIFY2(body.contains("lang = \"hu\""), body.constData());
    }
    void invalidValuesFallBackToDefaults() {
        writeFile(configPath(), "lang = 5\nupdate.check = \"sometimes\"\n");
        QList<SettingsStore::Issue> issues;
        const SettingsStore::Config c = SettingsStore::loadConfig(&issues);
        QCOMPARE(issues.size(), 2);
        for (const SettingsStore::Issue &i : issues)
            QCOMPARE(i.kind, SettingsStore::Issue::Kind::InvalidValue);
        QVERIFY(c.lang.isEmpty());
        QCOMPARE(c.updateCheck, QString("off"));
        QVERIFY(!c.broken);
    }
    // REGRESYON (1.x): the settings file followed the umask (0664).
    void stateRoundTripIsOwnerOnly() {
        AppSettings a;
        a.mode = 3;
        a.procName = QStringLiteral("rsync \"x\"");
        a.amount = 7;
        a.unitIndex = 1;
        a.until = QStringLiteral("08:30");
        a.screen = true;
        a.battery = true;
        a.battThreshold = 25;
        a.battResume = true;
        a.endWarnMin = 5;
        a.endActionIndex = 2;
        QVERIFY(SettingsStore::saveState(a));
        QVERIFY(ownerOnly(statePath()));
        QVERIFY(!QFile::exists(configPath()));     // last-used values never go to config
        QList<SettingsStore::Issue> issues;
        const AppSettings back = SettingsStore::loadState(&issues);
        QVERIFY(issues.isEmpty());
        QCOMPARE(back.mode, 3);
        QCOMPARE(back.procName, QString("rsync \"x\""));
        QCOMPARE(back.amount, 7);
        QCOMPARE(back.unitIndex, 1);
        QCOMPARE(back.until, QString("08:30"));
        QVERIFY(back.screen);
        QVERIFY(back.battery);
        QCOMPARE(back.battThreshold, 25);
        QVERIFY(back.battResume);
        QCOMPARE(back.endWarnMin, 5);
        QCOMPARE(back.endActionIndex, 2);
    }
    // Hand-edited/broken state: an invalid index fell to -1 and "hours" was
    // read as minutes. Choice indexes fall back to the default, they are not
    // clamped: an out-of-range end action must not round to "power off".
    void outOfRangeStateFallsBackSafely() {
        writeFile(statePath(), "mode = 9\nunit_index = 7\nend_action = 9\namount = 0\n"
                               "end_warn_min = -4\nbattery_threshold = 500\n");
        const AppSettings a = SettingsStore::loadState(nullptr);
        QCOMPARE(a.mode, 0);
        QCOMPARE(a.unitIndex, 0);
        QCOMPARE(a.endActionIndex, 0);
        QCOMPARE(a.amount, 1);
        QCOMPARE(a.endWarnMin, 0);
        QCOMPARE(a.battThreshold, 100);
    }
    void unchangedStateIsNotRewritten() {
        AppSettings a;
        a.amount = 4;
        QVERIFY(SettingsStore::saveState(a));
        const QDateTime old = QDateTime::currentDateTimeUtc().addSecs(-3600);
        {
            QFile f(statePath());
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        }
        QVERIFY(SettingsStore::saveState(a));
        QCOMPARE(QFileInfo(statePath()).lastModified().toUTC().toSecsSinceEpoch(),
                 old.toSecsSinceEpoch());
        a.amount = 5;
        QVERIFY(SettingsStore::saveState(a));
        QVERIFY(QFileInfo(statePath()).lastModified().toUTC() > old);
    }
};

// ---- Installer / Uninstaller -------------------------------------------------
static bool allInstalled(const Installer::Report &r)
{
    for (const Installer::FileResult &f : r.files)
        if (f.outcome == Installer::FileResult::Outcome::Failed)
            return false;
    return !r.files.isEmpty();
}

// Each test gets its own HOME and XDG folders; PATH points at an empty folder
// so no desktop-cache tool runs.
class TestFootprint : public QObject {
    Q_OBJECT
private:
    QTemporaryDir *m_dir = nullptr;
    ScopedEnv *m_env = nullptr;
    QString m_fakeBinary;

    static QString p(PathRegistry::Kind k) { return PathRegistry::path(k); }
    static bool present(const QString &path) {
        const QFileInfo fi(path);
        return fi.exists() || fi.isSymLink();
    }
    static QByteArray resource(const char *name) {
        QFile f(QStringLiteral(":/install/") + QLatin1String(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    // Every path under the sandbox whose name mentions the app.
    QStringList traces() const {
        QStringList out;
        QDirIterator it(m_dir->path(), QDir::AllEntries | QDir::Hidden | QDir::System
                                           | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            // Relative: the sandbox folder's own name contains the test's name.
            const QString f = QDir(m_dir->path()).relativeFilePath(it.next());
            if (f.contains(QLatin1String("uykusuz"), Qt::CaseInsensitive)
                && !f.startsWith(QLatin1String("src/")))
                out << f;
        }
        return out;
    }
    void useAppData() {
        SettingsStore::Config c;
        c.lang = QStringLiteral("tr");
        QVERIFY(SettingsStore::saveConfig(c));
        QVERIFY(SettingsStore::saveState(AppSettings()));
        QVERIFY(Autostart::setEnabled(p(PathRegistry::Kind::Autostart), true,
                                      p(PathRegistry::Kind::Binary)));
    }
private slots:
    void init() {
        m_dir = new QTemporaryDir;
        QVERIFY(m_dir->isValid());
        m_env = new ScopedEnv;
        const QString home = m_dir->filePath("home");
        QDir().mkpath(home);
        QDir().mkpath(m_dir->filePath("emptypath"));
        QDir().mkpath(m_dir->filePath("run"));
        QVERIFY(QFile::setPermissions(m_dir->filePath("run"), QFileDevice::ReadOwner
                                          | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        m_env->set("HOME", home.toLocal8Bit());
        m_env->unset("XDG_CONFIG_HOME");
        m_env->unset("XDG_STATE_HOME");
        m_env->unset("XDG_DATA_HOME");
        m_env->set("XDG_RUNTIME_DIR", m_dir->filePath("run").toLocal8Bit());
        m_env->set("PATH", m_dir->filePath("emptypath").toLocal8Bit());
        QDir().mkpath(m_dir->filePath("src"));
        m_fakeBinary = m_dir->filePath("src/uykusuz-2.1.0-linux-x86_64.AppImage");
        writeFile(m_fakeBinary, QByteArray("\x7f" "ELF fake program body"));
    }
    void cleanup() {
        delete m_env;
        m_env = nullptr;
        delete m_dir;
        m_dir = nullptr;
    }

    void desktopEntryPointsAtInstalledBinary() {
        const QByteArray out = Installer::desktopEntry(
            "[Desktop Entry]\nName=Uykusuz\nExec=uykusuz\nTryExec=uykusuz\n"
            "[Desktop Action Tray]\nExec=uykusuz --hidden\n",
            "/home/a b/.local/bin/uykusuz");
        QCOMPARE(out, QByteArray("[Desktop Entry]\nName=Uykusuz\n"
                                 "Exec=\"/home/a b/.local/bin/uykusuz\"\n"
                                 "TryExec=/home/a b/.local/bin/uykusuz\n"
                                 "[Desktop Action Tray]\n"
                                 "Exec=\"/home/a b/.local/bin/uykusuz\" --hidden\n"));
    }
    void installWritesEveryProgramFile() {
        const Installer::Report r = Installer::install(m_fakeBinary);
        QVERIFY(allInstalled(r));
        using K = PathRegistry::Kind;
        const QString bin = p(K::Binary);
        QCOMPARE(readAll(bin), readAll(m_fakeBinary));
        QVERIFY(QFileInfo(bin).isExecutable());
        QCOMPARE(readAll(p(K::Icon)), resource("uykusuz.svg"));
        QCOMPARE(readAll(p(K::Metainfo)), resource("net.kaktusdev.uykusuz.metainfo.xml"));
        QCOMPARE(readAll(p(K::BashCompletion)), resource("uykusuz.bash-completion"));
        QCOMPARE(readAll(p(K::ZshCompletion)), resource("_uykusuz"));
        QCOMPARE(readAll(p(K::KunyeRecord)), resource("kunye.toml"));
        const QByteArray man = readAll(p(K::ManPage));
        QVERIFY(man.startsWith(".TH UYKUSUZ 1"));
        QVERIFY(!man.contains("@PROJECT_VERSION@"));
        const QByteArray desktop = readAll(p(K::Desktop));
        QVERIFY2(desktop.contains("\nExec=\"" + bin.toUtf8() + "\"\n"), desktop.constData());
        QVERIFY(desktop.contains("\nTryExec=" + bin.toUtf8() + "\n"));
        // Only program files: no settings, no autostart, no temp files left.
        QVERIFY(!present(p(K::ConfigDir)));
        QVERIFY(!present(p(K::StateDir)));
        QVERIFY(!present(p(K::Autostart)));
        QCOMPARE(QDir(QFileInfo(bin).absolutePath()).entryList(QDir::Files | QDir::Hidden),
                 QStringList({ "uykusuz" }));
    }
    // Running the installed copy's `install` again must not copy it onto itself.
    void reinstallFromTheInstalledBinarySkipsTheCopy() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        const QString bin = p(PathRegistry::Kind::Binary);
        const Installer::Report r = Installer::install(bin);
        QVERIFY(allInstalled(r));
        bool skipped = false;
        for (const Installer::FileResult &f : r.files)
            if (f.path == bin)
                skipped = f.outcome == Installer::FileResult::Outcome::AlreadyInstalled;
        QVERIFY(skipped);
        QCOMPARE(readAll(bin), readAll(m_fakeBinary));
    }
    void installReplacesAnOlderBinary() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        writeFile(m_fakeBinary, "new version");
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        QCOMPARE(readAll(p(PathRegistry::Kind::Binary)), QByteArray("new version"));
    }
    void uninstallLeavesNothing() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        useAppData();
        QVERIFY(!traces().isEmpty());
        const Uninstaller::Report r = Uninstaller::run({});
        QVERIFY(r.ok());
        QCOMPARE(traces(), QStringList());
        for (const QString &v : PathRegistry::vendorDirs())
            QVERIFY2(!present(v), qPrintable(v));
        // A second run finds nothing and still succeeds.
        const Uninstaller::Report again = Uninstaller::run({});
        QVERIFY(again.ok());
        QVERIFY(again.removed.isEmpty());
    }
    void keepDataKeepsOnlySettings() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        useAppData();
        Uninstaller::Options o;
        o.removeData = false;
        const Uninstaller::Report r = Uninstaller::run(o);
        QVERIFY(r.ok());
        using K = PathRegistry::Kind;
        for (const PathRegistry::Entry &e : PathRegistry::entries()) {
            const bool data = e.kind == K::ConfigDir || e.kind == K::ConfigFile
                || e.kind == K::StateDir || e.kind == K::StateFile;
            QVERIFY2(present(e.path) == data, qPrintable(e.path));
        }
    }
    void dryRunChangesNothing() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        useAppData();
        const QStringList before = traces();
        Uninstaller::Options o;
        o.dryRun = true;
        const QList<Uninstaller::PlanItem> plan = Uninstaller::plan(o);
        int removals = 0;
        for (const Uninstaller::PlanItem &i : plan)
            removals += i.action == Uninstaller::Action::Remove;
        QCOMPARE(removals, 13);   // 8 program files, autostart, config + state with folders
        QVERIFY(Uninstaller::run(o).ok());
        QCOMPARE(traces(), before);
    }
    // Nothing that is not ours is deleted, and what blocks a folder is reported.
    void foreignFilesSurviveAndAreReported() {
        QVERIFY(allInstalled(Installer::install(m_fakeBinary)));
        useAppData();
        const QString vendorOther = m_dir->filePath("home/.config/kaktusdev/other-app.toml");
        const QString inOurDir = p(PathRegistry::Kind::ConfigDir) + QStringLiteral("notes.txt");
        writeFile(vendorOther, "x");
        writeFile(inOurDir, "user notes");
        const Uninstaller::Report r = Uninstaller::run({});
        QVERIFY(!r.ok());
        QCOMPARE(r.leftovers.size(), 1);
        QCOMPARE(r.leftovers.at(0).path, p(PathRegistry::Kind::ConfigDir));
        QCOMPARE(r.leftovers.at(0).reason, Uninstaller::Leftover::Reason::NotEmpty);
        QCOMPARE(readAll(vendorOther), QByteArray("x"));
        QCOMPARE(readAll(inOurDir), QByteArray("user notes"));
        QVERIFY(!present(p(PathRegistry::Kind::Binary)));
    }
    // A symlinked entry is unlinked; its target is never touched.
    void symlinkIsRemovedNotItsTarget() {
        const QString target = m_dir->filePath("src/elsewhere");
        writeFile(target, "keep me");
        const QString bin = p(PathRegistry::Kind::Binary);
        QDir().mkpath(QFileInfo(bin).absolutePath());
        QVERIFY(QFile::link(target, bin));
        QVERIFY(Uninstaller::run({}).ok());
        QVERIFY(!present(bin));
        QCOMPARE(readAll(target), QByteArray("keep me"));
    }
    void staleSocketIsRemovedLiveOneIsReported() {
        const QString sock = p(PathRegistry::Kind::Socket);
        {
            QLocalServer live;
            QVERIFY(live.listen(sock));
            const Uninstaller::Report r = Uninstaller::run({});
            QCOMPARE(r.leftovers.size(), 1);
            QCOMPARE(r.leftovers.at(0).reason, Uninstaller::Leftover::Reason::InstanceRunning);
            QVERIFY(present(sock));
            Uninstaller::Options gui;
            gui.fromRunningGui = true;     // the GUI's own socket goes when it quits
            QVERIFY(Uninstaller::run(gui).ok());
        }
        writeFile(sock, "");               // stale leftover of a crashed instance
        QVERIFY(Uninstaller::run({}).ok());
        QVERIFY(!present(sock));
    }
};

int main(int argc, char **argv)
{
    // HOME and every XDG base point into a temporary folder that is removed
    // on exit: the tests leave no trace in the real home (not even ~/.qttest)
    // and never see the real installation. Set before any QStandardPaths call.
    QTemporaryDir sandbox;
    if (!sandbox.isValid())
        return 1;
    const QString runtimeDir = sandbox.filePath(QStringLiteral("runtime"));
    if (!QDir().mkpath(runtimeDir)
        || !QFile::setPermissions(runtimeDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                  | QFileDevice::ExeOwner))
        return 1;
    qputenv("HOME", sandbox.filePath(QStringLiteral("home")).toLocal8Bit());
    qputenv("XDG_CONFIG_HOME", sandbox.filePath(QStringLiteral("home/.config")).toLocal8Bit());
    qputenv("XDG_STATE_HOME", sandbox.filePath(QStringLiteral("home/.local/state")).toLocal8Bit());
    qputenv("XDG_DATA_HOME", sandbox.filePath(QStringLiteral("home/.local/share")).toLocal8Bit());
    qputenv("XDG_CACHE_HOME", sandbox.filePath(QStringLiteral("home/.cache")).toLocal8Bit());
    qputenv("XDG_RUNTIME_DIR", runtimeDir.toLocal8Bit());

    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    int status = 0;
    TestTimeParse t1;            status |= QTest::qExec(&t1, argc, argv);
    TestTranslator t3;           status |= QTest::qExec(&t3, argc, argv);
    TestProcUtil t4;             status |= QTest::qExec(&t4, argc, argv);
    TestArgSplit t5;             status |= QTest::qExec(&t5, argc, argv);
    TestTextSanitize t7;         status |= QTest::qExec(&t7, argc, argv);
    TestAutostart t8;            status |= QTest::qExec(&t8, argc, argv);
    TestSelfPath t21;            status |= QTest::qExec(&t21, argc, argv);
    TestSystemStatus t11;        status |= QTest::qExec(&t11, argc, argv);
    TestExecCandidates t14;      status |= QTest::qExec(&t14, argc, argv);
    TestUpdateCheck t12;         status |= QTest::qExec(&t12, argc, argv);
    TestInhibitorController t9;  status |= QTest::qExec(&t9, argc, argv);
    TestBatteryMonitor t16;      status |= QTest::qExec(&t16, argc, argv);
    TestFlatToml t20;            status |= QTest::qExec(&t20, argc, argv);
    TestPathRegistry t19;        status |= QTest::qExec(&t19, argc, argv);
    TestIpc t17;                 status |= QTest::qExec(&t17, argc, argv);
    TestNotifier t18;            status |= QTest::qExec(&t18, argc, argv);
    TestBatteryGuard t15;        status |= QTest::qExec(&t15, argc, argv);
    TestAutoTrigger t23;         status |= QTest::qExec(&t23, argc, argv);
    TestSettingsStore t10;       status |= QTest::qExec(&t10, argc, argv);
    TestFootprint t22;           status |= QTest::qExec(&t22, argc, argv);
    return status;
}

#include "uykusuz_tests.moc"
