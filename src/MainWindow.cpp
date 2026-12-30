// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"
#include "StatusReader.h"
#include "Translator.h"
#include "AutoTrigger.h"
#include "BatteryMonitor.h"
#include "ProcUtil.h"
#include "SettingsStore.h"
#include "Autostart.h"
#include "TimeParse.h"
#include "UpdateCheck.h"
#include "Notifier.h"
#include "Version.h"
#include "PathRegistry.h"
#include "Uninstaller.h"
#include "SelfPath.h"

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QRadioButton>
#include <QSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QTimeEdit>
#include <QLabel>
#include <QPushButton>
#include <QGroupBox>
#include <QButtonGroup>
#include <QTabWidget>
#include <QListWidget>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QCloseEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QDateTime>
#include <QDBusConnection>
#include <QIcon>
#include <QTimer>
#include <QMessageBox>
#include <QFileInfo>

#include <algorithm>
#include <memory>
#include <utility>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    m_ctl = new InhibitorController(this);
    // Async: açılış UPower'a rehin olmaz; durum gelince kutular açılır.
    m_batt = new BatteryMonitor(BatteryMonitor::Init::Async, this);
    m_guard = new BatteryGuard(m_ctl, this);
    connect(m_guard, &BatteryGuard::resumeFinished, this, &MainWindow::onResumeFinished);
    m_auto = new AutoTrigger(&ProcUtil::firstRunning, this);
    m_updates = new UpdateCheck(this);
    m_iconActive = QIcon(":/icons/eye-open.svg");
    m_iconIdle   = QIcon(":/icons/eye-closed.svg");

    setWindowIcon(m_iconIdle);

    buildUi();
    buildTray();
    m_notify = new Notifier(m_tray, this);
    wire();

    loadSettings();
    m_autostart->setChecked(Autostart::isEnabled(Autostart::defaultPath()));
    connect(m_autostart, &QCheckBox::toggled, this, &MainWindow::setAutostart);

    connect(qApp, &QCoreApplication::aboutToQuit, this, &MainWindow::saveSettings);

    applyThemedStyles();
    retranslateUi();
    m_auto->setApps(m_config.autoApps);
    // Durum paneli burada okunmaz: pencere görünürse showEvent tazeler,
    // --hidden açılışta görünmeyen panel için D-Bus'a çıkılmaz.
    resize(430, 0);
}

// ---------------------------------------------------------------------------

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // --- üst: hep görünen durum ---
    auto *header = new QHBoxLayout();
    m_logo = new QLabel();
    m_logo->setPixmap(m_iconIdle.pixmap(28, 28));
    m_title = new QLabel();
    m_pill = new QLabel();
    m_pill->setAlignment(Qt::AlignCenter);
    m_pill->setFixedHeight(24);
    m_pill->setMinimumWidth(64);
    header->addWidget(m_logo);
    header->addWidget(m_title);
    m_version = new QLabel(QStringLiteral("v" UYKUSUZ_VERSION));
    // rengi applyThemedStyles verir
    header->addWidget(m_version);
    header->addStretch();
    header->addWidget(m_pill);
    root->addLayout(header);

    m_countdown = new QLabel();
    m_countdown->setAlignment(Qt::AlignCenter);
    m_countdown->setStyleSheet("font-size:20pt; font-weight:600; padding:2px;");
    root->addWidget(m_countdown);

    m_tabs = new QTabWidget();

    // ===== Sekme 1: Denetim =====
    auto *ctrl = new QWidget();
    auto *cl = new QVBoxLayout(ctrl);
    cl->setContentsMargins(4, 10, 4, 4);

    m_modeBox = new QGroupBox();
    auto *ml = new QGridLayout(m_modeBox);
    ml->setVerticalSpacing(8);
    m_rIndefinite = new QRadioButton();
    m_rDuration   = new QRadioButton();
    m_rUntil      = new QRadioButton();
    m_rProcess    = new QRadioButton();
    m_rIndefinite->setChecked(true);
    auto *grp = new QButtonGroup(this);
    grp->addButton(m_rIndefinite);
    grp->addButton(m_rDuration);
    grp->addButton(m_rUntil);
    grp->addButton(m_rProcess);
    m_spinAmount = new QSpinBox();
    m_spinAmount->setValue(1);
    m_unit = new QComboBox();
    m_unit->addItems({ "", "" });
    // Üst sınır birime göre kurulur; sabit 999 "saat" seçeneği, süreyi
    // milisaniyeye çeviren aritmetiğin taşabildiği bir aralık bırakıyordu.
    applyDurationLimit();
    m_until = new QTimeEdit();
    m_until->setDisplayFormat("HH:mm");
    m_until->setTime(QTime::currentTime().addSecs(3600));
    m_procCombo = new QComboBox();
    m_procCombo->setEditable(true);
    m_procCombo->setMinimumContentsLength(12);
    m_procRefresh = new QPushButton("⟳");
    m_procRefresh->setFixedWidth(32);
    m_procRefresh->setCursor(Qt::PointingHandCursor);
    ml->addWidget(m_rIndefinite, 0, 0, 1, 3);
    ml->addWidget(m_rDuration,   1, 0);
    ml->addWidget(m_spinAmount,  1, 1);
    ml->addWidget(m_unit,        1, 2);
    ml->addWidget(m_rUntil,      2, 0);
    ml->addWidget(m_until,       2, 1, 1, 2);
    ml->addWidget(m_rProcess,    3, 0);
    ml->addWidget(m_procCombo,   3, 1);
    ml->addWidget(m_procRefresh, 3, 2);
    cl->addWidget(m_modeBox);

    m_screen = new QCheckBox();
    cl->addWidget(m_screen);

    m_endBox = new QGroupBox();
    auto *el = new QVBoxLayout(m_endBox);
    m_endAction = new QComboBox();
    m_endAction->addItems({ "", "", "", "" });
    el->addWidget(m_endAction);
    cl->addWidget(m_endBox);
    cl->addStretch();
    m_tabs->addTab(ctrl, QString());

    // ===== Sekme 2: Ayarlar =====
    auto *sets = new QWidget();
    auto *sl = new QVBoxLayout(sets);
    sl->setContentsMargins(4, 10, 4, 4);
    sl->setSpacing(10);

    m_battery = new QCheckBox();
    auto *battRow = new QHBoxLayout();
    battRow->addWidget(m_battery);
    m_battThreshold = new QSpinBox();
    m_battThreshold->setRange(0, 100);
    m_battThreshold->setValue(0);
    m_battThreshold->setSuffix("%");
    m_battThLabel = new QLabel();
    battRow->addStretch();
    battRow->addWidget(m_battThLabel);
    battRow->addWidget(m_battThreshold);
    sl->addLayout(battRow);

    m_battResume = new QCheckBox();
    sl->addWidget(m_battResume);

    m_autoLabel = new QLabel();
    m_autoLabel->setWordWrap(true);
    sl->addWidget(m_autoLabel);
    m_autoList = new QListWidget();
    m_autoList->setFixedHeight(m_autoList->fontMetrics().height() * 4);
    m_autoLabel->setBuddy(m_autoList);
    sl->addWidget(m_autoList);
    auto *autoRow = new QHBoxLayout();
    m_autoCombo = new QComboBox();
    m_autoCombo->setEditable(true);
    m_autoCombo->setMinimumContentsLength(12);
    m_autoRefresh = new QPushButton("⟳");
    m_autoRefresh->setFixedWidth(32);
    m_autoRefresh->setCursor(Qt::PointingHandCursor);
    m_autoAdd = new QPushButton();
    m_autoRemove = new QPushButton();
    m_autoRemove->setEnabled(false);       // until a row is selected
    autoRow->addWidget(m_autoCombo, 1);
    autoRow->addWidget(m_autoRefresh);
    autoRow->addWidget(m_autoAdd);
    autoRow->addWidget(m_autoRemove);
    sl->addLayout(autoRow);

    auto *warnRow = new QHBoxLayout();
    m_endWarnLabel = new QLabel();
    m_endWarn = new QSpinBox();
    m_endWarn->setRange(0, 60);
    m_endWarn->setValue(2);
    warnRow->addWidget(m_endWarnLabel);
    warnRow->addStretch();
    warnRow->addWidget(m_endWarn);
    sl->addLayout(warnRow);

    m_autostart = new QCheckBox();
    sl->addWidget(m_autostart);

    auto *langRow = new QHBoxLayout();
    m_langLabel = new QLabel();
    m_langCombo = new QComboBox();
    for (const auto &pair : Translator::instance().available())
        m_langCombo->addItem(pair.second, pair.first);
    langRow->addWidget(m_langLabel);
    langRow->addWidget(m_langCombo);
    langRow->addStretch();
    sl->addLayout(langRow);
    sl->addStretch();

    auto *uninstallRow = new QHBoxLayout();
    m_uninstallBtn = new QPushButton();
    uninstallRow->addStretch();
    uninstallRow->addWidget(m_uninstallBtn);
    sl->addLayout(uninstallRow);
    m_tabs->addTab(sets, QString());

    // ===== Sekme 3: Sistem =====
    auto *sys = new QWidget();
    auto *syl = new QVBoxLayout(sys);
    syl->setContentsMargins(4, 10, 4, 4);
    buildStatusPanel(syl);
    syl->addStretch();
    m_tabs->addTab(sys, QString());

    // ===== Sekme 4: Hakkında =====
    buildAboutTab();

    root->addWidget(m_tabs);

    // --- alt: hep görünen ana buton + ipucu ---
    // Yıkıcı süre sonu eylemine son dakika freni. Yalnızca uyarı anından
    // eylem anına kadar görünür; ana butonla karışmasın diye ayrı ve kırmızı.
    m_cancelEndBtn = new QPushButton();
    m_cancelEndBtn->setMinimumHeight(34);
    m_cancelEndBtn->setCursor(Qt::PointingHandCursor);
    m_cancelEndBtn->setStyleSheet(
        "QPushButton{background:#b3261e;color:white;border:none;"
        "border-radius:8px;font-weight:600;}");
    m_cancelEndBtn->setVisible(false);
    root->addWidget(m_cancelEndBtn);

    m_toggle = new QPushButton();
    m_toggle->setMinimumHeight(42);
    m_toggle->setCursor(Qt::PointingHandCursor);
    root->addWidget(m_toggle);

    m_hint = new QLabel();
    m_hint->setWordWrap(true);
    // rengi applyThemedStyles verir
    root->addWidget(m_hint);

    setCentralWidget(central);
}

void MainWindow::buildStatusPanel(QVBoxLayout *root)
{
    m_sysBox = new QGroupBox();
    auto *outer = new QVBoxLayout(m_sysBox);

    m_stInhib = new QLabel("—");
    m_stInhib->setWordWrap(true);
    // İçerik logind'den gelir ve "who"/"why" alanlarını inhibitor kaydeden
    // herhangi bir süreç belirler. QLabel varsayılanı AutoText olduğu için
    // "<b>SISTEM</b>" ya da "<img src=...>" zengin metin olarak işlenirdi.
    m_stInhib->setTextFormat(Qt::PlainText);
    m_stInhib->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // rengi applyThemedStyles verir
    outer->addWidget(m_stInhib);

    auto *rbRow = new QHBoxLayout();
    m_refreshBtn = new QPushButton();
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindow::refreshStatus);
    rbRow->addStretch();
    rbRow->addWidget(m_refreshBtn);
    outer->addLayout(rbRow);

    root->addWidget(m_sysBox);
}

namespace {

// Tema-duyarlı ikincil renkler paletten HESAPLANIR, rol adına güvenilmez.
//
// Neden: palette(mid) ve palette(bright-text) gibi roller temadan temaya
// öngörülemez — Breeze açıkta bright-text BEYAZDIR ve mid açık gridir; ikisi
// yan yana gelince metin okunmaz olur (durum kapsülünün pasif hâli tam böyle
// kırılıyordu). windowText↔window karışımı ise her temada tanım gereği
// zıt uçlardan başlar; karışım oranı kontrastı garanti eder.
QColor mixColors(const QColor &a, const QColor &b, float t)
{
    // Qt 6'da renk bileşenleri float'tır; qreal karışımı -Wfloat-conversion
    // uyarısı üretir, aritmetik baştan float yapılır.
    return QColor::fromRgbF(a.redF()   * (1.0f - t) + b.redF()   * t,
                            a.greenF() * (1.0f - t) + b.greenF() * t,
                            a.blueF()  * (1.0f - t) + b.blueF()  * t);
}

QString mutedTextCss(const QPalette &p)   // %60 güçte metin: okunur ama geride
{
    return mixColors(p.color(QPalette::WindowText),
                     p.color(QPalette::Window), 0.40f).name();
}

QString subtleBgCss(const QPalette &p, float strength)
{
    return mixColors(p.color(QPalette::Window),
                     p.color(QPalette::WindowText), strength).name();
}

void fillProcessCombo(QComboBox *combo)
{
    const QString cur = combo->currentText();
    combo->clear();
    QStringList list = ProcUtil::runningApps();
    if (list.isEmpty())
        list = ProcUtil::runningNames();  // hiç eşleşme yoksa boş kalmasın
    combo->addItems(list);
    if (!cur.isEmpty())
        combo->setEditText(cur);
}

// Translation key naming a destructive end action (warning texts).
const char *endActionKey(InhibitorController::EndAction a)
{
    if (a == InhibitorController::EndAction::Hibernate) return "end_hibernate";
    if (a == InhibitorController::EndAction::PowerOff) return "end_poweroff";
    return "end_suspend";
}

}  // namespace

void MainWindow::buildAboutTab()
{
    auto *about = new QWidget();
    auto *al = new QVBoxLayout(about);
    al->setContentsMargins(12, 18, 12, 8);
    al->setSpacing(6);

    // --- Kimlik bloğu: ortalanmış ikon + ad + sürüm rozeti ---
    auto *icon = new QLabel();
    icon->setPixmap(m_iconActive.pixmap(72, 72));
    icon->setAlignment(Qt::AlignHCenter);
    al->addWidget(icon);

    auto *name = new QLabel(QStringLiteral("Uykusuz"));
    name->setAlignment(Qt::AlignHCenter);
    name->setStyleSheet("font-size: 17pt; font-weight: 700; letter-spacing: 1px;");
    al->addWidget(name);

    // Sürüm rozeti: hap biçimli, tema paletine bağlı (koyu/açık ikisinde de
    // okunur). Metni retranslateUi doldurur ("Sürüm 1.5.2" vb.).
    m_aboutVersion = new QLabel();
    m_aboutVersion->setAlignment(Qt::AlignCenter);
    // renkleri applyThemedStyles verir
    auto *chipRow = new QHBoxLayout();
    chipRow->addStretch();
    chipRow->addWidget(m_aboutVersion);
    chipRow->addStretch();
    al->addLayout(chipRow);

    al->addSpacing(4);

    m_aboutText = new QLabel();
    m_aboutText->setWordWrap(true);
    m_aboutText->setAlignment(Qt::AlignHCenter);
    m_aboutText->setStyleSheet("color: palette(text);");
    al->addWidget(m_aboutText);

    // Bağlantılar derleme sabitleridir (gömülü https adresler); dışarıdan
    // gelen hiçbir metin bu etikete yazılmaz.
    auto *links = new QLabel(QStringLiteral(
        "<a href='" UYKUSUZ_HOMEPAGE "'>kaktusdev.net</a>&nbsp;&nbsp;·&nbsp;&nbsp;"
        "<a href='https://github.com/" UYKUSUZ_REPO "'>GitHub</a>&nbsp;&nbsp;·&nbsp;&nbsp;"
        "<a href='https://github.com/" UYKUSUZ_REPO "/blob/main/LICENSE'>GPL-3.0-or-later</a>&nbsp;&nbsp;·&nbsp;&nbsp;"
        "<a href='https://www.gnu.org/licenses/lgpl-3.0.html'>Qt: LGPLv3</a>"));
    links->setTextFormat(Qt::RichText);
    links->setAlignment(Qt::AlignHCenter);
    links->setOpenExternalLinks(true);
    al->addWidget(links);

    m_aboutEnv = new QLabel(QStringLiteral("Qt %1 · %2")
                                .arg(QString::fromLatin1(qVersion()),
                                     QSysInfo::prettyProductName()));
    m_aboutEnv->setAlignment(Qt::AlignHCenter);
    al->addWidget(m_aboutEnv);   // rengi applyThemedStyles verir

    al->addSpacing(10);

    // --- Güncellemeler: kendi çerçevesinde, kimlik bloğundan ayrık ---
    m_updateGroup = new QGroupBox();
    auto *gl = new QVBoxLayout(m_updateGroup);
    gl->setSpacing(6);

    m_updateOnStart = new QCheckBox();
    gl->addWidget(m_updateOnStart);

    auto *updRow = new QHBoxLayout();
    m_updateBtn = new QPushButton();
    m_updateBtn->setCursor(Qt::PointingHandCursor);
    m_updateResult = new QLabel();
    m_updateResult->setWordWrap(true);
    m_updateResult->setTextFormat(Qt::RichText);
    m_updateResult->setOpenExternalLinks(true);   // yalnızca https GitHub linki yazılır
    updRow->addWidget(m_updateBtn);
    updRow->addSpacing(6);
    updRow->addWidget(m_updateResult, 1);
    gl->addLayout(updRow);

    al->addWidget(m_updateGroup);

    al->addStretch();
    m_tabs->addTab(about, QString());
}

void MainWindow::applyThemedStyles()
{
    const QPalette p = palette();
    const QString muted = mutedTextCss(p);

    m_version->setStyleSheet(QStringLiteral(
        "color: %1; font-size: 9pt; padding-top: 6px;").arg(muted));
    m_hint->setStyleSheet(QStringLiteral(
        "color: %1; font-size: 9pt;").arg(muted));
    m_stInhib->setStyleSheet(QStringLiteral(
        "color: %1; font-size: 9pt;").arg(muted));
    if (m_aboutEnv)
        m_aboutEnv->setStyleSheet(QStringLiteral(
            "color: %1; font-size: 9pt;").arg(muted));
    if (m_aboutVersion)
        m_aboutVersion->setStyleSheet(QStringLiteral(
            "QLabel { background: %1; color: %2; border: 1px solid %3;"
            " border-radius: 10px; padding: 2px 14px; font-size: 9pt; }")
            .arg(subtleBgCss(p, 0.10f),
                 p.color(QPalette::WindowText).name(),
                 subtleBgCss(p, 0.30f)));
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    // Kullanıcı KDE renk şemasını / koyu-açık temayı canlı değiştirirse
    // türetilmiş renkler yeni paletten yeniden hesaplanır.
    if (e->type() == QEvent::PaletteChange) {
        applyThemedStyles();
        onActiveChanged(m_active);   // kapsül/buton stilleri de paletten türer
    }
}

void MainWindow::buildTray()
{
    m_trayMenu = new QMenu(this);
    m_actStatus = m_trayMenu->addAction(QString());
    m_actStatus->setEnabled(false);
    m_trayMenu->addSeparator();
    m_actToggle = m_trayMenu->addAction(QString());
    m_quickMenu = m_trayMenu->addMenu(QString());

    m_quickMinutes = { 15, 30, 60, 120, 240 };
    for (int mins : m_quickMinutes) {
        QAction *a = m_quickMenu->addAction(QString(), this, [this, mins]{ quickStart(mins); });
        m_quickActions << a;
    }
    m_trayMenu->addSeparator();
    m_actShow = m_trayMenu->addAction(QString());
    m_actQuit = m_trayMenu->addAction(QString(), qApp, []{ QCoreApplication::exit(0); });

    m_tray = new QSystemTrayIcon(m_iconIdle, this);
    m_tray->setContextMenu(m_trayMenu);
    m_tray->show();
    // Vanilla GNOME'da tepsi yoktur (AppIndicator eklentisi gerekir). Tepsi
    // yokken "kapat = tepsiye küçült" davranışı uygulamayı görünmez yapar;
    // closeEvent bu bilgiye göre davranır (orada yeniden de sorulur).
}

void MainWindow::wire()
{
    connect(m_toggle, &QPushButton::clicked, this, &MainWindow::onToggle);
    connect(m_actToggle, &QAction::triggered, this, &MainWindow::onToggle);
    connect(m_actShow, &QAction::triggered, this, [this]{ raiseWindow(); });

    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason r){
        if (r == QSystemTrayIcon::Trigger) {
            if (isVisible()) hide();
            else raiseWindow();
        }
    });

    auto re = [this]{ refreshEnabled(); };
    connect(m_rIndefinite, &QRadioButton::toggled, this, re);
    connect(m_rDuration,   &QRadioButton::toggled, this, re);
    connect(m_rUntil,      &QRadioButton::toggled, this, re);
    connect(m_rProcess,    &QRadioButton::toggled, this, re);
    connect(m_procRefresh, &QPushButton::clicked, this, &MainWindow::refreshProcessList);
    // Süreç listesi (tüm .desktop dosyaları + /proc, ~25 ms) yalnızca "süreç"
    // modu seçilince doldurulur (loadSettings de buradan geçer).
    connect(m_rProcess, &QRadioButton::toggled, this, [this](bool on){
        if (on) refreshProcessList();
    });
    connect(m_unit, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int){ applyDurationLimit(); });

    connect(m_auto, &AutoTrigger::startRequested, this, &MainWindow::startAuto);
    connect(m_auto, &AutoTrigger::stopRequested, this, &MainWindow::stopAuto);
    connect(m_autoRefresh, &QPushButton::clicked, this, [this]{ fillProcessCombo(m_autoCombo); });
    connect(m_autoAdd, &QPushButton::clicked, this, &MainWindow::addAutoApp);
    connect(m_autoRemove, &QPushButton::clicked, this, &MainWindow::removeAutoApp);
    connect(m_autoList, &QListWidget::currentRowChanged, this, [this](int row){
        m_autoRemove->setEnabled(row >= 0);
    });
    // Filled when the Settings tab opens, not at startup (~25 ms).
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index){
        if (index == 1) fillProcessCombo(m_autoCombo);
    });
    // "Devam et" kutusu "pilde bırak" kutusuna bağlıdır: bırakma olmadan
    // devam edilecek bir duraklama da yoktur.
    connect(m_battery, &QCheckBox::toggled, this, re);

    connect(m_langCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onLangChanged);
    connect(m_uninstallBtn, &QPushButton::clicked, this, &MainWindow::onUninstall);
    connect(m_notify, &Notifier::actionInvoked, this, &MainWindow::onNotificationAction);

    connect(m_ctl, &InhibitorController::activeChanged, this, &MainWindow::onActiveChanged);
    // Gerçek aktiflik geçişinde canlı inhibitor listesi değişmiştir; paneli
    // ancak görünürken tazele (tepsideyken D-Bus turu boşa gider).
    connect(m_ctl, &InhibitorController::activeChanged, this, [this](bool active){
        if (!active)
            m_notify->closeTag(QStringLiteral("end-warning"));   // artık geçersiz
        if (isVisible()) refreshStatus();
    });
    connect(m_ctl, &InhibitorController::remainingChanged, this, &MainWindow::onRemaining);
    connect(m_ctl, &InhibitorController::endActionPerformed, this, &MainWindow::onEndAction);
    connect(m_ctl, &InhibitorController::endActionWarning, this, &MainWindow::onEndWarning);
    connect(m_ctl, &InhibitorController::endActionCancelled, this, [this]{
        m_cancelEndBtn->setVisible(false);
        m_notify->closeTag(QStringLiteral("end-warning"));
        m_notify->notify(QStringLiteral("end-cancelled"), T("notify_end_cancelled"));
    });
    connect(m_cancelEndBtn, &QPushButton::clicked, m_ctl, &InhibitorController::cancelEndAction);
    // Yedek yol (bildirim servisi yoksa tepsi balonu): tıklamak pencereyi
    // (ve iptal butonunu) öne getirir.
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &MainWindow::raiseWindow);
    connect(m_ctl, &InhibitorController::error, this, [this](const QString &m){
        m_notify->notify(QStringLiteral("error"), m, Notifier::Urgency::Normal, 6000);
    });

    // The duration clock stops during sleep, so the end time moves.
    QDBusConnection::systemBus().connect(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"),
        this, SLOT(onPrepareForSleep(bool)));
    connect(m_batt, &BatteryMonitor::onBatteryChanged, this, &MainWindow::onBattery);
    connect(m_batt, &BatteryMonitor::percentageChanged, this, &MainWindow::onPercentage);
    connect(m_batt, &BatteryMonitor::availableChanged, this, [this](bool available){
        // UPower yoksa pil özellikleri çalışamaz; kutuları etkin bırakıp
        // sessizce hiçbir şey yapmamak yerine sebebini göster. Kapatma
        // refreshEnabled() içinde merkezîdir.
        setBatteryToolTip(available ? QString() : T("battery_unavailable"));
        refreshEnabled();
    });

    connect(m_updateBtn, &QPushButton::clicked, this, [this]{
        m_updateBtn->setEnabled(false);
        m_updateResult->setText(T("update_checking"));
        m_updates->checkNow();
    });
    connect(m_updates, &UpdateCheck::finished, this, &MainWindow::onUpdateResult);
    connect(m_updates, &UpdateCheck::noRelease, this, [this]{
        m_updateBtn->setEnabled(true);
        m_updateResult->setText(T("update_no_release").toHtmlEscaped());
    });
    connect(m_updates, &UpdateCheck::failed, this, [this](const QString &e){
        m_updateBtn->setEnabled(true);
        // Etiket zengin metindir: hem çeviri hem ağdan gelen hata kaçışlanır.
        m_updateResult->setText(T("update_failed").toHtmlEscaped().arg(e.toHtmlEscaped()));
    });
    connect(m_updateOnStart, &QCheckBox::toggled, this, [this](bool on){
        m_config.updateCheck = on ? QStringLiteral("auto") : QStringLiteral("off");
        saveConfig();
    });
}

// ---------------------------------------------------------------------------

QString MainWindow::quickLabel(int minutes) const
{
    if (minutes % 60 == 0)
        return QString("%1 %2").arg(minutes / 60).arg(T("unit_hour"));
    return QString("%1 %2").arg(minutes).arg(T("unit_minute"));
}

void MainWindow::retranslateUi()
{
    setWindowTitle(T("app_title"));
    // Bu iki etiket kasıtlı olarak zengin metin: içerik uygulamanın kendi
    // çeviri dosyasından gelir, dışarıdan değil.
    m_title->setTextFormat(Qt::RichText);
    // Translations are escaped into rich text anyway (defence in depth).
    m_title->setText(QString("<b style='font-size:16pt'>%1</b>")
                         .arg(T("app_title").toHtmlEscaped()));

    m_tabs->setTabText(0, T("tab_control"));
    m_tabs->setTabText(1, T("tab_settings"));
    m_tabs->setTabText(2, T("tab_system"));
    m_tabs->setTabText(3, T("tab_about"));
    m_aboutText->setText(T("about_desc"));
    m_aboutVersion->setText(T("about_version").arg(QStringLiteral(UYKUSUZ_VERSION)));
    m_updateGroup->setTitle(T("update_group"));
    m_updateOnStart->setText(T("update_on_start"));
    m_updateBtn->setText(T("update_check_btn"));

    m_modeBox->setTitle(T("mode_group"));
    m_rIndefinite->setText(T("mode_indefinite"));
    m_rDuration->setText(T("mode_duration"));
    m_rUntil->setText(T("mode_until"));
    m_rProcess->setText(T("mode_process"));
    m_procRefresh->setToolTip(T("process_refresh"));

    const int unitIdx = m_unit->currentIndex();
    m_unit->setItemText(0, T("unit_hour"));
    m_unit->setItemText(1, T("unit_minute"));
    if (unitIdx >= 0) m_unit->setCurrentIndex(unitIdx);

    m_screen->setText(T("screen_check"));
    m_battery->setText(T("battery_check"));
    m_battThLabel->setText(T("battery_threshold"));
    m_battResume->setText(T("battery_resume_check"));
    if (!m_battery->toolTip().isEmpty())
        setBatteryToolTip(T("battery_unavailable"));
    m_autoLabel->setText(T("auto_apps_label"));
    m_autoList->setAccessibleName(T("auto_apps_label"));
    m_autoCombo->setAccessibleName(T("auto_apps_pick"));
    m_autoCombo->setToolTip(T("auto_apps_pick"));
    m_autoRefresh->setAccessibleName(T("process_refresh"));
    m_autoRefresh->setToolTip(T("process_refresh"));
    m_autoAdd->setText(T("auto_apps_add"));
    m_autoRemove->setText(T("auto_apps_remove"));
    m_endWarnLabel->setText(T("end_warn_label"));
    // While the end warning is shown the button keeps its warning-state text.
    m_cancelEndBtn->setText(m_cancelEndBtn->isHidden()
        ? T("btn_cancel_end")
        : T("btn_cancel_end_timed").arg(T(endActionKey(m_ctl->endAction()))));

    m_endBox->setTitle(T("end_group"));
    const int endIdx = m_endAction->currentIndex();
    m_endAction->setItemText(0, T("end_release"));
    m_endAction->setItemText(1, T("end_suspend"));
    m_endAction->setItemText(2, T("end_hibernate"));
    m_endAction->setItemText(3, T("end_poweroff"));
    if (endIdx >= 0) m_endAction->setCurrentIndex(endIdx);

    m_autostart->setText(T("autostart_check"));
    m_langLabel->setText(T("lang_label"));
    m_uninstallBtn->setText(T("uninstall_btn"));
    m_hint->setText(QSystemTrayIcon::isSystemTrayAvailable() ? T("hint") : T("hint_notray"));

    m_sysBox->setTitle(T("sys_group"));
    m_refreshBtn->setText(T("btn_refresh"));

    // tray
    m_actShow->setText(T("tray_show"));
    m_actQuit->setText(T("tray_quit"));
    m_quickMenu->setTitle(T("tray_quick"));
    for (int i = 0; i < m_quickActions.size(); ++i)
        m_quickActions[i]->setText(quickLabel(m_quickMinutes[i]));

    // dinamik metinler
    onActiveChanged(m_active);
    onRemaining(m_lastSecs, m_lastTimed);
}

void MainWindow::setBatteryToolTip(const QString &tip)
{
    m_battery->setToolTip(tip);
    m_battThreshold->setToolTip(tip);
    m_battResume->setToolTip(tip);
}

void MainWindow::onLangChanged(int index)
{
    if (index < 0) return;
    const QString code = m_langCombo->itemData(index).toString();
    Translator::instance().setLanguage(code);
    // Yalnızca kullanıcı AÇIKÇA seçtiğinde kaydedilir; hiç seçmeyen kullanıcı
    // her açılışta sistem dilini izler.
    m_config.lang = Translator::instance().code();
    retranslateUi();
    saveConfig();
}

void MainWindow::saveConfig()
{
    if (SettingsStore::saveConfig(m_config))
        return;
    m_notify->notify(QStringLiteral("config"),
                     T("notify_settings_not_saved")
                         .arg(PathRegistry::path(PathRegistry::Kind::ConfigFile)),
                     Notifier::Urgency::Normal, 8000);
}

// ---------------------------------------------------------------------------

void MainWindow::refreshEnabled()
{
    // Bekleyen devam (pil duraklaması) da mantıken süren bir oturumdur:
    // seçimler değiştirilemez, ana buton onu iptal eder.
    const bool busy = m_active || paused();
    const bool timed = m_rDuration->isChecked() || m_rUntil->isChecked();
    m_spinAmount->setEnabled(m_rDuration->isChecked() && !busy);
    m_unit->setEnabled(m_rDuration->isChecked() && !busy);
    m_until->setEnabled(m_rUntil->isChecked() && !busy);
    m_procCombo->setEnabled(m_rProcess->isChecked() && !busy);
    m_procRefresh->setEnabled(m_rProcess->isChecked() && !busy);
    m_endBox->setEnabled(timed && !busy);
    m_rIndefinite->setEnabled(!busy);
    m_rDuration->setEnabled(!busy);
    m_rUntil->setEnabled(!busy);
    m_rProcess->setEnabled(!busy);
    m_screen->setEnabled(!busy);
    // Uyarı süresi oturum BAŞINDA okunur; oturum sürerken değiştirmek hiçbir
    // şey yapmazdı — o yüzden kilitli.
    m_endWarn->setEnabled(!busy);
    // UPower yoksa pil kutuları HER durumda kapalı kalır. "Devam et" ayrıca
    // "pilde bırak"a bağlıdır: bırakma kapalıyken pilde yalnızca uyarı
    // verilir, devam edilecek bir duraklama hiç olmaz.
    const bool battOk = m_batt && m_batt->available();
    m_battery->setEnabled(!busy && battOk);
    m_battThreshold->setEnabled(!busy && battOk);
    m_battResume->setEnabled(!busy && battOk && m_battery->isChecked());
}

qint64 MainWindow::computeDuration() const
{
    if (m_rIndefinite->isChecked() || m_rProcess->isChecked())
        return 0;
    if (m_rDuration->isChecked()) {
        const int f = (m_unit->currentIndex() == 0) ? 3600 : 60;  // 0=saat
        return static_cast<qint64>(m_spinAmount->value()) * f;
    }
    return TimeParse::secsUntil(QDateTime::currentDateTime(), m_until->time());
}

InhibitorController::EndAction MainWindow::selectedEndAction() const
{
    switch (m_endAction->currentIndex()) {
    case 1:  return InhibitorController::EndAction::Suspend;
    case 2:  return InhibitorController::EndAction::Hibernate;
    case 3:  return InhibitorController::EndAction::PowerOff;
    default: return InhibitorController::EndAction::Release;
    }
}

void MainWindow::onToggle()
{
    if (m_ctl->isActive()) {
        m_ctl->stop();
        m_auto->suppress();
        return;
    }
    if (paused()) {
        // Ana buton "Durdur" gösteriyor: bekleyen devamı iptal eder.
        clearPendingResume(true);
        m_auto->suppress();
        return;
    }
    startFromUi();
}

void MainWindow::startFromUi()
{
    saveSettings();
    clearPendingResume(false);     // yeni oturum eskisinin devamını geçersiz kılar
    m_guard->resetEpisode();       // yeni oturum: pil kilidini sıfırla
    if (m_rProcess->isChecked()) {
        const QString name = m_procCombo->currentText().trimmed();
        if (name.isEmpty()) {
            m_notify->notify(QStringLiteral("process"), T("process_empty"));
            return;
        }
        if (!ProcUtil::nameRunning(name)) {
            m_notify->notify(QStringLiteral("process"), T("process_not_running").arg(name));
            return;
        }
        m_ctl->setWatch(InhibitorController::WatchMode::Name, 0, name);
        m_ctl->start(m_screen->isChecked(), 0, InhibitorController::EndAction::Release);
    } else {
        m_ctl->setWatch(InhibitorController::WatchMode::None, 0, QString());
        m_ctl->setEndWarning(qint64(m_endWarn->value()) * 60);
        // "Süre" geçen zamandır (saat değişiminden etkilenmez);
        // "saate kadar" ise duvar saatinin kendisidir.
        const auto clock = m_rUntil->isChecked()
            ? InhibitorController::Clock::Wall
            : InhibitorController::Clock::Monotonic;
        m_ctl->start(m_screen->isChecked(), computeDuration(),
                     selectedEndAction(), clock);
    }
    if (!m_ctl->isActive())
        return;
    m_auto->disown();              // before the battery check, which may suppress
    // Makine ZATEN pildeyse sinyal hiç gelmez; mevcut durumu şimdi uygula.
    maybeReleaseForBattery();
}

void MainWindow::clearPendingResume(bool announce)
{
    if (!m_guard->cancelPending())
        return;
    if (announce)
        m_notify->notify(QStringLiteral("battery"), T("notify_resume_cancelled"));
    onActiveChanged(m_active);   // "Bekliyor" görünümünden çık
    onRemaining(m_lastSecs, m_lastTimed);
}

void MainWindow::quickStart(int minutes)
{
    clearPendingResume(false);
    m_guard->resetEpisode();
    m_ctl->setWatch(InhibitorController::WatchMode::None, 0, QString());
    m_ctl->start(m_screen->isChecked(),
                 static_cast<qint64>(minutes) * 60,
                 InhibitorController::EndAction::Release);
    if (!m_ctl->isActive())
        return;
    m_auto->disown();
    maybeReleaseForBattery();   // başlangıçta zaten pilde olabiliriz
}

void MainWindow::onActiveChanged(bool active)
{
    m_active = active;
    const bool held = active || paused();   // bekleyen devam da "durdurulabilir"
    m_auto->setBusy(held);
    m_toggle->setText(held ? T("btn_stop") : T("btn_start"));
    if (m_actToggle) m_actToggle->setText(held ? T("btn_stop") : T("btn_start"));
    if (m_actStatus)
        m_actStatus->setText(active ? T("tray_status_active")
                             : paused() ? T("tray_status_paused")
                                        : T("tray_status_passive"));
    m_pill->setText(active ? T("status_active")
                    : paused() ? T("status_paused") : T("status_passive"));

    // Renkler paletten türetilir. Sabit hex değerleri koyu/açık tema ve KDE
    // renk şeması değişimlerine duyarsızdı; kullanıcının seçtiği vurgu rengi
    // yerine gömülü bir yeşil/kırmızı gösteriyordu.
    const QString pillOn  = "background:palette(highlight); color:palette(highlighted-text);"
                            " border-radius:12px; padding:2px 10px; font-weight:600;";
    // Pasif kapsül: zemin, pencere renginin %15 koyulaştırılmış/açıklaştırılmış
    // hâli; metin TAM windowText. bright-text KULLANILMAZ — açık temalarda
    // beyazdır ve gri zeminde okunmaz (bu satırın önceki hâlinin hatası).
    const QPalette pal = palette();
    const QString pillOff = QStringLiteral(
        "background:%1; color:%2; border-radius:12px; padding:2px 10px;")
        .arg(subtleBgCss(pal, 0.15f), pal.color(QPalette::WindowText).name());
    // Bekleyen devam: vurgu renginin çerçevesi — ne aktif ne düz pasif.
    const QString pillPaused = QStringLiteral(
        "background:%1; color:%2; border:1px solid palette(highlight);"
        " border-radius:12px; padding:2px 10px;")
        .arg(subtleBgCss(pal, 0.15f), pal.color(QPalette::WindowText).name());
    m_pill->setStyleSheet(active ? pillOn : paused() ? pillPaused : pillOff);

    const QString btnOn  = QStringLiteral(
        "QPushButton{background:%1;color:%2;border:1px solid %3;"
        "border-radius:8px;font-weight:600;}")
        .arg(subtleBgCss(pal, 0.12f),
             pal.color(QPalette::WindowText).name(),
             subtleBgCss(pal, 0.35f));
    const QString btnOff = "QPushButton{background:palette(highlight);color:palette(highlighted-text);"
                           "border:none;border-radius:8px;font-weight:600;}";
    m_toggle->setStyleSheet(held ? btnOn : btnOff);

    if (m_tray) m_tray->setIcon(active ? m_iconActive : m_iconIdle);
    setWindowIcon(active ? m_iconActive : m_iconIdle);
    m_logo->setPixmap((active ? m_iconActive : m_iconIdle).pixmap(28, 28));
    if (!active && m_cancelEndBtn)
        m_cancelEndBtn->setVisible(false);

    refreshEnabled();
    // Durum paneli burada YENİDEN OKUNMAZ: retranslateUi bu fonksiyonu dil
    // değişiminde de çağırıyor ve her çağrıda D-Bus'a çıkmak gereksiz.
    // Gerçek aktiflik geçişleri activeChanged sinyalinden ayrıca tazelenir.
    renderStatus();
}

void MainWindow::onRemaining(qint64 secs, bool timed)
{
    m_lastSecs = secs;
    m_lastTimed = timed;

    QString text, tip;
    if (paused()) {
        text = T("count_paused");
        tip = T("tray_tip_paused");
    } else if (!m_active) {
        text = T("count_dash");
        tip = T("tray_tip_passive");
    } else if (!timed) {
        text = T("count_indef");
        tip = T("tray_tip_indef");
    } else {
        const qint64 h = secs / 3600, m = (secs % 3600) / 60, s = secs % 60;
        const QString clock = QString("%1:%2:%3")
            .arg(h, 2, 10, QChar('0')).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
        text = clock + T("count_left_suffix");
        // The end time, not the countdown: a hidden window gets no ticks.
        // shortcut: a system clock change during a --for style session shows
        // here only once the window is opened; listen for it if that matters.
        const QDateTime end = m_ctl->endTime();
        const bool today = end.date() == QDate::currentDate();
        tip = T("tray_tip_until").arg(end.toString(
            today ? QStringLiteral("HH:mm") : QStringLiteral("yyyy-MM-dd HH:mm")));
    }
    m_countdown->setText(text);
    if (m_tray && m_tray->toolTip() != tip) m_tray->setToolTip(tip);
}

void MainWindow::onPrepareForSleep(bool start)
{
    if (!start)
        onRemaining(m_ctl->remainingSecs(), m_ctl->isTimed());
}

void MainWindow::onEndAction(InhibitorController::EndAction a, bool ok)
{
    // The call that ended the session also ran the action, so no automatic
    // check could start a new session in between and block the sleep.
    m_auto->suppress();
    m_notify->closeTag(QStringLiteral("end-warning"));
    if (ok) return;
    QString key = "notify_end_suspend_fail";
    if (a == InhibitorController::EndAction::Hibernate) key = "notify_end_hibernate_fail";
    else if (a == InhibitorController::EndAction::PowerOff) key = "notify_end_poweroff_fail";
    m_notify->notify(QStringLiteral("end-failed"), T(key), Notifier::Urgency::Critical, 8000);
}

void MainWindow::onEndWarning(InhibitorController::EndAction a, qint64 secsLeft)
{
    const QString actKey = endActionKey(a);

    m_cancelEndBtn->setVisible(true);
    m_cancelEndBtn->setText(T("btn_cancel_end_timed").arg(T(actKey)));
    // Kritik + İptal eylemi: tepsi olmayan masaüstünde de görünür ve iptal
    // doğrudan bildirimden yapılır. Süre sonuna kadar ekranda kalır.
    const int timeoutMs = static_cast<int>(std::min<qint64>(secsLeft, 3600) * 1000);
    m_notify->notify(QStringLiteral("end-warning"),
                     T("notify_end_warning_in").arg(T(actKey), TimeParse::approxLeft(secsLeft)),
                     Notifier::Urgency::Critical, timeoutMs,
                     { { QStringLiteral("cancel"), T("notify_action_cancel") },
                       { QStringLiteral("default"), T("tray_show") } });
}

void MainWindow::onNotificationAction(const QString &tag, const QString &action)
{
    if (tag == QLatin1String("end-warning") && action == QLatin1String("cancel")) {
        m_ctl->cancelEndAction();
        return;
    }
    if (action == QLatin1String("default"))
        raiseWindow();
}

void MainWindow::onUpdateResult(bool newer, const QString &tag, const QString &url)
{
    m_updateBtn->setEnabled(true);
    if (!newer) {
        m_updateResult->setText(T("update_none").toHtmlEscaped());
        return;
    }
    // The label is rich text. tag comes from the network; it and the
    // translation are both escaped. url sanitizeReleaseUrl'dan geçti; yine de HTML
    // bağlamına kaçışlanarak yazılır — doğrulama ve kaçışlama birbirinin
    // yedeğidir.
    const QString link = QStringLiteral("<a href='%1'>%2</a>")
                             .arg(url.toHtmlEscaped(), tag.toHtmlEscaped());
    m_updateResult->setText(T("update_available").toHtmlEscaped().arg(link));
    m_notify->notify(QStringLiteral("update"), T("update_available_notify").arg(tag),
                     Notifier::Urgency::Normal, 8000,
                     { { QStringLiteral("default"), T("tray_show") } });
}

void MainWindow::onBattery(bool onBattery)
{
    m_guard->powerChanged(onBattery);   // AC: süzgeçten sonra devam; pil: süzgeç iptal
    if (onBattery)
        maybeReleaseForBattery();
}

void MainWindow::onPercentage(double)
{
    maybeReleaseForBattery();
}

void MainWindow::maybeReleaseForBattery()
{
    // Pil kutuları oturum sürerken kilitlidir; politika her seferinde
    // arayüzden okunur. "Devam et" ancak "pilde bırak" ile anlamlıdır.
    BatteryGuard::Policy policy;
    policy.release = m_battery->isChecked();
    policy.thresholdPct = m_battThreshold->value();
    policy.resume = policy.release && m_battResume->isChecked();

    const double pct = m_batt->percentage();
    const BatteryGuard::Verdict v = m_guard->evaluate(m_batt->onBattery(), pct, policy);
    if (v == BatteryGuard::Verdict::None)
        return;
    if (v == BatteryGuard::Verdict::Warned) {
        m_notify->notify(QStringLiteral("battery"), T("notify_battery_warn"));
        return;
    }
    // Released/Paused: stop() → activeChanged(false) → arayüz, bekleyen devam
    // varsa "Bekliyor" durumuna geçti.
    if (v == BatteryGuard::Verdict::Released)
        m_auto->suppress();
    const int th = policy.thresholdPct;
    const QString msg = (th <= 0)
        ? T("notify_battery_released")
        : T("notify_battery_released_th").arg(th).arg(qRound(pct));
    m_notify->notify(QStringLiteral("battery"),
                     v == BatteryGuard::Verdict::Paused
                         ? msg + " " + T("notify_battery_will_resume") : msg);
}

void MainWindow::onResumeFinished(BatteryGuard::ResumeResult result)
{
    // Devam denendi: sonuç ne olursa olsun "Bekliyor" görünümünden çıkılır.
    onActiveChanged(m_active);
    onRemaining(m_lastSecs, m_lastTimed);
    switch (result) {
    case BatteryGuard::ResumeResult::Resumed:
        m_notify->notify(QStringLiteral("battery"), T("notify_battery_resumed"));
        maybeReleaseForBattery();   // AC yine gitmiş olabilir
        break;
    case BatteryGuard::ResumeResult::Expired:
        m_notify->notify(QStringLiteral("battery"), T("notify_battery_expired"));
        break;
    case BatteryGuard::ResumeResult::TargetGone:
        m_notify->notify(QStringLiteral("battery"),
                         T("process_not_running").arg(m_ctl->watchName()));
        break;
    case BatteryGuard::ResumeResult::Failed:
        break;   // controller error() sinyaliyle zaten bildirdi
    }
}

void MainWindow::refreshProcessList()
{
    fillProcessCombo(m_procCombo);
}

void MainWindow::startAuto(const QString &app)
{
    m_guard->resetEpisode();
    m_ctl->setWatch(InhibitorController::WatchMode::None, 0, QString());
    m_ctl->start(m_screen->isChecked(), 0, InhibitorController::EndAction::Release);
    if (!m_ctl->isActive()) {
        m_auto->suppress();         // reported once by error(), not every check
        return;
    }
    maybeReleaseForBattery();       // may stop it right away and say so
    if (m_ctl->isActive())
        m_notify->notify(QStringLiteral("auto"), T("notify_auto_started").arg(app));
}

void MainWindow::stopAuto()
{
    // Nothing held: a failed resume or a refused start already ended it.
    if (!m_ctl->isActive() && !paused())
        return;
    if (m_ctl->isActive())
        m_ctl->stop();
    else
        clearPendingResume(false);
    m_notify->notify(QStringLiteral("auto"), T("notify_auto_stopped"));
}

void MainWindow::addAutoApp()
{
    const QString name = m_autoCombo->currentText().trimmed();
    if (name.isEmpty()) {
        m_notify->notify(QStringLiteral("auto-list"), T("process_empty"));
        return;
    }
    if (name.contains(QLatin1Char(','))) {      // the separator in config.toml
        m_notify->notify(QStringLiteral("auto-list"), T("auto_apps_comma"));
        return;
    }
    const qsizetype known = m_config.autoApps.indexOf(name);
    if (known >= 0) {
        m_autoList->setCurrentRow(static_cast<int>(known));   // already listed: show it
        return;
    }
    m_config.autoApps.append(name);
    m_autoList->addItem(name);
    applyAutoApps();
}

void MainWindow::removeAutoApp()
{
    const int row = m_autoList->currentRow();
    if (row < 0)
        return;
    m_config.autoApps.removeAt(row);
    delete m_autoList->takeItem(row);
    applyAutoApps();
}

void MainWindow::applyAutoApps()
{
    saveConfig();
    m_auto->setApps(m_config.autoApps);
}

QString MainWindow::handleIpc(const QString &cmd)
{
    if (cmd == "STATUS") {
        // Makine biçimi sabittir (status --json bunu ayrıştırır):
        //   "ACTIVE <kalan_sn|-1>"  |  "PAUSED <kalan_sn|-1>"  |  "IDLE"
        if (m_ctl->isActive())
            return QStringLiteral("ACTIVE %1").arg(m_ctl->remainingSecs());
        if (paused())
            return QStringLiteral("PAUSED %1").arg(m_guard->pausedRemainingSecs());
        return QStringLiteral("IDLE");
    }
    if (cmd == "SHOW") {
        raiseWindow();
    } else if (cmd == "TOGGLE") {
        onToggle();
    } else if (cmd == "STOP") {
        if (m_ctl->isActive()) m_ctl->stop();
        else clearPendingResume(true);
        m_auto->suppress();
    } else if (cmd == "START") {
        // Bekleyen devam varken START "yeni oturum" demektir (onToggle
        // burada devamı İPTAL ederdi).
        if (!m_ctl->isActive()) startFromUi();
    } else if (cmd == "QUIT") {
        // Queued: the OK reply is written before the event loop ends; the
        // socket file goes away with the server (`uykusuz uninstall` waits).
        // exit(), not quit(): Qt 6 quit() closes the window first, and
        // closeEvent would ask or show the tray notice.
        QTimer::singleShot(0, qApp, []{ QCoreApplication::exit(0); });
    }
    return QStringLiteral("OK");
}

// ---------------------------------------------------------------------------

void MainWindow::refreshStatus()
{
    // Bloklamadan: logind yavaşsa arayüz donmaz. Üst üste gelen istekler
    // tek okumaya indirgenir (ör. showEvent + activeChanged aynı anda).
    // Okuma sürerken gelen istek atılmaz, sonuç gelince bir kez daha okunur:
    // aksi hâlde başlat/durdur anındaki değişiklik panelde görünmezdi.
    if (m_statusPending) {
        m_statusAgain = true;
        return;
    }
    m_statusPending = true;
    StatusReader::readAsync(this, [this](const SystemStatus &s) {
        m_statusPending = false;
        m_lastStatus = s;
        m_statusLoaded = true;
        renderStatus();
        if (std::exchange(m_statusAgain, false))
            refreshStatus();
    });
}

void MainWindow::renderStatus()
{
    if (!m_stInhib) return;
    // Neutral placeholder until the first reply: the default status has
    // ok=false and would wrongly read as "logind unavailable".
    if (!m_statusLoaded) {
        m_stInhib->setText(QStringLiteral("—"));
        return;
    }
    if (!m_lastStatus.ok) {
        m_stInhib->setText(T("sys_logind_unavailable"));
        return;
    }
    if (m_lastStatus.inhibitors.isEmpty()) {
        m_stInhib->setText(T("sys_none"));
        return;
    }
    QStringList lines;
    for (const Inhibitor &i : m_lastStatus.inhibitors)
        lines << QStringLiteral("• ") + i.displayLine();
    m_stInhib->setText(lines.join(QLatin1Char('\n')));
}

void MainWindow::applyDurationLimit()
{
    // 0 = saat, 1 = dakika
    const qint64 perUnit = (m_unit->currentIndex() == 0) ? 3600 : 60;
    const int maxValue = static_cast<int>(TimeParse::kMaxDurationSecs / perUnit);
    m_spinAmount->setRange(1, maxValue);
}

void MainWindow::loadSettings()
{
    QList<SettingsStore::Issue> issues;
    m_config = SettingsStore::loadConfig(&issues);
    // A config.toml the user broke is otherwise invisible in the GUI (main
    // already wrote every issue to stderr).
    for (const SettingsStore::Issue &i : issues)
        if (i.kind == SettingsStore::Issue::Kind::Parse)
            m_notify->notify(QStringLiteral("config"), SettingsStore::describe(i),
                             Notifier::Urgency::Normal, 8000);
    m_autoList->addItems(m_config.autoApps);
    const AppSettings a = SettingsStore::loadState(nullptr);
    if (a.mode == 1) m_rDuration->setChecked(true);
    else if (a.mode == 2) m_rUntil->setChecked(true);
    else if (a.mode == 3) m_rProcess->setChecked(true);
    else m_rIndefinite->setChecked(true);

    m_unit->setCurrentIndex(a.unitIndex);
    applyDurationLimit();            // sınır birime bağlı; değerden ÖNCE kurulmalı
    m_spinAmount->setValue(a.amount);

    if (!a.until.isEmpty()) {
        const QTime qt = QTime::fromString(a.until, "HH:mm");
        if (qt.isValid()) m_until->setTime(qt);
    }
    if (!a.procName.isEmpty()) m_procCombo->setEditText(a.procName);
    m_screen->setChecked(a.screen);
    m_battery->setChecked(a.battery);
    m_battThreshold->setValue(a.battThreshold);
    m_battResume->setChecked(a.battResume);
    m_endWarn->setValue(a.endWarnMin);
    m_updateOnStart->blockSignals(true);
    m_updateOnStart->setChecked(m_config.updateCheck == QLatin1String("auto"));
    m_updateOnStart->blockSignals(false);
    // Açılış denetimi: yalnızca kullanıcı AÇTIYSA ve GUI başladıktan biraz
    // sonra — açılışı ağ gecikmesine rehin etmemek için. (Ayarlar burada bir
    // kez okunur; eskiden wire() yalnız bu anahtar için ikinci kez okuyordu.)
    if (m_config.updateCheck == QLatin1String("auto"))
        QTimer::singleShot(3000, m_updates, &UpdateCheck::checkNow);
    m_endAction->setCurrentIndex(a.endActionIndex);

    // dil combo'yu geçerli dile ayarla (sinyal tetiklemeden)
    const QString code = Translator::instance().code();
    const int li = m_langCombo->findData(code);
    if (li >= 0) {
        m_langCombo->blockSignals(true);
        m_langCombo->setCurrentIndex(li);
        m_langCombo->blockSignals(false);
    }
}

void MainWindow::saveSettings()
{
    if (m_uninstalled)
        return;
    AppSettings a;
    if (m_rDuration->isChecked()) a.mode = 1;
    else if (m_rUntil->isChecked()) a.mode = 2;
    else if (m_rProcess->isChecked()) a.mode = 3;
    a.amount         = m_spinAmount->value();
    a.unitIndex      = m_unit->currentIndex();
    a.until          = m_until->time().toString("HH:mm");
    a.procName       = m_procCombo->currentText().trimmed();
    a.screen         = m_screen->isChecked();
    a.battery        = m_battery->isChecked();
    a.battThreshold  = m_battThreshold->value();
    a.battResume     = m_battResume->isChecked();
    a.endWarnMin     = m_endWarn->value();
    a.endActionIndex = m_endAction->currentIndex();
    SettingsStore::saveState(a);
}

void MainWindow::setAutostart(bool on)
{
    // The installed binary, not the running file: a dev build or an AppImage
    // in ~/Downloads may be gone at the next login; `uykusuz install` puts
    // the program here.
    const QString binary = PathRegistry::path(PathRegistry::Kind::Binary);
    // Not installed yet: an entry pointing at a missing program would fail
    // silently at every login.
    const bool installed = !on || QFileInfo::exists(binary);
    const bool ok = installed && Autostart::setEnabled(Autostart::defaultPath(), on, binary);
    if (ok)
        return;
    // Eskiden sessizce return ediliyordu: kutu işaretli kalır, dosya yazılmaz.
    m_notify->notify(QStringLiteral("autostart"),
                     installed ? T("notify_autostart_failed")
                               : T("notify_autostart_not_installed").arg(SelfPath::get()));
    m_autostart->blockSignals(true);
    m_autostart->setChecked(Autostart::isEnabled(Autostart::defaultPath()));
    m_autostart->blockSignals(false);
}

void MainWindow::onUninstall()
{
    QMessageBox box(QMessageBox::Warning, T("uninstall_title"), T("uninstall_confirm"),
                    QMessageBox::NoButton, this);
    box.setTextFormat(Qt::PlainText);
    auto *deleteData = new QCheckBox(T("uninstall_delete_data"));
    deleteData->setChecked(true);              // the data question defaults to yes
    box.setCheckBox(deleteData);
    QPushButton *uninstall = box.addButton(T("uninstall_ok_btn"), QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(T("btn_cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.exec();
    if (box.clickedButton() != uninstall)
        return;

    // Called directly, not over IPC: this process is the running instance.
    m_uninstalled = true;
    Uninstaller::Options o;
    o.removeData = deleteData->isChecked();
    o.fromRunningGui = true;
    const Uninstaller::Report r = Uninstaller::run(o);
    if (r.ok()) {
        QMessageBox done(QMessageBox::Information, T("uninstall_title"),
                         T("uninstall_gui_done"), QMessageBox::Ok, this);
        done.setTextFormat(Qt::PlainText);
        done.exec();
    } else {
        QStringList lines;
        for (const Uninstaller::Leftover &l : r.leftovers)
            lines << Uninstaller::describe(l);
        QMessageBox left(QMessageBox::Warning, T("uninstall_title"),
                         T("uninstall_gui_leftovers").arg(lines.join(QLatin1Char('\n'))),
                         QMessageBox::Ok, this);
        left.setTextFormat(Qt::PlainText);
        left.exec();
    }
    QCoreApplication::exit(0);   // not quit(): see handleIpc
}

void MainWindow::raiseWindow()
{
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    // Geri sayım etiketi yeniden görünür oldu: 1 Hz güncellemeyi aç.
    m_ctl->setUiTicksEnabled(true);
    refreshStatus();
}

void MainWindow::hideEvent(QHideEvent *event)
{
    QMainWindow::hideEvent(event);
    // Pencere tepsiye küçüldüğünde geri sayımı kimse görmüyor; saniyede bir
    // uyanmanın tek etkisi pil tüketmek. Bitiş anı bundan etkilenmez.
    m_ctl->setUiTicksEnabled(false);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Tepsi her seferinde YENİDEN sorulur: oturum sırasında panel/eklenti
    // gelip gidebilir.
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        if (!m_closeHinted) {
            m_notify->notify(QStringLiteral("close"), T("notify_close_msg"),
                             Notifier::Urgency::Low, 3000);
            m_closeHinted = true;
        }
        hide();
        event->ignore();
        return;
    }

    // Tepsi yok: gizlenen pencereye bir daha ulaşılamaz. Boştaysak düpedüz
    // çık; oturum varsa kullanıcı uyanık tutmanın biteceğini bilerek seçsin.
    if (!m_active && !paused()) {
        event->accept();
        qApp->quit();
        return;
    }
    QMessageBox box(QMessageBox::Warning, T("notray_title"), T("notray_msg"),
                    QMessageBox::NoButton, this);
    box.setTextFormat(Qt::PlainText);
    QPushButton *minBtn  = box.addButton(T("btn_minimize"), QMessageBox::AcceptRole);
    QPushButton *quitBtn = box.addButton(T("btn_stop_quit"), QMessageBox::DestructiveRole);
    box.addButton(T("btn_cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(minBtn);
    box.exec();
    event->ignore();
    if (box.clickedButton() == minBtn) {
        showMinimized();
    } else if (box.clickedButton() == quitBtn) {
        qApp->quit();   // ~InhibitorController engeli bırakır
    }
}

void MainWindow::startHidden()
{
    if (QSystemTrayIcon::isSystemTrayAvailable())
        return;
    // Oturum açılışında tepsi (StatusNotifierWatcher) bizden birkaç saniye
    // sonra hazır olabilir: 10 sn boyunca saniyede bir yokla, hâlâ yoksa
    // pencereyi aç — görünmez bir uygulama bırakmaktan iyidir. (Küçültülmüş
    // istenir; Wayland ve bazı pencere yöneticileri ilk açılışta küçültmeyi
    // uygulamaz, o zaman normal açılır.)
    auto *poll = new QTimer(this);
    poll->setInterval(1000);
    auto tries = std::make_shared<int>(0);
    connect(poll, &QTimer::timeout, this, [this, poll, tries]{
        if (QSystemTrayIcon::isSystemTrayAvailable()) {
            poll->deleteLater();
            retranslateUi();   // ipucu metni tepsili hâline döner
            return;
        }
        if (++*tries >= 10) {
            poll->deleteLater();
            showMinimized();
        }
    });
    poll->start();
}
