#include "device.h"
#include "rapoo.h"
#include <QCryptographicHash>
#include <stdexcept>

QString Device::legacyProfileKey() const {
    const QString identity = backend + "/" + (serial.isEmpty()
        ? QString::number(vendor, 16) + "/" + QString::number(product, 16) + "/" + path : serial);
    return QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString Device::profileKey() const {
    if (path=="demo") return legacyProfileKey();
    // Some Rapoo firmware uses a model-wide serial such as 2607-54L.
    // Include the physical USB topology for these shared identifiers.
    const QString locationKey=serial.isEmpty() || serial.endsWith("-54L",Qt::CaseInsensitive)
        ? (location.isEmpty()?path:location) : QString();
    const QString identity=backend+"/"+QString::number(vendor,16)+"/"+QString::number(product,16)+"/"+serial+"/"+locationKey;
    return QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(),QCryptographicHash::Sha256).toHex());
}

bool Device::operator==(const Device &other) const {
    return backend == other.backend && path == other.path && vendor == other.vendor
        && product == other.product && serial == other.serial;
}

namespace {
const RapooBackend rapoo;
const QList<const Backend *> backends{&rapoo};
}

const Backend &backendFor(const Device &device) {
    for (const auto *backend : backends)
        if (backend->id() == device.backend) return *backend;
    throw std::invalid_argument("Unknown device backend");
}

QList<Device> discoverDevices() {
    QList<Device> devices;
    for (const auto *backend : backends)
        devices.append(backend->discover());
    return devices;
}

Device demoDevice() {
    return {"rapoo", "demo", "Rapoo VT7 MAX", "demo", "Wireless", 0x24ae, 0x1416};
}

QVariantMap demoValues() {
    QVariantMap values{
        {"dpiX", QVariantList{400, 800, 1600, 3200}},
        {"dpiY", QVariantList{400, 800, 1600, 3200}},
        {"dpiIndex", 2}, {"polling", 1000}, {"performance", 2},
        {"scanRate", 1000}, {"lod", 4}, {"motionSync", true},
        {"angleSnap", false}, {"ripple", false}, {"glass", false},
        {"sensorAngle", 0}, {"debounce", 4}, {"releaseDebounce", 4},
        {"sleep", 5}, {"wireless", 0}, {"communication", 0}, {"lowBatteryLed", true}
    };
    const QStringList codes{"03000100", "03000200", "03000400", "03001000", "03000800", "0a000200", "08000500", "08000600"};
    for (int i = 0; i < codes.size(); ++i)
        values.insert(QString("button%1").arg(i + 1), codes[i]);
    return values;
}
