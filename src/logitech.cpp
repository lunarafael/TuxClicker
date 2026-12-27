// SPDX-License-Identifier: GPL-2.0-only
// HID++ 2.0 features from ClickSync, Solaar and libratbag. Never change
// onboard/host mode or overwrite a flash sector to apply a live setting.
#include "usb_mice.h"
#include <QElapsedTimer>

namespace mouse {
QString logitechModel(QString name) {
    name = name.toUpper().simplified();
    if (name.contains("SUPERSTRIKE") || name.contains("SUPERSTRIIKE")) return "Logitech PRO X2 SUPERSTRIKE";
    if (name.contains("PRO 2 LIGHTSPEED") || name.contains("PRO 2 MOUSE")) return "Logitech PRO 2 LIGHTSPEED";
    if (name.contains("SUPERLIGHT 2") || name.contains("SUPERLIGHT2") || name.contains("PRO X 2 DEX")) {
        if (name.contains("DEX")) return "Logitech PRO X SUPERLIGHT 2 DEX";
        if (name.contains("2C")) return "Logitech PRO X SUPERLIGHT 2C";
        return "Logitech PRO X SUPERLIGHT 2";
    }
    return {};
}

namespace {
class Hidpp {
    Transport &io;
    int target;

  public:
    Hidpp(Transport &io, int target) : io(io), target(target) {}
    QByteArray request(int feature, int fn, const QByteArray &args = {}) {
        // Use a nonzero software ID to ignore unrelated device events.
        const int command = (fn << 4) | 0x0d;
        const bool large = args.size() > 3;
        auto packet = bytes({large ? 0x11 : 0x10, target, feature, command}) + args;
        io.send(packet.leftJustified(large ? 20 : 7, 0), false);
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 600) {
            auto reply = io.input(qMax(1, 600 - int(timer.elapsed())));
            if (reply.size() < 7 || byte(reply, 1) != target) continue;
            if (byte(reply, 2) == 0xff && byte(reply, 3) == feature && byte(reply, 4) == command)
                throw std::runtime_error("HID++ command rejected by the mouse.");
            if (reply.mid(2, 2) != packet.mid(2, 2)) continue;
            if ((byte(reply, 0) == 0x10 && reply.size() == 7) ||
                (byte(reply, 0) == 0x11 && reply.size() == 20))
                return reply.mid(4);
        }
        throw std::runtime_error("Missing HID++ reply.");
    }
    int feature(int uuid) { return byte(request(0, 0, bytes({uuid >> 8, uuid})), 0); }
    QString model() {
        int index = feature(5);
        require(index > 0);
        const int length = byte(request(index, 0), 0);
        require(length > 0 && length <= 96);
        QByteArray name;
        while (name.size() < length)
            name += request(index, 1, bytes({int(name.size())}));
        return logitechModel(QString::fromUtf8(name.left(length)));
    }
};
} // namespace

Result logitech(Transport &io, const Device &d, const QVariantMap &patch) {
    Hidpp hid(io, d.connection == "Wireless" ? 1 : 0xff);
    Result r;
    r.model = hid.model();
    require(!r.model.isEmpty(), "This LIGHTSPEED receiver is not paired with a supported PRO mouse.");
    require(logitechModel(d.name).isEmpty() || d.name == r.model,
            "The paired mouse changed. Reconnect the receiver.");
    const int profiles = hid.feature(0x8100);
    const int mode = profiles ? byte(hid.request(profiles, 2), 0) : 2;
    require(mode == 1 || mode == 2);
    const bool reading = patch.isEmpty();
    if (mode == 1) {
        // Only interpret the known format 6 layout. Limit changes to
        // selecting an already programmed stage via feature 8100.
        auto info = hid.request(profiles, 0);
        require(byte(info, 0) == 1 && byte(info, 1) == 6, "Unsupported onboard profile format.");
        auto sector = hid.request(profiles, 4).left(2);
        auto header = hid.request(profiles, 5, sector + bytes({0, 0}));
        header += hid.request(profiles, 5, sector + bytes({0, 16}));
        require(header.size() == 32);
        QVariantList x, y;
        for (int i = 4; i < 29; i += 5) {
            int a = byte(header, i) + byte(header, i + 1) * 256,
                b = byte(header, i + 2) + byte(header, i + 3) * 256;
            if (!a) break;
            x.append(a);
            y.append(b ? b : a);
        }
        stages(r, x, y, byte(hid.request(profiles, 11), 0));
        r.onboardStages = true;
        const int rate = byte(header, d.connection == "Wireless" ? 0 : 1);
        require(rate <= 6);
        r.values["polling"] = 125 << rate;
        if (!reading) {
            require(!patch.contains("polling") && patch.value("dpiX").toList() == x &&
                        patch.value("dpiY").toList() == y,
                    "Only existing onboard DPI stages can be selected.");
            require(hid.request(profiles, 4).left(2) == sector, "Active profile changed.");
            hid.request(profiles, 12, bytes({patch.value("dpiIndex").toInt()}));
        }
    } else {
        const int dpi = hid.feature(0x2202), rate = hid.feature(0x8061);
        require(dpi || rate, "Extended HID++ settings unavailable.");
        r.readOnlyDpi = r.model.contains("SUPERSTRIKE");
        if (dpi && (reading || patch.contains("dpiX"))) {
            int flags = byte(hid.request(dpi, 1), 2);
            auto state = hid.request(dpi, 5);
            int x = big16(state, 1), y = big16(state, 5);
            if (!x) x = big16(state, 3);
            if (!y && (flags & 1)) y = big16(state, 7);
            stages(r, {x}, {(flags & 1) ? y : x}, 0);
            if (!reading) {
                require(!r.readOnlyDpi && patch.value("dpiX").toList().size() == 1,
                        "Live DPI setting unavailable.");
                auto args = bytes({0});
                append16(args, patch.value("dpiX").toList().first().toInt());
                append16(args, (flags & 1) ? patch.value("dpiY").toList().first().toInt() : 0);
                args.append(char((flags & 2) ? byte(state, 9) : 0));
                hid.request(dpi, 6, args);
            }
        }
        if (rate && (reading || patch.contains("polling"))) {
            int mask = big16(hid.request(rate, 1), 0);
            for (int i = 0; i <= 6; ++i)
                if (mask & (1 << i)) r.rates.append(125 << i);
            const int index = byte(hid.request(rate, 2), 0);
            require(index <= 6 && r.rates.contains(125 << index));
            r.values["polling"] = 125 << index;
            if (!reading) {
                const int hz = patch.value("polling").toInt();
                require(r.rates.contains(hz));
                int code = 0;
                while ((125 << code) != hz)
                    ++code;
                hid.request(rate, 3, bytes({code}));
            }
        }
    }
    if (reading) {
        try {
            int battery = hid.feature(0x1004);
            if (battery) {
                int pct = byte(hid.request(battery, 1), 0);
                if (pct <= 100) r.battery = pct;
            }
        } catch (const std::runtime_error &) {
        }
    }
    return r;
}
} // namespace mouse
