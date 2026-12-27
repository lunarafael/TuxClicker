#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QPointF>
#include <QVariantMap>
#include <QList>
#include <memory>

struct Device {
    QString backend, path, name, serial, connection;
    int vendor = 0;
    int product = 0;
    QString location{};
    QString legacyProfileKey() const;
    QString profileKey() const;
    bool operator==(const Device &other) const;
};

struct Result {
    QVariantMap values;
    QString error;
    int battery = -1;
    int profileSlot = -1;
    QStringList profileNames{};
    QString connection{};
    QString model{};
    QList<int> rates{};
    bool onboardStages = false;
    bool readOnlyDpi = false;
};

enum class ChoiceKind { General, Keyboard, Action, Device };

struct Choice {
    QString label;
    QVariant value;
    ChoiceKind kind = ChoiceKind::General;
    int qtKey = 0;
    bool keypad = false;
};

struct Setting {
    QString key, label, tooltip;
    QList<Choice> choices;
    int minimum = 0, maximum = 0, step = 1;
    QString suffix;
    bool toggle = false;
};

struct DpiCapabilities {
    int stages = 0, minimum = 0, maximum = 0, step = 1;
    bool independentAxes = false;
};

struct ButtonCapability {
    QString key, label;
    bool writable = true;
    QPointF marker;
    bool underside = false;
};

// A brand adapter owns discovery, the wire protocol and setting constraints.
// UI and profiles use semantic values, never raw HID register addresses.
class Backend {
public:
    virtual ~Backend() = default;
    virtual QString id() const = 0;
    virtual Result read(const Device &device) const = 0;
    virtual Result apply(const Device &device, const QVariantMap &patch, int expectedSlot = -1) const = 0;
    virtual Result switchProfile(const Device &, int) const { return {{}, "Onboard profiles are unavailable."}; }
    virtual Result createProfile(const Device &, const QString &, int) const { return {{}, "Onboard profiles are unavailable."}; }
    virtual Result removeProfile(const Device &, int, const QString &) const { return {{}, "Onboard profiles are unavailable."}; }
    virtual QVariantMap advancedDefaults() const { return {}; }
    virtual Result bindProfileCycle(const Device &, const QString &) const { return {{}, "Onboard profile switching is unavailable."}; }
    virtual QList<Setting> advanced() const = 0;
    virtual QList<Choice> actions() const = 0;
    virtual DpiCapabilities dpiCapabilities() const = 0;
    virtual QList<ButtonCapability> buttons() const = 0;
    virtual QList<Choice> pollingRates() const = 0;
    virtual QList<Choice> performanceModes(int polling) const = 0;
};

const Backend &backendFor(const Device &device);
QList<Device> discoverDevices();
Device demoDevice();
QVariantMap demoValues();
