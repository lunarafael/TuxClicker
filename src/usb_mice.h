#pragma once

#include "device.h"
#include <stdexcept>

// Linux exposes several hidraw nodes per mouse. Match the configuration
// interface before opening any reports, and recheck on each new session.
bool matchUsbMouse(Device &device, int interfaceNumber, const QByteArray &descriptor);
QList<Device> discoverUsbMice();
const Backend *usbMouseBackend(const Device &device);
QString usbMouseImage(const Device &device);

namespace mouse {
class Transport {
  public:
    virtual ~Transport() = default;
    virtual void send(const QByteArray &report, bool feature = true) = 0;
    virtual QByteArray feature(int id, int payloadSize) = 0;
    virtual QByteArray input(int timeoutMs) = 0;
    virtual void wait(int milliseconds) = 0;
};

inline void require(bool condition,
                    const char *message = "Invalid mouse response. Refresh the device and try again.") {
    if (!condition) throw std::runtime_error(message);
}
inline int byte(const QByteArray &data, int offset) {
    require(offset >= 0 && offset < data.size());
    return static_cast<unsigned char>(data.at(offset));
}
inline int big16(const QByteArray &data, int at) {
    return byte(data, at) * 256 + byte(data, at + 1);
}
inline void append16(QByteArray &data, int value) {
    data.append(char(value >> 8)).append(char(value));
}
inline QByteArray bytes(std::initializer_list<int> values) {
    QByteArray result;
    for (int value : values)
        result.append(char(value));
    return result;
}
inline void stages(Result &r, const QVariantList &x, const QVariantList &y, int index) {
    r.values["dpiX"] = x;
    r.values["dpiY"] = y;
    r.values["dpiIndex"] = index;
}

using Protocol = Result (*)(Transport &, const Device &, const QVariantMap &);
Result razer(Transport &, const Device &, const QVariantMap &);
Result atk(Transport &, const Device &, const QVariantMap &);
Result sora(Transport &, const Device &, const QVariantMap &);
Result koOne(Transport &, const Device &, const QVariantMap &);
Result logitech(Transport &, const Device &, const QVariantMap &);
QString logitechModel(QString name);
Result transact(Transport &, const Device &, const QVariantMap &patch = {});
} // namespace mouse
