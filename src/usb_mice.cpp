#include "usb_mice.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <hidapi/hidapi.h>
#include <stdexcept>

namespace {
using namespace mouse;

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

Device inspect(const QString &node) {
    const QString base = "/sys/class/hidraw/" + node + "/device/";
    const auto fields = QString::fromUtf8(readFile(base + "uevent")).split('\n');
    auto field = [&](const QString &key) {
        for (const auto &line : fields)
            if (line.startsWith(key + "=")) return line.mid(key.size() + 1).trimmed();
        return QString{};
    };
    const auto id = field("HID_ID").split(':');
    if (id.size() != 3 || id[0] != "0003") return {};
    const int vid = id[1].toInt(nullptr, 16);
    if (vid != 0x1532 && vid != 0x046d && vid != 0x093a && vid != 0x373e && vid != 0x373b && vid != 0x3710 &&
        vid != 0x3554)
        return {};
    Device d{{},
             "/dev/" + node,
             field("HID_NAME"),
             field("HID_UNIQ"),
             "USB / receiver",
             vid,
             id[2].toInt(nullptr, 16),
             field("HID_PHYS").section("/input", 0, 0)};
    bool ok = false;
    const int iface = readFile(base + "../bInterfaceNumber").trimmed().toInt(&ok, 16);
    if (!matchUsbMouse(d, ok ? iface : -1, readFile(base + "report_descriptor"))) return {};
    return d;
}

class HidTransport final : public Transport {
    std::unique_ptr<hid_device, decltype(&hid_close)> handle;

  public:
    explicit HidTransport(const Device &d) : handle(hid_open_path(d.path.toUtf8().constData()), hid_close) {
        require(bool(handle), "Cannot open the mouse. Check hidraw permissions and reconnect it.");
        const Device current = inspect(QFileInfo(d.path).fileName());
        require(current == d && current.location == d.location, "Device changed. Refresh the list.");
#if HID_API_VERSION >= HID_API_MAKE_VERSION(0, 13, 0)
        const auto *info = hid_get_device_info(handle.get());
        require(info && info->vendor_id == d.vendor && info->product_id == d.product,
                "USB identity changed.");
#endif
    }
    void send(const QByteArray &report, bool feature) override {
        const auto *data = reinterpret_cast<const unsigned char *>(report.constData());
        const int n = feature ? hid_send_feature_report(handle.get(), data, report.size())
                              : hid_write(handle.get(), data, report.size());
        require(n == report.size(), "USB request failed. Close other mouse configuration tools.");
    }
    QByteArray feature(int id, int size) override {
        QByteArray buffer(size + 1, 0);
        buffer[0] = char(id);
        const int n = hid_get_feature_report(handle.get(), reinterpret_cast<unsigned char *>(buffer.data()),
                                             buffer.size());
        // hidraw can omit the leading zero on an unnumbered report.
        if (!id && n == size) return buffer.left(n);
        require(n == size + 1 && byte(buffer, 0) == id, "Incomplete HID feature report.");
        return buffer.mid(1);
    }
    QByteArray input(int timeout) override {
        QByteArray data(64, 0);
        int n = hid_read_timeout(handle.get(), reinterpret_cast<unsigned char *>(data.data()), data.size(),
                                 timeout);
        require(n > 0, "The mouse did not reply. Wake it and refresh.");
        return data.left(n);
    }
    void wait(int ms) override { QThread::msleep(ms); }
};

class Adapter final : public Backend {
  public:
    QString brand;
    Protocol protocol;
    DpiCapabilities dpi;
    QList<int> rates;
    QList<Setting> settings;
    Adapter(QString brand, Protocol protocol, DpiCapabilities dpi, QList<int> rates,
            QList<Setting> settings = {})
        : brand(brand), protocol(protocol), dpi(dpi), rates(rates), settings(settings) {}
    QString id() const override { return brand; }
    Result read(const Device &d) const override { return apply(d, {}); }
    Result apply(const Device &d, const QVariantMap &patch, int slot = -1) const override {
        try {
            require(slot < 0 && usbMouseBackend(d) == this, "Invalid device or onboard slot.");
            HidTransport io(d);
            return transact(io, d, patch);
        } catch (const std::exception &e) {
            return {{}, QString::fromUtf8(e.what())};
        }
    }
    QList<Setting> advanced() const override { return settings; }
    QList<Choice> actions() const override { return {}; }
    DpiCapabilities dpiCapabilities() const override { return dpi; }
    QList<ButtonCapability> buttons() const override { return {}; }
    QList<Choice> pollingRates() const override {
        QList<Choice> out;
        for (int rate : rates)
            out.append({QString("%1 Hz").arg(rate), rate});
        return out;
    }
    QList<Choice> performanceModes(int) const override { return {}; }
};

const QList<int> legacy{125, 500, 1000}, high{125, 500, 1000, 2000, 4000, 8000},
    all{125, 250, 500, 1000, 2000, 4000, 8000};
const Adapter naga{"razer",
                   razer,
                   {5, 100, 18000, 50},
                   legacy,
                   {{"wheelLight",
                     "Scroll wheel brightness",
                     "Brightness of the illuminated scroll wheel.",
                     {},
                     0,
                     100,
                     1,
                     "%"},
                    {"sideLight",
                     "Thumb grid brightness",
                     "Brightness of the twelve numbered side buttons.",
                     {},
                     0,
                     100,
                     1,
                     "%"}}};
const Adapter viper3{"razer", razer, {5, 100, 35000, 50}, legacy};
const Adapter viper3Radio{"razer", razer, {5, 100, 35000, 50}, high};
const Adapter viper4{"razer", razer, {5, 100, 50000, 50}, high};
const Adapter deathAdder{"razer", razer, {5, 100, 30000, 50}, legacy};
const Adapter deathAdderRadio{"razer", razer, {5, 100, 30000, 50}, high};
const Adapter hyperSpeed{"razer", razer, {5, 100, 26000, 50}, legacy};
const Adapter compx{"atk", atk, {6, 50, 42000, 10}, all};
const Adapter ninjutso{"ninjutso", sora, {4, 100, 26000, 1}, {1000, 2000, 4000, 8000}};
const Adapter crdrako{"crdrako", koOne, {5, 50, 30000, 50}, all};
const Adapter lightspeed{"logitech", logitech, {5, 100, 44000, 1}, all};

struct RazerModel {
    int pid, iface;
    const char *model, *image;
    const Adapter *adapter;
    bool wireless;
};
const RazerModel razerModels[]{{0x96, 3, "Naga X", "naga-x", &naga, false},
                               {0xb3, 0, "HyperPolling Wireless Dongle", "", &deathAdderRadio, true},
                               {0xb6, 0, "DeathAdder V3 Pro", "deathadder-v3", &deathAdder, false},
                               {0xb7, 0, "DeathAdder V3 Pro", "deathadder-v3", &deathAdder, true},
                               {0xc0, 0, "Viper V3 Pro", "viper-v3-pro", &viper3, false},
                               {0xc1, 0, "Viper V3 Pro", "viper-v3-pro", &viper3Radio, true},
                               {0xc2, 0, "DeathAdder V3 Pro", "deathadder-v3", &deathAdder, false},
                               {0xc3, 0, "DeathAdder V3 Pro", "deathadder-v3", &deathAdderRadio, true},
                               {0xc4, 0, "DeathAdder V3 HyperSpeed", "deathadder-v3", &hyperSpeed, false},
                               {0xc5, 0, "DeathAdder V3 HyperSpeed", "deathadder-v3", &hyperSpeed, true},
                               {0xe5, 3, "Viper V4 Pro", "viper-v4-pro", &viper4, false},
                               {0xe6, 3, "Viper V4 Pro", "viper-v4-pro", &viper4, true}};

const Adapter *lookup(const Device &d) {
    if (d.vendor == 0x1532)
        for (const auto &m : razerModels)
            if (d.product == m.pid) return m.adapter;
    if (d.vendor == 0x373b || d.vendor == 0x3710 || d.vendor == 0x3554) return &compx;
    if (d.vendor == 0x093a && d.product == 0xeb02) return &ninjutso;
    if (d.vendor == 0x373e && (d.product == 0x6a || d.product == 0x6b)) return &crdrako;
    if (d.vendor == 0x046d && (d.product == 0xc54d || d.product == 0xc543 || d.product == 0xc09a ||
                               d.product == 0xc09b || !logitechModel(d.name).isEmpty()))
        return &lightspeed;
    return nullptr;
}

void validate(const Adapter &adapter, const QVariantMap &patch, const QList<int> &rates,
              bool writing = false) {
    const auto &caps = adapter.dpi;
    const auto x = patch.value("dpiX").toList(), y = patch.value("dpiY").toList();
    for (auto it = patch.cbegin(); it != patch.cend(); ++it) {
        if (it.key() == "dpiX" || it.key() == "dpiY" || it.key() == "dpiIndex") {
            bool ok = false;
            int index = patch.value("dpiIndex").toInt(&ok);
            require(ok && index >= 0 && index < x.size() && x.size() == y.size() && x.size() <= caps.stages,
                    "Invalid DPI stages.");
            continue;
        }
        if (it.key() == "polling") {
            require(rates.contains(it.value().toInt()), "Unsupported report rate.");
            continue;
        }
        bool allowed = false;
        for (const auto &setting : adapter.advanced()) {
            bool ok = false;
            const int v = it.value().toInt(&ok);
            if (setting.key == it.key() && ok && v >= setting.minimum && v <= setting.maximum) allowed = true;
        }
        require(allowed, "Unsupported mouse setting.");
    }
    for (const auto &item : x + y) {
        int v = item.toInt();
        require(v >= caps.minimum && v <= caps.maximum, "DPI out of range.");
        if (writing) require(v % caps.step == 0, "Unsupported DPI step.");
    }
}
} // namespace

bool matchUsbMouse(Device &d, int iface, const QByteArray &desc) {
    const auto *adapter = lookup(d);
    if (!adapter || desc.isEmpty()) return false;
    if (d.vendor == 0x1532) {
        for (const auto &m : razerModels)
            if (m.pid == d.product) {
                if (iface != m.iface) return false;
                d.name = QString("Razer ") + m.model;
                d.connection = m.wireless ? "Wireless" : "Wired";
            }
    } else if (adapter == &compx) {
        if (!desc.contains(QByteArray::fromHex("0602ff0902")) || !desc.contains(QByteArray::fromHex("8508")))
            return false;
        if (d.name.isEmpty()) d.name = "ATK 54L15";
    } else if (adapter == &ninjutso) {
        if (!d.name.simplified().endsWith("Ninjutso Sora V3", Qt::CaseInsensitive) ||
            !desc.contains(QByteArray::fromHex("8506")) || !desc.contains(QByteArray::fromHex("8503")))
            return false;
        d.name = "Ninjutso Sora V3";
    } else if (adapter == &crdrako) {
        if (!desc.contains(QByteArray::fromHex("9540")) || !desc.contains(char(0xb1))) return false;
        d.name = "CRDRAKO KO-ONE";
        d.connection = d.product == 0x6b ? "Wireless" : "Wired";
    } else {
        if (!desc.contains(QByteArray::fromHex("0600ff")) || !desc.contains(QByteArray::fromHex("8511")))
            return false;
        d.name = logitechModel(d.name);
        if (d.name.isEmpty() && d.product == 0xc09b) d.name = "Logitech PRO X SUPERLIGHT 2";
        if (d.name.isEmpty() && d.product == 0xc09a) d.name = "Logitech PRO 2 LIGHTSPEED";
        if (d.name.isEmpty()) d.name = "Logitech LIGHTSPEED";
        d.connection = (d.product == 0xc54d || d.product == 0xc543 || (d.product & 0xff00) == 0x4000)
                           ? "Wireless"
                           : "USB";
    }
    d.backend = adapter->id();
    return true;
}

QList<Device> discoverUsbMice() {
    QList<Device> out;
#ifdef Q_OS_LINUX
    const QDir raw("/sys/class/hidraw");
    for (const auto &entry : raw.entryList({"hidraw*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        auto d = inspect(entry);
        if (!d.backend.isEmpty()) out.append(d);
    }
#endif
    return out;
}

const Backend *usbMouseBackend(const Device &d) {
    auto *adapter = lookup(d);
    return adapter && adapter->id() == d.backend ? adapter : nullptr;
}

QString usbMouseImage(const Device &d) {
    QString file;
    if (d.backend == "razer") {
        for (const auto &m : razerModels)
            if (d.product == m.pid) file = m.image;
    } else if (d.backend == "logitech") {
        if (d.name.contains("SUPERSTRIKE"))
            file = "GPW_SUPERSTRIKE";
        else if (d.name.contains("DEX"))
            file = "GPW_DEX";
        else if (!mouse::logitechModel(d.name).isEmpty())
            file = "GPW";
    } else if (d.backend == "ninjutso")
        file = "ninjutso";
    else if (d.backend == "crdrako")
        file = "CRDRAKO_KO_ONE";
    return file.isEmpty() ? QString{} : ":/mice/" + file + ".png";
}

Result mouse::transact(Transport &io, const Device &d, const QVariantMap &patch) {
    const auto *a = lookup(d);
    require(a && a->id() == d.backend, "Unknown mouse.");
    validate(*a, patch, a->rates, true);
    auto read = [&] {
        auto state = a->protocol(io, d, {});
        validate(*a, state.values, state.rates.isEmpty() ? a->rates : state.rates);
        return state;
    };
    auto before = read();
    if (patch.isEmpty()) return before;
    validate(*a, patch, before.rates.isEmpty() ? a->rates : before.rates);
    for (auto it = patch.cbegin(); it != patch.cend(); ++it)
        require(before.values.contains(it.key()), "Setting unavailable on this mouse.");
    // Avoid sending unchanged settings (especially flash-backed DPI tables).
    QVariantMap changes = patch;
    for (auto it = patch.cbegin(); it != patch.cend(); ++it)
        if (before.values.value(it.key()) == it.value()) changes.remove(it.key());
    if (changes.isEmpty()) return before;
    if (changes.contains("dpiX") || changes.contains("dpiY") || changes.contains("dpiIndex")) {
        for (auto key : {"dpiX", "dpiY", "dpiIndex"})
            changes[key] = patch.value(key);
    }
    a->protocol(io, d, changes);
    io.wait(35);
    auto result = read();
    for (auto it = patch.cbegin(); it != patch.cend(); ++it)
        if (result.values.value(it.key()) != it.value())
            result.error = "The mouse did not confirm all changes. Check the current settings.";
    return result;
}
