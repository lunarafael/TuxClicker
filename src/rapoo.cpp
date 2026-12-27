// SPDX-License-Identifier: GPL-2.0-only
// Rapoo register protocol based on Nuitfanee/ClickSync, GPL-2.0.
// Reference: src/protocols/protocol_api_rapoo.js at 3a945428b25bf6b2db0e8750f819666caff9cda5.
#include "rapoo.h"
#include <hidapi/hidapi.h>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QThread>
#include <algorithm>
#include <array>
#include <stdexcept>

RapooStatus parseRapooStatus(const QByteArray &report) {
    // Official VT_nrf54L report 7: mode, CPI index, X/Y CPI, battery status,
    // percentage, ... current profile index. Some HID transports omit ID 7.
    const int offset = !report.isEmpty() && quint8(report[0]) == 7 ? 1 : 0;
    if (report.size() < offset + 8) return {};
    const int mode = quint8(report[offset]);
    if (offset == 0 && (mode != 0x20 && mode != 0x22)) return {};
    const int protocol = mode & 15;
    if (protocol != 0 && protocol != 2) return {};
    RapooStatus status;
    const int battery = quint8(report[offset + 7]);
    if (battery <= 100) status.battery = battery;
    const int dpi = quint8(report[offset+2]) | (quint8(report[offset+3]) << 8);
    if (dpi >= 50 && dpi <= 45000 && quint8(report[offset+1]) < 7) {
        status.dpiIndex = quint8(report[offset+1]);
        status.dpi = dpi;
    }
    if (report.size() > offset + 11 && quint8(report[offset + 11]) < 8)
        status.profile = quint8(report[offset + 11]);
    status.connection = protocol == 2 ? "Wired" : "Wireless";
    return status;
}

namespace {
constexpr int vendorId = 0x24ae;
constexpr int systemBank = 8, buttonBank = 6, commBank = 0, profileCount = 8;
constexpr int reportSize = 33;
constexpr std::array<int, 7> rates{125,250,500,1000,2000,4000,8000};
constexpr std::array<int, 7> rateCodes{8,4,2,1,0x84,0x82,0x81};
// 0x34 is the underside DIY button; 0x0c/0x10 are the top DPI buttons.
constexpr std::array<int, 10> buttonAddresses{0x00,0x08,0x04,0x14,0x18,0x34,0x0c,0x10,0x24,0x28};
QString modelName(int product) {
    switch(product) {
    case 0x1416: case 0x4616: return "Rapoo VT7 MAX";
    case 0x1412: case 0x4612: return "Rapoo VT3";
    case 0x1417: case 0x4617: return "Rapoo VT3 MAX";
    default: return {};
    }
}
constexpr std::array<int, 4> scanRates{1000,2000,4000,8000};

#ifndef Q_OS_LINUX
QString wide(const wchar_t *value) {
    return value ? QString::fromWCharArray(value) : QString();
}
#endif

QByteArray fileBytes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// 54L15 configuration collection: output 6 (32 bytes), feature 8 (32 bytes).
// Linux may expose the keyboard collection first on the same hidraw node.
// Check the descriptor as well as the manufacturer, and never open the mouse
// motion interface or an unrelated vendor-specific collection.
bool rapooDescriptor(const QByteArray &descriptor) {
    return descriptor.contains(QByteArray::fromHex("0600ff090ea1018506"))
        && descriptor.contains(QByteArray::fromHex("0600ff090fa1018508"));
}

class Session {
public:
    explicit Session(const Device &device)
        : handle(hid_open_path(device.path.toUtf8().constData()), hid_close) {
        if (!handle)
            throw std::runtime_error("Cannot open the Rapoo configuration interface. Check the HID permissions and reconnect the device.");
#if HID_API_VERSION >= HID_API_MAKE_VERSION(0, 14, 0)
        unsigned char descriptor[HID_API_MAX_REPORT_DESCRIPTOR_SIZE];
        const int length = hid_get_report_descriptor(handle.get(), descriptor, sizeof(descriptor));
#ifdef Q_OS_LINUX
        if (length <= 0 || !rapooDescriptor(QByteArray(reinterpret_cast<char *>(descriptor), length)))
            throw std::runtime_error("The opened HID interface no longer matches the Rapoo protocol.");
#else
        Q_UNUSED(length);
#endif
#endif
#if HID_API_VERSION >= HID_API_MAKE_VERSION(0, 13, 0)
        const auto *info = hid_get_device_info(handle.get());
        if (!info || info->vendor_id != device.vendor || info->product_id != device.product)
            throw std::runtime_error("The HID device identity changed. Refresh the device list.");
#endif
        connectionByte = device.product == 0x4616 || device.product == 0x4612 || device.product == 0x4617 ? 0xff : 0xa5;
        QThread::msleep(100);
        send(bytes({connectionByte, 0xa3, 0, 0, 0, 0, 0, 0}));
        QThread::msleep(50);
    }

    QByteArray read(int bank, int address, int length = 1) {
        send(bytes({connectionByte, 0xa4, length, address, bank, 0, 0, 0}));
        for (int attempt=0; attempt<6; ++attempt) {
            QByteArray response(reportSize, 0);
            response[0] = 8;
            const int count = hid_get_feature_report(handle.get(), reinterpret_cast<unsigned char *>(response.data()), response.size());
            // Some Rapoo firmware returns the status payload without its report ID.
            const int offset = quint8(response[0]) == 8 ? 5 : 4;
            if (count >= offset && quint8(response[offset-4]) == 2) {
                QThread::msleep(12);
                continue;
            }
            if (count < offset + length || response.mid(offset - 4, 4) != QByteArray::fromHex("01000000"))
                throw std::runtime_error("The device did not return a valid configuration report.");
            return response.mid(offset, length);
        }
        throw std::runtime_error("The device remained busy while reading settings.");
    }

    void write(int bank, int address, const QByteArray &data) {
        send(bytes({connectionByte, 0xa5, int(data.size()), address, bank, 0, 0}) + data);
    }

    int activeSlot() {
        const int slot = quint8(read(1, 0x0c)[0]);
        if (slot >= profileCount) throw std::runtime_error("Invalid onboard profile index.");
        return slot;
    }

    QStringList names() {
        QStringList names;
        for (int slot = 0; slot < profileCount; ++slot) {
            const auto raw = read(9 + slot * 4, 0xec, 16);
            int end = raw.indexOf(char(0));
            if (end < 0) end = raw.size();
            names.append(raw.isEmpty() || quint8(raw[0]) == 0xff ? QString() : QString::fromUtf8(raw.left(end)));
        }
        return names;
    }

    void switchSlot(int slot) {
        write(1, 0x0c, bytes({slot, slot}));
        QThread::msleep(160);
        if (activeSlot() != slot) throw std::runtime_error("The device did not select the requested profile.");
    }

    RapooStatus status() {
        RapooStatus status;
        unsigned char buffer[64];
        for (int i = 0; i < 32; ++i) {
            int count = hid_read_timeout(handle.get(), buffer, sizeof(buffer), i == 0 ? 100 : 0);
            if (count <= 0) break;
            auto next = parseRapooStatus(QByteArray(reinterpret_cast<char *>(buffer), count));
            if (next.battery >= 0) status.battery = next.battery;
            if (next.profile >= 0) status.profile = next.profile;
            if (!next.connection.isEmpty()) status.connection = next.connection;
        }
        return status;
    }

    static QByteArray bytes(std::initializer_list<int> values) {
        QByteArray out;
        for (int value : values) out.append(char(value));
        return out;
    }

private:
    std::unique_ptr<hid_device, decltype(&hid_close)> handle;
    int connectionByte = 0xa5;

    void send(QByteArray payload) {
        if (payload.size() > reportSize - 1) throw std::runtime_error("Invalid report size.");
        payload.prepend(char(6));
        payload = payload.leftJustified(reportSize, char(0));
        if (hid_write(handle.get(), reinterpret_cast<const unsigned char *>(payload.constData()), payload.size()) != payload.size())
            throw std::runtime_error("The Rapoo configuration report could not be sent.");
        QThread::msleep(12);
    }
};

int byte(const QByteArray &data, int offset = 0) { return quint8(data.at(offset)); }

template <size_t N>
int indexOf(const std::array<int, N> &array, int value) {
    auto it = std::find(array.begin(), array.end(), value);
    return it == array.end() ? -1 : int(it - array.begin());
}

QVariantList decodeDpi(const QByteArray &data) {
    QVariantList list;
    for (int i = 0; i + 1 < data.size(); i += 2) {
        int dpi = byte(data, i) | (byte(data, i + 1) << 8);
        if (dpi < 50 || dpi > 26000) throw std::runtime_error("Unsupported DPI table.");
        list.append(dpi);
    }
    return list;
}

QByteArray encodeDpi(const QVariantList &list) {
    QByteArray data;
    for (const QVariant &value : list) {
        const int dpi = value.toInt();
        if (dpi < 50 || dpi > 26000 || dpi % 10)
            throw std::runtime_error("DPI must be between 50 and 26000 in steps of 10.");
        data.append(char(dpi & 255));
        data.append(char(dpi >> 8));
    }
    return data;
}

bool validChoice(const QList<Choice> &choices, const QVariant &value) {
    return std::any_of(choices.begin(), choices.end(), [&](const Choice &c) { return c.value == value; });
}

struct RegisterSetting { const char *key; int bank, address, minimum, maximum; };
const QList<RegisterSetting> direct{
    {"lod", systemBank, 0x84, 1, 11},
    {"motionSync", systemBank, 0x85, 0, 1},
    {"glass", systemBank, 0xc5, 0, 1},
    {"sensorAngle", systemBank, 0xc4, -30, 30},
    {"debounce", systemBank, 0xc0, 0, 32},
    {"releaseDebounce", systemBank, 0xc1, 0, 32},
    {"sleep", systemBank, 0xc2, 2, 120},
    {"communication", commBank, 0x60, 0, 2}
};

QVariantMap snapshot(Session &session, int slot) {
    const int systemBank = 8 + slot * 4, buttonBank = 6 + slot * 4;
    QVariantMap values;
    auto optional = [&](auto operation) {
        try { operation(); } catch (const std::exception &) {}
    };
    const int rateIndex = indexOf(rateCodes, byte(session.read(systemBank, 0x80)));
    if (rateIndex < 0) throw std::runtime_error("Unknown Rapoo polling-rate code. This firmware is not supported.");
    values["polling"] = rates[rateIndex];
    optional([&] {
        int mode = byte(session.read(systemBank, 0xdc + rateIndex));
        if (mode == 1 || mode == 2 || mode == 4 || mode == 5) values["performance"] = mode;
    });
    optional([&] {
        int code = byte(session.read(systemBank, 0x81));
        if (code >= 3 && code <= 6) values["scanRate"] = scanRates[code - 3];
    });
    for (const auto &reg : direct) optional([&] {
        int v = byte(session.read(reg.bank == commBank ? commBank : systemBank, reg.address));
        if (reg.minimum < 0 && v >= 128) v -= 256;
        if (v >= reg.minimum && v <= reg.maximum && (QString(reg.key) != "communication" || v != 1))
            values[reg.key] = v;
    });
    optional([&] {
        int correction = byte(session.read(systemBank, 0xc3));
        if (correction <= 3) {
            values["angleSnap"] = !(correction & 1);
            values["ripple"] = !(correction & 2);
        }
    });
    optional([&] {
        const auto led = session.read(systemBank, 0xd8, 4);
        if (byte(led) <= 1) values["wireless"] = byte(led);
        if (byte(led, 1) <= 1) values["lowBatteryLed"] = byte(led, 1);
    });
    optional([&] {
        int count = byte(session.read(systemBank, 0x96)) + 1;
        int index = byte(session.read(systemBank, 0x98));
        if (count > 6 || index >= count) return;
        auto x = decodeDpi(session.read(systemBank, 0x88, count * 2));
        auto y = decodeDpi(session.read(systemBank, 0xc8, count * 2));
        values["dpiX"] = x;
        values["dpiY"] = y;
        values["dpiIndex"] = index;
    });
    for (int i = 0; i < int(buttonAddresses.size()); ++i) optional([&] {
        auto action = session.read(buttonBank, buttonAddresses[i], 4);
        if (byte(action) != 0xff) values[QString("button%1").arg(i + 1)] = QString::fromLatin1(action.toHex());
    });
    return values;
}

Result readResult(Session &session) {
    Result result;
    result.profileSlot = session.activeSlot();
    result.values = snapshot(session, result.profileSlot);
    result.profileNames = session.names();
    if (session.activeSlot() != result.profileSlot)
        throw std::runtime_error("The onboard profile changed during the read. Refresh the device.");
    const auto status = session.status();
    result.battery = status.battery;
    result.connection = status.connection;
    if (result.connection.isEmpty()) {
        try {
            const int protocol = byte(session.read(1, 4));
            if (protocol == 0 || protocol == 2) result.connection = protocol == 2 ? "Wired" : "Wireless";
        } catch (const std::exception &) {}
    }
    return result;
}

Setting toggle(const QString &key, const QString &label, const QString &tooltip) {
    Setting setting{key, label, tooltip, {}, 0, 1, 1, {}, true};
    return setting;
}

Setting number(const QString &key, const QString &label, const QString &tooltip, int min, int max, const QString &suffix) {
    return {key, label, tooltip, {}, min, max, 1, suffix, false};
}

Setting select(const QString &key, const QString &label, const QString &tooltip, const QList<Choice> &choices) {
    return {key, label, tooltip, choices, 0, 0, 1, {}, false};
}
}

QList<Device> RapooBackend::discover() const {
    QList<Device> devices;
#ifdef Q_OS_LINUX
    const QDir raw("/sys/class/hidraw");
    for (const QString &entry : raw.entryList({"hidraw*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString base = raw.filePath(entry + "/device/");
        const QString info = QString::fromUtf8(fileBytes(base + "uevent"));
        const auto match = QRegularExpression("HID_ID=([0-9A-Fa-f]+):000024AE:([0-9A-Fa-f]+)", QRegularExpression::CaseInsensitiveOption).match(info);
        if (!match.hasMatch() || !rapooDescriptor(fileBytes(base + "report_descriptor"))) continue;
        auto field = [&](const QString &key) {
            return QRegularExpression("(?:^|\\n)" + key + "=([^\\n]*)").match(info).captured(1).trimmed();
        };
        QString name = field("HID_NAME");
        if (name.startsWith("Rapoo Rapoo ")) name.remove(0, 6);
        const int product = match.captured(2).toInt(nullptr, 16);
        if (!modelName(product).isEmpty()) name = modelName(product);
        devices.append({"rapoo", "/dev/" + entry, name.isEmpty() ? "Rapoo 54L15" : name,
                        field("HID_UNIQ"), "USB / receiver", vendorId, product, field("HID_PHYS").section("/input",0,0)});
    }
#else
    hid_device_info *list = hid_enumerate(vendorId, 0);
    for (auto *item = list; item; item = item->next) {
        if (item->usage_page != 0xff00 || item->usage != 14) continue;
        devices.append({"rapoo", QString::fromUtf8(item->path), wide(item->product_string),
                        wide(item->serial_number), "USB / receiver", vendorId, item->product_id});
    }
    hid_free_enumeration(list);
#endif
    return devices;
}

Result RapooBackend::read(const Device &device) const {
    try {
        Session session(device);
        return readResult(session);
    } catch (const std::exception &e) {
        return {{}, QString::fromUtf8(e.what()), -1};
    }
}

Result RapooBackend::apply(const Device &device, const QVariantMap &requested, int expectedSlot) const {
    Result result;
    try {
        Session session(device);
        const int slot = session.activeSlot();
        if (expectedSlot >= 0 && slot != expectedSlot)
            throw std::runtime_error("The onboard profile changed. Review the new profile before applying settings.");
        const int systemBank = 8 + slot * 4, buttonBank = 6 + slot * 4;
        auto current = snapshot(session, slot);
        QVariantMap patch;
        for (auto it = requested.cbegin(); it != requested.cend(); ++it) {
            if (!current.contains(it.key())) throw std::runtime_error("A requested setting is unavailable on this firmware.");
            if (it.value() != current.value(it.key())) patch.insert(it.key(), it.value());
        }
        // Performance is stored in a separate register for each polling rate.
        if (patch.contains("polling") && requested.contains("performance"))
            patch["performance"] = requested["performance"];
        auto next = current;
        for (auto it = patch.cbegin(); it != patch.cend(); ++it) next[it.key()] = it.value();

        // Validate the entire patch before sending any configuration writes.
        const auto settings = advanced();
        for (const Setting &setting : settings) {
            if (!patch.contains(setting.key)) continue;
            QVariant value = patch.value(setting.key);
            if (!setting.choices.isEmpty() && !validChoice(setting.choices, value))
                throw std::runtime_error("Unsupported setting value.");
            if (setting.choices.isEmpty()) {
                bool valid = false;
                const int number = value.toInt(&valid);
                if (!valid || number < setting.minimum || number > setting.maximum)
                    throw std::runtime_error("Setting outside the supported range.");
            }
        }
        const int rateIndex = indexOf(rates, next.value("polling").toInt());
        if (rateIndex < 0) throw std::runtime_error("Unsupported polling rate.");
        if (patch.contains("performance") && !validChoice(performanceModes(rates[rateIndex]), next["performance"]))
            throw std::runtime_error("This performance mode is unavailable at the chosen polling rate.");
        const bool dpiChanged = patch.contains("dpiX") || patch.contains("dpiY") || patch.contains("dpiIndex");
        QByteArray dpiX, dpiY;
        if (dpiChanged) {
            auto x = next["dpiX"].toList(), y = next["dpiY"].toList();
            int index = next["dpiIndex"].toInt();
            if (x.isEmpty() || x.size() > 6 || x.size() != y.size() || index < 0 || index >= x.size())
                throw std::runtime_error("Invalid DPI stages.");
            dpiX = encodeDpi(x);
            dpiY = encodeDpi(y);
        }
        for (int i = 1; i <= int(buttonAddresses.size()); ++i) {
            QString key = QString("button%1").arg(i);
            if (patch.contains(key) && (i == 1 || !validChoice(actions(), patch[key])))
                throw std::runtime_error("Unsupported button mapping. Primary click is protected.");
        }

        if (session.activeSlot() != slot) throw std::runtime_error("The onboard profile changed before applying settings.");
        auto put = [&](int bank, int address, int value) { session.write(bank, address, Session::bytes({value})); };
        if (patch.contains("polling")) {
            put(systemBank, 0x80, rateCodes[rateIndex]);
            QThread::msleep(120);
        }
        if (patch.contains("performance")) put(systemBank, 0xdc + rateIndex, next["performance"].toInt());
        if (dpiChanged) {
            if (patch.contains("dpiX") || patch.contains("dpiY")) {
                session.write(systemBank, 0x88, dpiX);
                session.write(systemBank, 0xc8, dpiY);
                if (dpiX.size() / 2 != current["dpiX"].toList().size())
                    put(systemBank, 0x96, dpiX.size() / 2 - 1);
            }
            put(systemBank, 0x98, next["dpiIndex"].toInt());
        }
        if (patch.contains("scanRate")) put(systemBank, 0x81, 3 + indexOf(scanRates, next["scanRate"].toInt()));
        for (const auto &reg : direct)
            if (patch.contains(reg.key) && QString(reg.key) != "communication") put(systemBank, reg.address, next[reg.key].toInt());
        if (patch.contains("angleSnap") || patch.contains("ripple")) {
            int bits = byte(session.read(systemBank, 0xc3));
            if (patch.contains("angleSnap")) bits = (bits & ~1) | (next["angleSnap"].toBool() ? 0 : 1);
            if (patch.contains("ripple")) bits = (bits & ~2) | (next["ripple"].toBool() ? 0 : 2);
            put(systemBank, 0xc3, bits);
        }
        if (patch.contains("lowBatteryLed") || patch.contains("wireless")) {
            auto data = session.read(systemBank, 0xd8, 4);
            if (patch.contains("wireless")) data[0] = char(next["wireless"].toInt());
            if (patch.contains("lowBatteryLed")) {
                bool on = next["lowBatteryLed"].toBool();
                data[1] = char(on);
                data[2] = 0;
                data[3] = char(on ? 0x0f : 0xff);
            }
            session.write(systemBank, 0xd8, data);
        }
        for (int i = 2; i <= int(buttonAddresses.size()); ++i) {
            QString key = QString("button%1").arg(i);
            if (patch.contains(key)) session.write(buttonBank, buttonAddresses[i - 1], QByteArray::fromHex(next[key].toString().toLatin1()));
        }
        if (patch.contains("communication")) put(commBank, 0x60, next["communication"].toInt());
        result = readResult(session);
        if (result.profileSlot != slot) {
            result.error = "The onboard profile changed while applying settings. Review the refreshed profile.";
            return result;
        }
        for (auto it = requested.cbegin(); it != requested.cend(); ++it)
            if (!result.values.contains(it.key()) || result.values.value(it.key()) != it.value()) {
                result.error = "Some settings could not be confirmed by the device. Review the refreshed values.";
                break;
            }
    } catch (const std::exception &e) {
        result = read(device);
        result.error = QString::fromUtf8(e.what());
    }
    return result;
}

Result RapooBackend::switchProfile(const Device &device, int slot) const {
    try {
        Session session(device);
        const auto names = session.names();
        if (slot < 0 || slot >= names.size() || names[slot].isEmpty())
            throw std::runtime_error("The requested onboard profile is unavailable.");
        if (session.activeSlot() != slot) session.switchSlot(slot);
        return readResult(session);
    } catch (const std::exception &e) {
        auto result = read(device);
        result.error = QString::fromUtf8(e.what());
        return result;
    }
}

Result RapooBackend::createProfile(const Device &device, const QString &name, int expectedSlot) const {
    QVariantMap copy;
    int target = -1;
    try {
        Session session(device);
        const int source = session.activeSlot();
        if (expectedSlot >= 0 && source != expectedSlot)
            throw std::runtime_error("The active profile changed. Refresh before copying it.");
        const auto names = session.names();
        const QByteArray utf8 = name.trimmed().toUtf8();
        if (utf8.isEmpty() || utf8.size() > 16 || names.contains(name.trimmed()))
            throw std::runtime_error("Choose a unique profile name of up to 16 UTF-8 bytes.");
        for (int i = 1; i < names.size(); ++i)
            if (names[i].isEmpty()) { target = i; break; }
        if (target < 0) throw std::runtime_error("All onboard profile slots are occupied.");
        copy = snapshot(session, source);
        copy.remove("communication"); // global register
        for (const auto &binding : buttons())
            if (!binding.writable || !validChoice(actions(), copy.value(binding.key))) copy.remove(binding.key);
        session.write(9 + target * 4, 0xec, utf8.leftJustified(16, char(0)));
        bool created = false;
        for (int attempt = 0; attempt < 5; ++attempt) {
            QThread::msleep(attempt == 0 ? 500 : 200);
            if (session.names().value(target) == name.trimmed()) { created = true; break; }
        }
        if (!created) throw std::runtime_error("The firmware did not confirm the new profile.");
        session.switchSlot(target);
        const auto destination = snapshot(session, target);
        for (auto it = copy.begin(); it != copy.end();) {
            if (!destination.contains(it.key())) it = copy.erase(it);
            else ++it;
        }
    } catch (const std::exception &e) {
        auto result = read(device);
        result.error = QString::fromUtf8(e.what());
        return result;
    }
    return apply(device, copy, target);
}

Result RapooBackend::removeProfile(const Device &device, int slot, const QString &expectedName) const {
    try {
        Session session(device);
        auto names=session.names();
        if (slot <= 0 || slot >= names.size() || names[slot].isEmpty() || names[slot]!=expectedName)
            throw std::runtime_error("The profile is protected or changed. Refresh the device.");
        if (session.activeSlot()==slot) {
            int replacement=0;
            if (names[replacement].isEmpty()) {
                replacement=-1;
                for (int i=1;i<names.size();++i)
                    if(i!=slot && !names[i].isEmpty()){replacement=i;break;}
            }
            if (replacement<0) throw std::runtime_error("Keep at least one onboard profile.");
            session.switchSlot(replacement);
        }
        if (session.activeSlot()==slot) throw std::runtime_error("The selected profile is still active.");
        // AHUB's per-slot deletion sequence: invalidate the name, finalize the
        // empty slot, then restore its button map. Never issue a factory reset.
        const int nameBank=9+slot*4, keyBank=6+slot*4;
        session.write(nameBank,0xec,QByteArray(16,char(0)));
        QThread::msleep(500);
        session.write(nameBank,0xec,{});
        const QStringList defaults{
            "03000100","03000400","03000200","08000500","08000600","03001000",
            "03000800","03001000","03000800","ffffffff","ffffffff","ffffffff",
            "ffffffff","0a000000","03002000"
        };
        if(session.activeSlot()==slot) throw std::runtime_error("The device selected a slot during deletion. Refresh the device.");
        for(int i=0;i<defaults.size();++i)
            session.write(keyBank,i*4,QByteArray::fromHex(defaults[i].toLatin1()));
        for(int attempt=0;attempt<5;++attempt) {
            QThread::msleep(attempt==0?500:200);
            if(session.names().value(slot).isEmpty()) return readResult(session);
        }
        throw std::runtime_error("The device did not confirm profile deletion.");
    } catch(const std::exception &e) {
        auto result=read(device);
        result.error=QString::fromUtf8(e.what());
        return result;
    }
}

QVariantMap RapooBackend::advancedDefaults() const {
    // TuxClicker's conservative starting values, applied only to this page.
    // The firmware offers a whole-device factory reset, not an advanced-only one.
    return {{"motionSync",false},{"angleSnap",false},{"ripple",false},{"glass",false},
            {"lod",4},{"sensorAngle",0},{"scanRate",1000},{"debounce",4},
            {"releaseDebounce",4},{"sleep",5},{"wireless",0},{"communication",0},
            {"lowBatteryLed",true}};
}

Result RapooBackend::bindProfileCycle(const Device &device, const QString &button) const {
    try {
        const auto capabilities = buttons();
        auto binding = std::find_if(capabilities.begin(),capabilities.end(),[&](const ButtonCapability &item){
            return item.key==button && item.writable;
        });
        if (binding == capabilities.end()) throw std::runtime_error("Select a remappable mouse button.");
        const int index = button.mid(6).toInt()-1;
        if (index < 1 || index >= int(buttonAddresses.size())) throw std::runtime_error("Invalid profile switch button.");
        Session session(device);
        const auto names = session.names();
        const auto action = QByteArray::fromHex("0a000200");
        QList<int> changes;
        // Validate the selected button in every occupied slot before writing.
        for (int slot=0; slot<names.size(); ++slot) {
            if (names[slot].isEmpty()) continue;
            const auto current = session.read(6+slot*4,buttonAddresses[index],4);
            if (byte(current)==0xff) throw std::runtime_error("That button is unavailable in one of the onboard profiles.");
            if (current != action) changes.append(slot);
        }
        for (int slot:changes) {
            const int bank=6+slot*4;
            session.write(bank,buttonAddresses[index],action);
            if (session.read(bank,buttonAddresses[index],4)!=action)
                throw std::runtime_error("The device could not confirm the profile switch binding.");
        }
        return readResult(session);
    } catch (const std::exception &e) {
        auto result=read(device);
        result.error=QString::fromUtf8(e.what());
        return result;
    }
}

QList<Choice> RapooBackend::pollingRates() const {
    QList<Choice> choices;
    for (int rate : rates) choices.append({QString("%1 Hz").arg(rate), rate});
    return choices;
}

QList<Choice> RapooBackend::performanceModes(int polling) const {
    QList<Choice> choices;
    if (polling <= 1000) choices.append({"Balanced", 1});
    if (polling >= 500 && polling <= 2000) choices.append({"High performance", 2});
    if (polling >= 1000) choices.append({"Sport", 4});
    if (polling >= 1000) choices.append({"Overclock", 5});
    return choices;
}

QList<Setting> RapooBackend::advanced() const {
    QList<Choice> scans, levels;
    for (int rate : scanRates) scans.append({QString("%1 Hz").arg(rate), rate});
    for (int level = 1; level <= 11; ++level)
        levels.append({QString("%1 mm").arg((level + 6) / 10.0, 0, 'f', 1), level});
    return {
        toggle("motionSync", "Motion Sync", "Synchronizes sensor readings with USB reports for more consistent motion timing; may slightly increase latency."),
        toggle("angleSnap", "Angle Snapping", "Linear correction smooths motion toward straight lines. It changes raw tracking and may be undesirable for precise aiming."),
        toggle("ripple", "Ripple Control", "Waveform correction reduces small sensor fluctuations, especially at high DPI. It may introduce smoothing."),
        toggle("glass", "Glass Mode", "Adjusts sensor tracking for glass or difficult surfaces."),
        select("lod", "Lift-off distance", "The height at which the sensor stops tracking when the mouse is lifted.", levels),
        number("sensorAngle", "Sensor angle", "Rotates the sensor coordinate axes to compensate for the way you hold the mouse.", -30, 30, "°"),
        select("scanRate", "Button scanning rate", "How often the firmware checks the physical switches. Higher rates can consume more power.", scans),
        number("debounce", "Press debounce", "Time used to filter switch bounce when a button is pressed. Very low values can cause accidental double-clicks.", 0, 32, " ms"),
        number("releaseDebounce", "Release debounce", "Time used to filter switch bounce when releasing a button.", 0, 32, " ms"),
        number("sleep", "Sleep timeout", "Minutes of inactivity before the mouse enters its power-saving sleep state.", 2, 120, " min"),
        select("wireless", "Wireless strategy", "Smart mode balances responsiveness and battery life. Full mode prioritizes the wireless link.", {{"Smart", 0}, {"Full", 1}}),
        select("communication", "Communication protocol", "Selects the device's wireless communication protocol. A change may briefly interrupt its connection.", {{"Efficient", 0}, {"Initial", 2}}),
        toggle("lowBatteryLed", "Low battery warning", "Uses the mouse's built-in LED to warn when battery power is low.")
    };
}

QList<ButtonCapability> RapooBackend::buttons() const {
    return {{"button1", "Left button", false, {0.28,0.18}}, {"button2", "Right button", true, {0.72,0.18}},
            {"button3", "Scroll click", true, {0.5,0.20}}, {"button4", "Forward button", true, {0.08,0.43}},
            {"button5", "Back button", true, {0.08,0.57}}, {"button7", "DPI +", true, {0.50,0.36}},
            {"button8", "DPI −", true, {0.50,0.42}}, {"button9", "Scroll up", true, {0.5,0.14}},
            {"button10", "Scroll down", true, {0.5,0.25}},
            {"button6", "Bottom / DIY", true, {0.62,0.35}, true}};
}

QList<Choice> RapooBackend::actions() const {
    using Kind=ChoiceKind;
    QList<Choice> choices{
        {"Left click","03000100",Kind::Action}, {"Right click","03000200",Kind::Action},
        {"Middle click","03000400",Kind::Action}, {"Back","03000800",Kind::Action},
        {"Forward","03001000",Kind::Action}, {"Play / pause","040000cd",Kind::Action},
        {"Stop media","040000b7",Kind::Action}, {"Next track","040000b5",Kind::Action},
        {"Previous track","040000b6",Kind::Action}, {"Volume up","040000e9",Kind::Action},
        {"Volume down","040000ea",Kind::Action}, {"Mute","040000e2",Kind::Action},
        {"DPI cycle up","08000300",Kind::Device}, {"DPI cycle down","08000400",Kind::Device},
        {"DPI +","08000500",Kind::Device}, {"DPI −","08000600",Kind::Device},
        {"Switch profile (cycle)","0a000200",Kind::Device}, {"Disabled","03000700",Kind::Device},
        {"None","03000000",Kind::Device}
    };
    auto key=[&](const QString &label,int usage,int qtKey=0,bool keypad=false) {
        choices.append({label,QString::fromLatin1(Session::bytes({0,0,usage,0}).toHex()),Kind::Keyboard,qtKey,keypad});
    };
    key("Esc",0x29,Qt::Key_Escape);
    for(int i=0;i<12;++i)key(QString("F%1").arg(i+1),0x3a+i,Qt::Key_F1+i);
    for(int i=0;i<12;++i)key(QString("F%1").arg(i+13),0x68+i,Qt::Key_F13+i);
    key("`",0x35,Qt::Key_QuoteLeft);
    for(int i=0;i<10;++i)key(QString::number((i+1)%10),0x1e + i,Qt::Key_0+(i+1)%10);
    key("-",0x2d,Qt::Key_Minus);key("=",0x2e,Qt::Key_Equal);key("Backspace",0x2a,Qt::Key_Backspace);
    key("Tab",0x2b,Qt::Key_Tab);
    for(QChar letter:QString("QWERTYUIOP"))key(QString(letter),4+letter.unicode()-'A',letter.unicode());
    key("[",0x2f,Qt::Key_BracketLeft);key("]",0x30,Qt::Key_BracketRight);key("\\",0x31,Qt::Key_Backslash);
    key("Caps Lock",0x39,Qt::Key_CapsLock);
    for(QChar letter:QString("ASDFGHJKL"))key(QString(letter),4+letter.unicode()-'A',letter.unicode());
    key(";",0x33,Qt::Key_Semicolon);key("'",0x34,Qt::Key_Apostrophe);key("Enter",0x28,Qt::Key_Return);
    key("L Shift",0xe1,Qt::Key_Shift);
    for(QChar letter:QString("ZXCVBNM"))key(QString(letter),4+letter.unicode()-'A',letter.unicode());
    key(",",0x36,Qt::Key_Comma);key(".",0x37,Qt::Key_Period);key("/",0x38,Qt::Key_Slash);key("R Shift",0xe5);
    key("L Ctrl",0xe0,Qt::Key_Control);key("L Super",0xe3,Qt::Key_Meta);
    key("L Alt",0xe2,Qt::Key_Alt);key("Space",0x2c,Qt::Key_Space);key("R Alt",0xe6,Qt::Key_AltGr);
    key("R Super",0xe7);key("Menu",0x65,Qt::Key_Menu);key("R Ctrl",0xe4);
    key("Print Screen",0x46,Qt::Key_Print);key("Scroll Lock",0x47,Qt::Key_ScrollLock);key("Pause",0x48,Qt::Key_Pause);
    key("Insert",0x49,Qt::Key_Insert);key("Home",0x4a,Qt::Key_Home);key("Page Up",0x4b,Qt::Key_PageUp);
    key("Delete",0x4c,Qt::Key_Delete);key("End",0x4d,Qt::Key_End);key("Page Down",0x4e,Qt::Key_PageDown);
    key("Right",0x4f,Qt::Key_Right);key("Left",0x50,Qt::Key_Left);key("Down",0x51,Qt::Key_Down);key("Up",0x52,Qt::Key_Up);
    key("Num Lock",0x53,Qt::Key_NumLock);
    key("Num /",0x54,Qt::Key_Slash,true);key("Num *",0x55,Qt::Key_Asterisk,true);
    key("Num -",0x56,Qt::Key_Minus,true);key("Num +",0x57,Qt::Key_Plus,true);
    key("Num Enter",0x58,Qt::Key_Enter,true);
    for(int i=1;i<=9;++i)key(QString("Num %1").arg(i),0x58+i,Qt::Key_0+i,true);
    key("Num 0",0x62,Qt::Key_0,true);key("Num .",0x63,Qt::Key_Period,true);
    key("Num =",0x67,Qt::Key_Equal,true);
    key("Num ,",0x85,Qt::Key_Comma,true);
    key("Num ±",0xd7);
    key("ISO \\",0x64);key("Non-US #",0x32);
    for(int i=0;i<9;++i)key(QString("Intl %1").arg(i+1),0x87+i);
    for(int i=0;i<9;++i)key(QString("Lang %1").arg(i+1),0x90+i);
    return choices;
}
