// SPDX-License-Identifier: GPL-2.0-only
// Native subset of ClickSync protocol_api_{atk,ninjutso,crdrkao}.js
#include "usb_mice.h"
#include <QElapsedTimer>

namespace mouse {
namespace {
int sum(const QByteArray &data) {
    int s = 0;
    for (unsigned char v : data)
        s += v;
    return s & 255;
}
QByteArray pair(int n) {
    return bytes({n, 0x55 - n});
}

QByteArray reg(Transport &io, int address, int size, const QByteArray &data = {}) {
    const bool read = data.isEmpty();
    auto request = bytes({8, read ? 8 : 7, 0, address >> 8, address, size}) + data;
    request = request.leftJustified(16, 0);
    request.append(char(0x4d - sum(request.mid(1))));
    io.send(request, false);
    if (!read) {
        io.wait(15);
        return {};
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 500) {
        auto reply = io.input(qMax(1, 500 - int(timer.elapsed())));
        if (reply.size() != 17 || byte(reply, 0) != 8 || (byte(reply, 1) != 8 && byte(reply, 1) != 7) ||
            big16(reply, 3) != address || byte(reply, 5) != size)
            continue;
        require(sum(reply.mid(1)) == 0x4d, "ATK checksum mismatch.");
        io.wait(20);
        return reply.mid(6, size);
    }
    throw std::runtime_error("No matching ATK reply.");
}

int decodeAxis(int low, int mode) {
    int raw = ((mode >> 2) << 8) | low;
    return ((mode & 2) ? 10050 + raw * 50 : (raw + 1) * 10) * ((mode & 1) ? 2 : 1);
}
int encodeAxis(int value) {
    int scale = value > 30000;
    int dpi = value / (scale + 1);
    int raw = dpi > 10000 ? (dpi - 10050) / 50 : dpi / 10 - 1;
    int mode = (raw >> 8) * 4 + (dpi > 10000 ? 2 : 0) + scale;
    require(decodeAxis(raw & 255, mode) == value,
            "Use 50 DPI steps above 10,000 and 100 DPI steps above 30,000.");
    return (mode << 8) | (raw & 255);
}

const QMap<int, int> atkRates{{8, 125}, {4, 250}, {2, 500}, {1, 1000}, {16, 2000}, {32, 4000}, {64, 8000}};
const QMap<int, int> soraRates{{1, 1000}, {2, 2000}, {3, 4000}, {4, 8000}};
const QMap<int, int> koRates{{8, 125}, {4, 250}, {2, 500}, {1, 1000}, {32, 2000}, {64, 4000}, {128, 8000}};
} // namespace

Result atk(Transport &io, const Device &, const QVariantMap &patch) {
    Result r;
    if (patch.isEmpty()) {
        auto sys = reg(io, 0, 6);
        for (int i = 0; i < 6; i += 2)
            require(sum(sys.mid(i, 2)) == 0x55);
        int count = byte(sys, 2);
        require(count >= 1 && count <= 6);
        r.values["polling"] = atkRates.value(byte(sys, 0));
        QVariantList x, y;
        for (int i = 0; i < count; ++i) {
            auto word = reg(io, 12 + 4 * i, 4);
            require(sum(word) == 0x55);
            x.append(decodeAxis(byte(word, 0), byte(word, 2) & 15));
            y.append(decodeAxis(byte(word, 1), byte(word, 2) >> 4));
        }
        stages(r, x, y, byte(sys, 4));
        return r;
    }
    auto x = patch.value("dpiX").toList(), y = patch.value("dpiY").toList();
    QByteArray table;
    for (int i = 0; i < x.size(); ++i) {
        int a = encodeAxis(x[i].toInt()), b = encodeAxis(y[i].toInt());
        auto word = bytes({a, b, (a >> 8) | (b >> 4 & 0xf0)});
        table += word + char(0x55 - sum(word));
    }
    // Do not overwrite inactive stages when the count is odd.
    for (int i = 0; i < table.size(); i += 8) {
        auto data = table.mid(i, 8);
        reg(io, 12 + i, data.size(), data);
    }
    if (!x.isEmpty()) {
        reg(io, 2, 2, pair(x.size()));
        reg(io, 4, 2, pair(patch.value("dpiIndex").toInt()));
    }
    if (patch.contains("polling")) reg(io, 0, 2, pair(atkRates.key(patch.value("polling").toInt())));
    return r;
}

Result sora(Transport &io, const Device &, const QVariantMap &patch) {
    Result r;
    int profile = 0;
    auto send = [&](int cmd, const QByteArray &args) {
        const int slot = (cmd == 0x10 || cmd == 0x12) ? 0 : profile;
        io.send((bytes({6, cmd, 0, 0, 1, 0, int(args.size()), slot}) + args).leftJustified(16, 0));
        io.wait(15);
    };
    auto read = [&](int cmd, const QByteArray &args = QByteArray()) {
        send(cmd, args);
        for (int attempt = 0; attempt < 4; ++attempt) {
            auto response = io.feature(6, 15);
            if (byte(response, 0) == cmd && byte(response, 5) <= 8)
                return response.mid(7, byte(response, 5) ? byte(response, 5) : 8);
            io.wait(15);
        }
        throw std::runtime_error("Unexpected Sora V3 response.");
    };
    profile = byte(read(0x10), 0);
    if (patch.isEmpty()) {
        r.values["polling"] = soraRates.value(byte(read(6), 0));
        const int count = byte(read(0x1e), 0);
        require(count >= 1 && count <= 4);
        const int index = byte(read(0x1c), 0);
        QVariantList x;
        for (int i = 0; i < count; ++i) {
            auto value = read(4, bytes({i}));
            x.append(byte(value, 0) + 256 * byte(value, 1));
        }
        stages(r, x, x, index);
        try {
            int pct = byte(read(0x12), 0);
            if (pct <= 100) r.battery = pct;
        } catch (const std::runtime_error &) {
        }
        return r;
    }
    if (patch.contains("dpiX")) {
        auto x = patch.value("dpiX").toList();
        require(x == patch.value("dpiY").toList(), "Sora V3 uses one DPI value per stage.");
        // Firmware configuration session brackets DPI table writes only.
        auto session = [&](int cmd) {
            io.send(bytes({3, cmd, cmd - 1, 0, 0, 1}).leftJustified(64, 0));
            io.wait(12);
        };
        session(0x1b);
        try {
            send(0x1d, bytes({int(x.size())}));
            send(0x1b, bytes({patch.value("dpiIndex").toInt()}));
            for (int i = 0; i < x.size(); ++i) {
                int value = x[i].toInt();
                send(3, bytes({i, value, value >> 8, 0}));
            }
        } catch (...) {
            session(0x1c);
            throw;
        }
        session(0x1c);
    }
    if (patch.contains("polling")) send(5, bytes({soraRates.key(patch.value("polling").toInt())}));
    return r;
}

Result koOne(Transport &io, const Device &, const QVariantMap &patch) {
    Result r;
    auto query = [&](int group, int cmd, int size, const QByteArray &args = QByteArray{}) {
        io.send((bytes({0, 0, 0, 2, size, group, cmd}) + args).leftJustified(65, 0));
        for (int retry = 0; retry < 6; ++retry) {
            io.wait(20);
            auto reply = io.feature(0, 64);
            const int offset = byte(reply, 5) == cmd ? 0 : 1;
            const int status = byte(reply, offset);
            if ((status == 0xa1 || status == 2) && byte(reply, 5 + offset) == cmd &&
                byte(reply, 4 + offset) == group)
                return reply.mid(6 + offset);
        }
        throw std::runtime_error("KO-ONE did not confirm the command.");
    };
    int profile = byte(query(0, 0x85, 1), 0);
    require(profile >= 1 && profile <= 3);
    if (patch.isEmpty()) {
        auto rate = byte(query(1, 0x80, 2, bytes({profile})), 1);
        r.values["polling"] = rate == 16 ? 1000 : koRates.value(rate);
        auto data = query(1, 0x81, 10, bytes({profile, 5}));
        int count = byte(data, 1);
        require(count >= 1 && count <= 5);
        QVariantList x, y;
        for (int i = 0; i < count; ++i) {
            x.append(big16(data, 2 + i * 4));
            y.append(big16(data, 4 + i * 4));
        }
        stages(r, x, y, byte(query(1, 0x82, 2, bytes({profile})), 1) - 1);
        try {
            int pct = byte(query(0, 0x83, 2), 1);
            r.battery = pct <= 100 ? pct : qRound(100.0 * pct / 255);
        } catch (const std::runtime_error &) {
        }
        return r;
    }
    if (patch.contains("dpiX")) {
        auto x = patch.value("dpiX").toList(), y = patch.value("dpiY").toList();
        auto args = bytes({profile, int(x.size())});
        for (int i = 0; i < 5; ++i) {
            append16(args, x.value(i, x.last()).toInt());
            append16(args, y.value(i, y.last()).toInt());
        }
        query(1, 1, 26, args);
        query(1, 2, 2, bytes({profile, patch.value("dpiIndex").toInt() + 1}));
    }
    if (patch.contains("polling"))
        query(1, 0, 2, bytes({profile, koRates.key(patch.value("polling").toInt())}));
    return r;
}
} // namespace mouse
