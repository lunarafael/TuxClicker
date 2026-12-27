#pragma once

#include "device.h"
#include <QFutureWatcher>
#include <QMainWindow>
#include <QSettings>
#include <QTimer>
#include <functional>

class QLabel;
class QListWidget;
class QStackedWidget;
class QVBoxLayout;
class QSystemTrayIcon;
class QMenu;
class QPushButton;
class QCloseEvent;
class QShowEvent;
class QNetworkAccessManager;
class QSocketNotifier;

class Window final : public QMainWindow {
    Q_OBJECT
public:
    explicit Window(bool demo, bool nagaPreview = false);
    ~Window() override;
    void openWindow();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void scan();
    void selectDevice(int index, bool readNow = true);
    void readDevice();
    void goToDevices();
    void refreshDeviceNames();
    QString displayName(const Device &device) const;
    QString bundledImage(const Device &device) const;
    QString deviceImage(const Device &device) const;
    bool deviceImageIsComposite(const Device &device) const;
    void fetchImage();
    void listenForStatus();
    void stopStatusListener();
    void startOperation(const std::function<Result()> &work, const QString &message);
    void switchOnboardProfile(int slot);
    void switchDeviceProfile(int deviceIndex,int slot);
    void apply(const QVariantMap &patch, const QString &profile = {});
    void finishOperation();
    void setStatus(const QString &text, bool error = false);
    void navigate(int page);
    void rebuild();
    QWidget *overview();
    QWidget *devicesPage();
    QWidget *dpiPage();
    QWidget *buttonsPage();
    QWidget *advancedPage();
    QWidget *pollingPage();
    QWidget *profilesPage();
    QWidget *settingsPage();
    QWidget *page(const QString &title, const QString &subtitle, QVBoxLayout **layout, bool back = true);
    void addApply(QVBoxLayout *layout, const std::function<QVariantMap()> &collect, bool enabled = true);
    void saveProfile();
    void activateProfile(const QString &name);
    void updateTray();
    void updateTrayIcon();
    void notifyChanges(const QVariantMap &previous, int previousSlot);
    void theme();

    bool demoMode;
    bool quitting = false;
    int selected = -1, currentPage = 0, battery = -1, profileSlot = -1;
    QStringList profileNames;
    QList<int> supportedRates;
    bool onboardStages = false, readOnlyDpi = false;
    QString connection;
    bool animateNext = false;
    int pendingDevice = -1;
    int statusFd = -1;
    QSocketNotifier *statusNotifier = nullptr;
    QMap<int,QVariantMap> demoProfiles;
    QMap<QString,QStringList> knownProfiles;
    QMap<QString,int> knownSlots;
    QList<Device> devices;
    QVariantMap values;
    QString error, pendingProfile, activeProfile;
    QColor background, accent, foreground, muted, panel, border;
    QSettings settings;
    QTimer discoveryTimer, refreshTimer;
    QFutureWatcher<Result> operation;
    QFutureWatcher<QList<Device>> discovery;
    QListWidget *deviceList;
    QStackedWidget *stack;
    QLabel *status;
    QPushButton *refresh;
    QSystemTrayIcon *tray;
    QMenu *trayMenu, *trayProfiles;
    QNetworkAccessManager *network;
};
