#include "usb_mice.h"
#include <QCoreApplication>
#include <QFile>
#include <functional>
#include <iostream>

using namespace mouse;
#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) throw std::logic_error("Failed: " #condition);                                     \
    } while (false)
namespace {
struct Fake final : Transport {
    QByteArray last;
    int calls = 0;
    std::function<QByteArray(QByteArray)> respond;
    std::function<void(QByteArray)> onSend;
    void send(const QByteArray &packet, bool) override {
        ++calls;
        last = packet;
        if (onSend) onSend(packet);
    }
    QByteArray feature(int id, int n) override {
        CHECK(id == byte(last, 0));
        auto data = respond(last.mid(1));
        CHECK(data.size() == n);
        return data;
    }
    QByteArray input(int) override { return respond(last); }
    void wait(int) override {}
};

Device identify(int vendor, int product, int iface, const char *descriptor = "0501", QString name = {}) {
    Device d{{}, "test", name, {}, {}, vendor, product};
    CHECK(matchUsbMouse(d, iface, QByteArray::fromHex(descriptor)));
    CHECK(usbMouseBackend(d));
    const auto path = usbMouseImage(d);
    CHECK(path.isEmpty() || QFile::exists(path));
    return d;
}

template <typename Func> void rejected(Func func) {
    try {
        func();
    } catch (const std::runtime_error &) {
        return;
    }
    throw std::logic_error("Expected rejection");
}

QVariantMap dpi(int value) {
    return {{"dpiX", QVariantList{value}}, {"dpiY", QVariantList{value}}, {"dpiIndex", 0}};
}

void discovery() {
    for (int pid : {0x96, 0xb3, 0xb6, 0xb7, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xe5, 0xe6}) {
        const int iface = (pid == 0x96 || pid >= 0xe5) ? 3 : 0;
        auto d = identify(0x1532, pid, iface);
        CHECK(!matchUsbMouse(d, 1, "x"));
    }
    for (int vid : {0x373b, 0x3710, 0x3554}) {
        auto d = identify(vid, 0x1234, 2, "0602ff0902a1018508");
        CHECK(!matchUsbMouse(d, 2, QByteArray::fromHex("05010902a1018508")));
    }
    auto d = identify(0x093a, 0xeb02, 1, "85038506", "Ninjutso Sora V3");
    d.name = "Unrelated";
    CHECK(!matchUsbMouse(d, 1, QByteArray::fromHex("85038506")));
    for (auto model : {"PRO X SUPERLIGHT 2", "PRO X SUPERLIGHT 2 DEX", "PRO X SUPERLIGHT 2C", "PRO 2 MOUSE",
                       "PRO X2 SUPERSTRIIKE"}) {
        d = identify(0x046d, 0xc54d, 2, "0600ff09028511", model);
        CHECK(!usbMouseImage(d).isEmpty());
    }
    CHECK(logitechModel("Logitech Keyboard").isEmpty());
    CHECK(!matchUsbMouse(d, 0, QByteArray::fromHex("05010902")));
}

void razerTest() {
    Fake io;
    auto d = identify(0x1532, 0x96, 3);
    CHECK(usbMouseImage(d) == ":/mice/naga-x.png");
    CHECK(usbMouseBackend(d)->advanced().size() == 2);
    CHECK(usbMouseBackend(d)->buttons().isEmpty());
    for (auto invalid : {dpi(18050), QVariantMap{{"polling", 8000}}, QVariantMap{{"motionSync", true}},
                         QVariantMap{{"wheelLight", -5}}, QVariantMap{{"dpiX", QVariantList{500}}}})
        rejected([&] { transact(io, d, invalid); });
    CHECK(!io.calls);
    int writes = 0;
    auto table = QByteArray::fromHex("0102020101900190000002032003200000");
    int rate = 1, wheel = 255, side = 128;
    bool corrupt = false;
    auto crc = [](QByteArray data) {
        char c = 0;
        for (int i = 2; i < 88; i++)
            c ^= data[i];
        return c;
    };
    io.respond = [&](QByteArray p) {
        CHECK(p.size() == 90 && crc(p) == p[88]);
        int command = big16(p, 6);
        CHECK(byte(p, 1) == ((byte(p, 6) == 4 && d.product == 0x96) ? 0xff : 0x1f));
        if (!(command & 0x80)) ++writes;
        switch (command) {
        case 0x486:
            CHECK(byte(p, 5) == 38);
            p.replace(8, table.size(), table);
            break;
        case 0x406:
            CHECK(p.mid(8, 10).toHex() == "01010100064006400000");
            table = p.mid(8, 10);
            break;
        case 0x85:
            p[8] = char(rate);
            break;
        case 5:
            rate = byte(p, 8);
            break;
        case 0xf84:
            p[10] = char(byte(p, 9) == 1 ? wheel : side);
            break;
        case 0xf04:
            (byte(p, 9) == 1 ? wheel : side) = byte(p, 10);
            break;
        case 0xc0:
            p[9] = 2;
            break;
        case 0x780:
            p[9] = char(204);
            break;
        default:
            throw std::logic_error("Unexpected Razer command");
        }
        p[0] = 2;
        p[88] = crc(p) ^ int(corrupt);
        return p;
    };
    auto r = transact(io, d);
    CHECK(writes == 0 && r.values.value("dpiIndex") == 1 && r.values.value("sideLight") == 50 &&
          r.battery == -1);
    auto patch = dpi(1600);
    patch["wheelLight"] = 20;
    patch["sideLight"] = 100;
    patch["polling"] = 500;
    r = transact(io, d, patch);
    CHECK(r.error.isEmpty() && writes == 4 && wheel == 51 && side == 255 && rate == 2);
    CHECK(transact(io, d, patch).error.isEmpty() && writes == 4);
    corrupt = true;
    rejected([&] { transact(io, d, patch); });
    CHECK(writes == 4);
    corrupt = false;
    d = identify(0x1532, 0xc1, 0);
    table = QByteArray::fromHex("01010101032003200000");
    r = transact(io, d);
    CHECK(r.values["polling"] == 4000 && r.battery == 80 && !r.values.contains("wheelLight"));
}

void atkTest() {
    Fake io;
    auto d = identify(0x373b, 1, 1, "0602ff0902a1018508");
    auto sys = QByteArray::fromHex("015401540055");
    auto stage = QByteArray::fromHex("4f4f00b7");
    auto sum = [](QByteArray b) {
        int n = 0;
        for (unsigned char c : b)
            n += c;
        return n & 255;
    };
    io.onSend = [&](QByteArray p) {
        CHECK(p.size() == 17 && sum(p.mid(1)) == 0x4d);
        if (byte(p, 1) == 7) {
            int addr = big16(p, 3);
            if (addr == 12)
                stage = p.mid(6, 4);
            else
                sys.replace(addr, 2, p.mid(6, 2));
        }
    };
    io.respond = [&](QByteArray p) {
        auto data = big16(p, 3) == 0 ? sys : stage;
        p.replace(6, data.size(), data);
        p[16] = char(0x4d - sum(p.mid(1, 15)));
        return p;
    };
    CHECK(transact(io, d).values["dpiX"].toList().first() == 800);
    for (int val : {400, 10000, 10050, 30000, 42000})
        CHECK(transact(io, d, dpi(val)).error.isEmpty());
    CHECK(transact(io, d, {{"polling", 8000}}).error.isEmpty());
    CHECK(byte(sys, 0) == 64);
    rejected([&] { transact(io, d, dpi(30105)); });
}

void soraTest() {
    auto d = identify(0x093a, 0xeb02, 2, "85038506", "Ninjutso Sora V3");
    Fake io;
    bool session = false;
    int value = 800, rate = 1;
    io.onSend = [&](QByteArray p) {
        if (byte(p, 0) == 3) {
            CHECK(p.size() == 64);
            session = byte(p, 1) == 0x1b;
            return;
        }
        CHECK(p.size() == 16 && byte(p, 0) == 6);
        if (byte(p, 1) == 3) {
            CHECK(session && byte(p, 7) == 2);
            value = byte(p, 9) + 256 * byte(p, 10);
        }
        if (byte(p, 1) == 5) rate = byte(p, 8);
    };
    io.respond = [&](QByteArray p) {
        int cmd = byte(p, 0);
        QMap<int, int> values{{16, 2}, {18, 70}, {6, rate}, {0x1e, 1}, {0x1c, 0}, {4, value}};
        CHECK(values.contains(cmd));
        p[5] = cmd == 4 ? 3 : 1;
        p[7] = char(values[cmd]);
        p[8] = char(values[cmd] >> 8);
        return p;
    };
    auto r = transact(io, d, dpi(2000));
    CHECK(r.error.isEmpty() && r.battery == 70 && !session && value == 2000);
    CHECK(transact(io, d, {{"polling", 4000}}).error.isEmpty() && rate == 3);
}

void koTest() {
    auto d = identify(0x373e, 0x6b, 1, "9540b102");
    Fake io;
    int rate = 1;
    auto stage = QByteArray::fromHex("010103200320");
    io.respond = [&](QByteArray p) {
        CHECK(p.size() == 64 && byte(p, 2) == 2);
        p[0] = 2;
        switch (byte(p, 5)) {
        case 0x85:
            p[6] = 1;
            break;
        case 0x80:
            p[7] = char(rate);
            break;
        case 0x81:
            p.replace(6, 6, stage);
            break;
        case 0x82:
            p[7] = 1;
            break;
        case 0x83:
            p[7] = 55;
            break;
        case 0:
            rate = byte(p, 7);
            break;
        case 1:
            stage = p.mid(6, 6);
            break;
        case 2:
            break;
        default:
            throw std::logic_error("Unexpected KO-ONE command");
        }
        return p;
    };
    auto r = transact(io, d, dpi(3200));
    CHECK(r.error.isEmpty() && r.battery == 55);
    CHECK(transact(io, d, {{"polling", 8000}}).error.isEmpty() && rate == 128);
}

void logitechTest() {
    auto d = identify(0x046d, 0xc54d, 2, "0600ff09028511");
    Fake io;
    int mode = 2, rate = 3, stage = 0, sensitivity = 800;
    QByteArray name = "PRO X SUPERLIGHT 2";
    io.respond = [&](QByteArray p) {
        CHECK(byte(p, 1) == 1);
        int f = byte(p, 2), fn = byte(p, 3) >> 4;
        QByteArray data;
        if (!f) {
            const QMap<int, int> features{{5, 3}, {0x8100, 13}, {0x2202, 9}, {0x8061, 12}, {0x1004, 6}};
            data = bytes({features.value(big16(p, 4))});
        } else if (f == 3)
            data = fn ? name.mid(byte(p, 4), 16) : bytes({int(name.size())});
        else if (f == 6)
            data = bytes({75});
        else if (f == 9) {
            if (fn == 1) data = bytes({0, 0, 3});
            if (fn == 5)
                data =
                    bytes({0, sensitivity >> 8, sensitivity, 0, 0, sensitivity >> 8, sensitivity, 0, 0, 1});
            if (fn == 6) {
                CHECK(byte(p, 9) == 1);
                sensitivity = big16(p, 5);
            }
        } else if (f == 12) {
            if (fn == 1) data = bytes({0, 15});
            if (fn == 2) data = bytes({rate});
            if (fn == 3) rate = byte(p, 4);
        } else if (f == 13) {
            switch (fn) {
            case 0:
                data = bytes({1, 6});
                break;
            case 2:
                data = bytes({mode});
                break;
            case 4:
                data = bytes({0, 1});
                break;
            case 5:
                if (!byte(p, 7)) data = QByteArray::fromHex("0303000020032003024006400602");
                break;
            case 11:
                data = bytes({stage});
                break;
            case 12:
                stage = byte(p, 4);
                break;
            default:
                throw std::logic_error("Unexpected profile command");
            }
        }
        return bytes({17, 1, f, byte(p, 3)}) + data.leftJustified(16, 0);
    };
    auto r = transact(io, d, dpi(1600));
    CHECK(r.error.isEmpty() && r.model == "Logitech PRO X SUPERLIGHT 2" && sensitivity == 1600 &&
          r.battery == 75);
    rejected([&] { transact(io, d, {{"polling", 8000}}); });
    CHECK(rate == 3);
    CHECK(transact(io, d, {{"polling", 500}}).error.isEmpty() && rate == 2);
    name = "PRO X2 SUPERSTRIIKE";
    rejected([&] { transact(io, d, dpi(800)); });
    mode = 1;
    r = transact(io, d);
    CHECK(r.onboardStages && r.values["dpiX"].toList().size() == 2);
    r.values.remove("polling");
    r.values["dpiIndex"] = 1;
    CHECK(transact(io, d, r.values).error.isEmpty() && stage == 1);
    rejected([&] { transact(io, d, dpi(800)); });
    name = "Keyboard";
    rejected([&] { transact(io, d, {{"polling", 125}}); });
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        discovery();
        razerTest();
        atkTest();
        soraTest();
        koTest();
        logitechTest();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
