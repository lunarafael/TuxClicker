#pragma once
#include "device.h"

class RapooBackend final : public Backend {
public:
    QString id() const override { return "rapoo"; }
    QList<Device> discover() const override;
    Result read(const Device &device) const override;
    Result apply(const Device &device, const QVariantMap &patch, int expectedSlot = -1) const override;
    Result switchProfile(const Device &device, int slot) const override;
    Result createProfile(const Device &device, const QString &name, int expectedSlot) const override;
    Result removeProfile(const Device &device, int slot, const QString &expectedName) const override;
    QVariantMap advancedDefaults() const override;
    Result bindProfileCycle(const Device &device, const QString &button) const override;
    QList<Setting> advanced() const override;
    QList<Choice> actions() const override;
    DpiCapabilities dpiCapabilities() const override { return {6, 50, 26000, 10, true}; }
    QList<ButtonCapability> buttons() const override;
    QList<Choice> pollingRates() const override;
    QList<Choice> performanceModes(int polling) const override;
};

struct RapooStatus { int battery = -1, profile = -1, dpiIndex = -1, dpi = -1; QString connection; };
RapooStatus parseRapooStatus(const QByteArray &report);
