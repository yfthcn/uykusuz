// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMainWindow>
#include "BatteryGuard.h"
#include "SettingsStore.h"
#include "InhibitorController.h"
#include "StatusReader.h"

class QRadioButton;
class QSpinBox;
class QComboBox;
class QCheckBox;
class QTimeEdit;
class QLabel;
class QPushButton;
class QGroupBox;
class QSystemTrayIcon;
class QMenu;
class QAction;
class QVBoxLayout;
class QTabWidget;
class QListWidget;
class AutoTrigger;
class BatteryMonitor;
class UpdateCheck;
class Notifier;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    void raiseWindow();   // tek-örnek: mevcut pencereyi öne getir
    // "--hidden" (otomatik başlatma). Tepsi yoksa ya da oturum açılışında
    // henüz hazır değilse pencere bir süre sonra küçültülmüş olarak açılır:
    // aksi hâlde uygulama hiçbir yerden erişilemez hâlde çalışırdı.
    void startHidden();
    // CLI'den gelen komutları işler; yanıt satırı döndürür (STATUS sorgusu
    // için "ACTIVE <kalan_sn|-1>", "PAUSED <kalan_sn|-1>" ya da "IDLE";
    // diğerlerinde "OK"). QUIT ends the app cleanly (used by `uykusuz uninstall`).
    QString handleIpc(const QString &cmd);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;   // PaletteChange: renkleri yeniden türet

private slots:
    void onPrepareForSleep(bool start);   // logind signal

private:
    void buildUi();
    void buildStatusPanel(QVBoxLayout *root);
    void buildTray();
    void wire();
    void retranslateUi();           // tüm metinleri geçerli dile göre yeniden yaz
    void renderStatus();            // önbellekteki durumu geçerli dilde bas
    void refreshEnabled();
    void refreshStatus();
    void loadSettings();
    void saveSettings();
    void saveConfig();              // config.toml; reports a refused write
    void setAutostart(bool on);
    void onUninstall();             // Settings → Uninstall…: same core as the CLI
    void applyDurationLimit();   // birim değişince süre kutusunun üst sınırı

    QString quickLabel(int minutes) const;
    qint64 computeDuration() const;
    InhibitorController::EndAction selectedEndAction() const;

    void onToggle();
    void startFromUi();           // arayüzdeki seçimlerle yeni oturum
    // Pil duraklaması: oturum durdu ama prize takılınca devam edecek.
    bool paused() const { return m_guard->paused(); }
    void clearPendingResume(bool announce);
    void onNotificationAction(const QString &tag, const QString &action);
    void quickStart(int minutes);
    void onActiveChanged(bool active);
    void onRemaining(qint64 secs, bool timed);
    void onEndAction(InhibitorController::EndAction a, bool ok);
    void onBattery(bool onBattery);
    void onPercentage(double percent);
    void onEndWarning(InhibitorController::EndAction a, qint64 secsLeft);
    void onResumeFinished(BatteryGuard::ResumeResult result);
    void onLangChanged(int index);
    void buildAboutTab();
    void applyThemedStyles();   // paletten SOMUT renk türetir (bkz. impl. notu)
    void onUpdateResult(bool newer, const QString &tag, const QString &url);
    void refreshProcessList();
    void setBatteryToolTip(const QString &tip);
    // Automatic session while a listed app runs (rules: AutoTrigger).
    void startAuto(const QString &app);
    void stopAuto();
    void addAutoApp();
    void removeAutoApp();
    void applyAutoApps();         // the list changed: save it and watch it
    void maybeReleaseForBattery();

    InhibitorController *m_ctl = nullptr;
    BatteryMonitor *m_batt = nullptr;
    AutoTrigger *m_auto = nullptr;
    UpdateCheck *m_updates = nullptr;

    // header
    QTabWidget *m_tabs = nullptr;
    QLabel *m_logo = nullptr;      // open eye while a session runs
    QLabel *m_title = nullptr;
    QLabel *m_version = nullptr;
    QLabel *m_pill = nullptr;
    QLabel *m_countdown = nullptr;

    // mode
    QGroupBox *m_modeBox = nullptr;
    QRadioButton *m_rIndefinite = nullptr;
    QRadioButton *m_rDuration = nullptr;
    QRadioButton *m_rUntil = nullptr;
    QRadioButton *m_rProcess = nullptr;
    QSpinBox *m_spinAmount = nullptr;
    QComboBox *m_unit = nullptr;
    QTimeEdit *m_until = nullptr;
    QComboBox *m_procCombo = nullptr;
    QPushButton *m_procRefresh = nullptr;

    QCheckBox *m_screen = nullptr;
    QCheckBox *m_battery = nullptr;
    QSpinBox *m_battThreshold = nullptr;
    QLabel *m_battThLabel = nullptr;
    QCheckBox *m_battResume = nullptr;
    QLabel *m_autoLabel = nullptr;
    QListWidget *m_autoList = nullptr;
    QComboBox *m_autoCombo = nullptr;
    QPushButton *m_autoRefresh = nullptr;
    QPushButton *m_autoAdd = nullptr;
    QPushButton *m_autoRemove = nullptr;
    QLabel *m_endWarnLabel = nullptr;
    QSpinBox *m_endWarn = nullptr;

    QGroupBox *m_endBox = nullptr;
    QComboBox *m_endAction = nullptr;

    QPushButton *m_toggle = nullptr;
    QPushButton *m_cancelEndBtn = nullptr;   // uyarı gelince görünür
    QCheckBox *m_autostart = nullptr;
    QLabel *m_hint = nullptr;

    // language
    QLabel *m_langLabel = nullptr;
    QComboBox *m_langCombo = nullptr;
    QPushButton *m_uninstallBtn = nullptr;
    bool m_uninstalled = false;   // nothing is written back after uninstall

    // about
    QLabel *m_aboutVersion = nullptr;
    QLabel *m_aboutEnv = nullptr;
    QGroupBox *m_updateGroup = nullptr;
    QLabel *m_aboutText = nullptr;
    QCheckBox *m_updateOnStart = nullptr;
    QPushButton *m_updateBtn = nullptr;
    QLabel *m_updateResult = nullptr;

    // system panel
    QGroupBox *m_sysBox = nullptr;
    QLabel *m_stInhib = nullptr;
    QPushButton *m_refreshBtn = nullptr;

    // tray
    QSystemTrayIcon *m_tray = nullptr;
    Notifier *m_notify = nullptr;
    QMenu *m_trayMenu = nullptr;
    QMenu *m_quickMenu = nullptr;
    QAction *m_actStatus = nullptr;
    QAction *m_actToggle = nullptr;
    QAction *m_actShow = nullptr;
    QAction *m_actQuit = nullptr;
    QList<QAction *> m_quickActions;
    QList<int> m_quickMinutes;

    QIcon m_iconActive;
    QIcon m_iconIdle;
    bool m_active = false;
    bool m_closeHinted = false;   // "tepside çalışıyor" ipucu oturum başına bir kez

    // Pil politikası (duraklatma, süzgeç, devam). Bekleyen devam varken
    // arayüz "Bekliyor" durumundadır ve Durdur onu iptal eder.
    BatteryGuard *m_guard = nullptr;
    // config.toml as loaded; written back only when the user changes a value.
    SettingsStore::Config m_config;
    qint64 m_lastSecs = 0;
    bool m_lastTimed = false;

    // Son okunan sistem durumu ham olarak tutulur: dil değişince D-Bus'a ve
    // diske yeniden çıkmadan aynı veri yeni dilde basılır.
    SystemStatus m_lastStatus;
    bool m_statusLoaded = false;    // first async reply arrived
    bool m_statusPending = false;   // async okuma sürüyor
    bool m_statusAgain = false;     // sürerken yeni istek geldi
};
