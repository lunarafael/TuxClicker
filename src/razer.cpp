// SPDX-License-Identifier: GPL-2.0-only
// OpenRazer razermouse_driver.c / razerchromacommon.c and ClickSync's
// protocol_api_razer.js. The Naga X uses interface 3 and a distinct DPI TX.
#include "usb_mice.h"

namespace mouse {
namespace {
char checksum(const QByteArray &packet) {
    char c = 0;
    for (int i = 2; i < 88; ++i)
        c ^= packet[i];
    return c;
}

QByteArray query(Transport &io, int group, int command, int length, const QByteArray &args = {},
                 int tx = 0x1f) {
    auto packet = bytes({0, tx, 0, 0, 0, length, group, command}) + args;
    require(args.size() <= length && length <= 80);
    packet = packet.leftJustified(90, 0);
    packet[88] = checksum(packet);
    io.send(bytes({0}) + packet);
    for (int attempt = 0; attempt < 4; ++attempt) {
        io.wait(10);
        auto reply = io.feature(0, 90);
        require(reply.size() == 90);
        if (byte(reply, 0) == 1) continue;
        require(byte(reply, 0) == 2 && reply.mid(2, 2) == packet.mid(2, 2) &&
                    reply.mid(6, 2) == packet.mid(6, 2) && byte(reply, 5) <= 80 &&
                    reply[88] == checksum(reply),
                "Invalid Razer reply. Wake the mouse and close other configuration tools.");
        return reply.mid(8, 80);
    }
    throw std::runtime_error("Razer device is busy.");
}
} // namespace

Result razer(Transport &io, const Device &device, const QVariantMap &patch) {
    Result result;
    const bool naga = device.product == 0x96;
    const bool fast = device.product == 0xb3 || device.product == 0xc1 || device.product == 0xc3 ||
                      device.product == 0xe5 || device.product == 0xe6;
    const bool reading = patch.isEmpty();
    if (reading || patch.contains("dpiX")) {
        const int tx = naga ? 0xff : 0x1f;
        const auto data = query(io, 4, 0x86, 38, bytes({1}), tx);
        int count = byte(data, 2);
        require(count >= 1 && count <= 5 && byte(data, 0) == 1);
        const int firstId = byte(data, 3);
        require(firstId <= 1);
        QVariantList x, y;
        for (int i = 0; i < count; ++i) {
            require(byte(data, 3 + i * 7) == firstId + i);
            x.append(big16(data, 4 + i * 7));
            y.append(big16(data, 6 + i * 7));
        }
        // OpenRazer numbers active stages from one on Naga X. Vipers
        // reference the ID in each entry, which may start at zero.
        const int base = naga ? 1 : firstId;
        stages(result, x, y, byte(data, 1) - base);
        if (!reading) {
            x = patch.value("dpiX").toList();
            y = patch.value("dpiY").toList();
            auto payload = bytes({1, base + patch.value("dpiIndex").toInt(), int(x.size())});
            for (int i = 0; i < x.size(); ++i) {
                payload.append(char(i + (naga ? 0 : firstId)));
                append16(payload, x[i].toInt());
                append16(payload, y[i].toInt());
                append16(payload, 0);
            }
            query(io, 4, 6, naga ? 38 : int(payload.size()), payload, tx);
        }
    }
    if (reading) {
        auto data = query(io, 0, fast ? 0xc0 : 0x85, 1);
        int divisor = byte(data, fast ? 1 : 0);
        require(divisor > 0);
        result.values["polling"] = (fast ? 8000 : 1000) / divisor;
    } else if (patch.contains("polling")) {
        int hz = patch.value("polling").toInt();
        if (fast) {
            for (int bank : {0, 1})
                query(io, 0, 0x40, 2, bytes({bank, 8000 / hz}));
        } else
            query(io, 0, 5, 1, bytes({1000 / hz}));
    }
    if (naga) {
        for (int led : {1, 0x11}) {
            const QString key = led == 1 ? "wheelLight" : "sideLight";
            if (reading) {
                try {
                    auto reply = query(io, 0x0f, 0x84, 3, bytes({1, led}));
                    if (byte(reply, 1) == led) result.values[key] = qRound(byte(reply, 2) * 100.0 / 255);
                } catch (const std::runtime_error &) { /* Optional lighting zone. */
                }
            } else if (patch.contains(key)) {
                query(io, 0x0f, 4, 3, bytes({1, led, qRound(patch.value(key).toInt() * 2.55)}));
            }
        }
    } else if (reading) {
        try {
            result.battery = qRound(byte(query(io, 7, 0x80, 2), 1) * 100.0 / 255);
        } catch (const std::runtime_error &) { /* Not all receivers report charge. */
        }
    }
    return result;
}
} // namespace mouse
