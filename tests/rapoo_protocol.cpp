// Emulates the known Rapoo 54L15 configuration interface. No hardware access.
#include "rapoo.h"
#include <hidapi/hidapi.h>
#include <QCoreApplication>
#include <QMap>
#include <cstring>
#include <iostream>

namespace {
QMap<int, QByteArray> registers;
QByteArray response;
bool includeReportId = false;
int writes = 0;

int address(int bank, int reg) { return (bank << 8) | reg; }

void put(int bank, int reg, const char *hex) {
    registers[address(bank, reg)] = QByteArray::fromHex(hex);
}

void reset() {
    registers.clear();
    writes = 0;
    put(1, 0x0c, "0000");
    put(1, 0x04, "00");
    for(int slot=0;slot<8;++slot) put(9+4*slot,0xec,"00");
    put(9,0xec,"4346473100");
    put(17,0xec,"46505300");
    put(8, 0x80, "01");
    put(8, 0xdf, "02");
    put(8, 0xe0, "04");
    put(8, 0x81, "03");
    put(8, 0x84, "04");
    put(8, 0x85, "01");
    put(8, 0xc3, "03");
    put(8, 0xc5, "00");
    put(8, 0xc4, "00");
    put(8, 0xc0, "04");
    put(8, 0xc1, "04");
    put(8, 0xc2, "05");
    put(8, 0xd8, "0001000f");
    put(0, 0x60, "00");
    put(8, 0x96, "01");
    put(8, 0x98, "01");
    put(8, 0x88, "90012003");
    put(8, 0xc8, "90012003");
    put(6, 0x00, "03000100");
    put(6, 0x08, "03000200");
    put(6, 0x04, "03000400");
    put(6, 0x14, "03001000");
    put(6, 0x18, "03000800");
    put(6, 0x34, "0a000200");
    put(6, 0x0c, "08000500");
    put(6, 0x10, "08000600");
    put(6, 0x24, "ffffffff");
    put(6, 0x28, "ffffffff");
    for(int i=0;i<15;++i)if(!registers.contains(address(6,i*4)))put(6,i*4,"ffffffff");
    const auto base=registers;
    for(auto it=base.cbegin();it!=base.cend();++it) {
        const int bank=it.key()>>8;
        if(bank==6 || bank==8) {
            registers[it.key()+0x400]=it.value();
            registers[it.key()+0x800]=it.value();
        }
    }
    put(16,0x88,"c0034006");
    put(16,0xc8,"c0034006");
}

bool check(bool condition, const char *message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}
}

extern "C" {
hid_device *hid_open_path(const char *) {
    static int fakeHandle;
    return reinterpret_cast<hid_device *>(&fakeHandle);
}

void hid_close(hid_device *) {}

hid_device_info *hid_get_device_info(hid_device *) {
    static hid_device_info info{};
    info.vendor_id = 0x24ae;
    info.product_id = 0x1416;
    return &info;
}

int hid_get_report_descriptor(hid_device *, unsigned char *buffer, size_t size) {
    auto descriptor = QByteArray::fromHex("0600ff090ea10185060600ff090fa1018508");
    if (size < size_t(descriptor.size())) return -1;
    std::memcpy(buffer, descriptor.constData(), descriptor.size());
    return descriptor.size();
}

int hid_write(hid_device *, const unsigned char *data, size_t size) {
    if (size != 33 || data[0] != 6 || data[1] != 0xa5) return -1;
    if (data[2] == 0xa3) return size; // handshake
    const int length = data[3];
    const int key = address(data[5], data[4]);
    if (length > 25 || !registers.contains(key) || (length==0 && (data[2]!=0xa5 || data[4]!=0xec))) return -1;
    if (data[2] == 0xa4) {
        response = QByteArray::fromHex("01000000") + registers[key].left(length).leftJustified(length, 0);
    } else if (data[2] == 0xa5) {
        registers[key] = QByteArray(reinterpret_cast<const char *>(data + 8), length);
        ++writes;
    } else return -1;
    return size;
}

int hid_get_feature_report(hid_device *, unsigned char *data, size_t size) {
    if (size != 33 || data[0] != 8) return -1;
    QByteArray out = includeReportId ? QByteArray(1, 8) + response : response;
    out = out.leftJustified(size, 0);
    std::memcpy(data, out.constData(), size);
    return size;
}

int hid_read_timeout(hid_device *, unsigned char *, size_t, int) { return 0; }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    RapooBackend backend;
    Device device{"rapoo", "/mock", "Mock Rapoo", "test", "USB", 0x24ae, 0x1416};
    reset();
    auto result = backend.read(device);
    bool ok = check(result.error.isEmpty(), "Reading ID-less feature reports failed")
        & check(result.values.value("dpiX").toList() == QVariantList{400, 800}, "DPI decoding failed")
        & check(writes == 0, "Reading unexpectedly wrote settings");
    includeReportId = true;
    result = backend.read(device);
    ok &= check(result.error.isEmpty() && result.values.value("polling") == 1000, "Reading numbered feature reports failed");

    result = backend.apply(device, {{"dpiX", QVariantList{600, 1200, 2400}},
                                    {"dpiY", QVariantList{800, 1600, 3200}},
                                    {"dpiIndex", 2}, {"polling", 2000}, {"performance", 2},
                                    {"angleSnap", true}, {"lowBatteryLed", false},
                                    {"wireless", 1}, {"button6", QString("03000400")}});
    ok &= check(result.error.isEmpty(), "Applying a verified patch failed");
    ok &= check(registers[address(8, 0xe0)] == QByteArray::fromHex("02"), "Performance register for new polling rate was not written");
    ok &= check(registers[address(8, 0xc3)] == QByteArray::fromHex("02"), "Combined sensor correction bits were not preserved");
    ok &= check(registers[address(8, 0xd8)] == QByteArray::fromHex("010000ff"), "Shared wireless/LED register was not preserved");
    ok &= check(result.values.value("dpiIndex") == 2 && result.values.value("dpiY").toList() == QVariantList{800,1600,3200}, "DPI write/readback failed");
    ok &= check(result.profileNames.value(2)=="FPS" && result.profileSlot==0, "Onboard profile discovery failed");
    result=backend.switchProfile(device,2);
    ok &= check(result.error.isEmpty() && result.profileSlot==2 && result.values["dpiX"].toList()==QVariantList{960,1600}, "Switching to the second named slot did not read its DPI bank");
    result=backend.apply(device,{{"button6",QString("0a000200")},{"button7",QString("03000400")}},2);
    ok &= check(result.error.isEmpty() && registers[address(14,0x0c)]==QByteArray::fromHex("03000400") && registers[address(6,0x0c)]==QByteArray::fromHex("08000500"), "Button write did not target active profile");
    const int before = writes;
    result=backend.apply(device,{{"motionSync",false}},0);
    ok &= check(!result.error.isEmpty() && writes==before,"Stale profile edit was not rejected");
    auto status=parseRapooStatus(QByteArray::fromHex("07200040064006005700030102"));
    ok &= check(status.battery==87 && status.profile==2 && status.connection=="Wireless" && status.dpi==1600 && status.dpiIndex==0,"Battery status decoding failed");
    status=parseRapooStatus(QByteArray::fromHex("200040064006005700030102"));
    ok &= check(status.battery==87 && status.profile==2,"ID-less status report decoding failed");
    result = backend.apply(device, {{"button1", QString("03000700")}, {"motionSync", false}});
    ok &= check(!result.error.isEmpty() && writes == before, "Invalid primary-click remap was not rejected before writes");
    result = backend.apply(device, {{"dpiX", QVariantList{1}}, {"dpiY", QVariantList{1}}, {"dpiIndex", 0}});
    ok &= check(!result.error.isEmpty() && writes == before, "Invalid DPI patch was not rejected before writes");
    result=backend.bindProfileCycle(device,"button8");
    ok &= check(result.error.isEmpty() && registers[address(6,0x10)]==QByteArray::fromHex("0a000200") &&
                registers[address(14,0x10)]==QByteArray::fromHex("0a000200"),"Profile cycle was not applied to every occupied slot");
    result=backend.createProfile(device,"Work",2);
    ok &= check(result.error.isEmpty() && result.profileSlot==1 && result.profileNames[1]=="Work" &&
                result.values.value("dpiX").toList()==QVariantList{960,1600}, "Creating an onboard copy failed");
    result=backend.apply(device,{{"button2",QString("00004500")}},1);
    ok &= check(result.error.isEmpty() && registers[address(10,0x08)]==QByteArray::fromHex("00004500"),"F12 keyboard assignment failed");
    result=backend.removeProfile(device,0,"CFG1");
    ok &= check(!result.error.isEmpty() && result.profileNames[0]=="CFG1","Default profile was not protected");
    result=backend.removeProfile(device,1,"Work");
    ok &= check(result.error.isEmpty() && result.profileSlot==0 && result.profileNames[1].isEmpty() &&
                result.profileNames[2]=="FPS", "Deletion did not preserve the default and other profiles");
    ok &= check(backend.advancedDefaults().contains("lod"),"Advanced defaults unavailable");
    return ok ? 0 : 1;
}
