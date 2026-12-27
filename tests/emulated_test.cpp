#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdio>


#include "CompxMouse.h"
#include "CompxProtocol.h"
#include "Emulator.h"
#include "LogitechDevice.h"
#include "ViaKeyboard.h"

static int failures = 0;

static void check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

static QJsonObject controlOf(const QJsonObject &entry, const char *key)
{
    for (const QJsonValue &c : entry.value(QStringLiteral("controls")).toArray()) {
        if (c[QStringLiteral("key")].toString() == QLatin1String(key))
            return c.toObject();
    }
    return {};
}

static void testPulsar()
{
    QByteArray memory(256, '\0');
    auto put = [&](int address, uint8_t v) { memory.replace(address, 2, compx::pair(v)); };
    put(0x00, 1);
    put(0x02, 2);
    put(0x04, 1);
    put(0x0A, 1);
    for (int i = 0; i < 2; ++i) {
        const auto stage = compx::encodeDpi(800 << i, 800 << i, compx::Codec::Paw3950);
        memory.replace(0x0C + i * 4, 4, reinterpret_cast<const char *>(stage.data()), 4);
    }
    put(0xA9, 4);
    put(0xAB, 1);
    put(0xAD, 6);
    put(0xAF, 0);
    put(0xB1, 0);
    put(0xB5, 0);
    put(0xB7, 12);

    Emulator mouse(17, [&](const QByteArray &r) {
        QByteArray data(10, '\0');
        const int address = (uint8_t(r[3]) << 8) | uint8_t(r[4]);
        const int length = uint8_t(r[5]);
        switch (uint8_t(r[1])) {
        case compx::Identify:
            data[4] = 6;
            data[5] = 7;
            break;
        case compx::MouseOnline:
            data[0] = 1;
            break;
        case compx::Battery:
            data[0] = 80;
            break;
        case compx::GetEeprom:
            data.replace(0, length, memory.mid(address, length));
            break;
        case compx::SetEeprom:
            memory.replace(address, length, r.mid(6, length));
            data = r.mid(6, 10);
            break;
        case compx::MouseVersion:
            break;
        default:
            return QByteArray();
        }
        QByteArray reply = r.left(6) + data + QByteArray(1, '\0');
        reply[2] = 0;
        uint8_t sum = 0;
        for (int i = 0; i < 16; ++i)
            sum = uint8_t(sum + uint8_t(reply[i]));
        reply[16] = char(uint8_t(0x55 - sum));
        return reply;
    });

    HidrawInfo info;
    info.node = mouse.path;
    info.phys = QStringLiteral("emulated-pulsar/input1");
    info.bus = 3;
    info.vendor = 0x3554;
    info.product = 0xF508;
    info.descriptor = QByteArray::fromHex("0602ff0902a1018508");
    check(CompxMouse::matches(info), "pulsar interface");
    CompxMouse device(info);
    QJsonObject entry;
    QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entry = e.first().toObject(); });
    device.start();
    const QString id = entry.value(QStringLiteral("id")).toString();
    check(entry.value(QStringLiteral("name")).toString() == QLatin1String("Xlite V3"), "pulsar name");
    check(entry.value(QStringLiteral("battery")).toInt() == 80, "pulsar battery");
    check(entry.value(QStringLiteral("locked")).toBool(), "pulsar starts locked");
    check(controlOf(entry, "dpi").value(QStringLiteral("stages")).toArray() == QJsonArray({800, 1600}), "pulsar dpi");
    check(controlOf(entry, "sleep").value(QStringLiteral("value")).toInt() == 12, "pulsar sleep address");
    check(controlOf(entry, "sensorMode").isEmpty() && controlOf(entry, "farDistance").isEmpty(), "unknown registers hidden");
    device.submit(id, {{QStringLiteral("pollingRate"), 500}});
    check(!mouse.sent(compx::SetEeprom), "locked mouse is not written");
    device.submit(id, {{QStringLiteral("allowChanges"), true}});
    check(!entry.value(QStringLiteral("locked")).toBool(true), "unlocked");
    device.submit(id, {{QStringLiteral("pollingRate"), 500}});
    check(compx::unpair(memory, 0) == 2 && controlOf(entry, "pollingRate").value(QStringLiteral("value")).toInt() == 500,
          "pulsar polling rate written");
    device.submit(id, {{QStringLiteral("sleep"), 30}});
    check(compx::unpair(memory, 0xB7) == 30 && compx::unpair(memory, 0xAD) == 6 && compx::unpair(memory, 0xB5) == 0,
          "pulsar sleep leaves other registers");
    check(!mouse.sent(compx::MouseCidMid) && !mouse.sent(compx::GetFarDistance), "no ambiguous commands");
}

static void testVia()
{
    QMap<int, QByteArray> values{{1, QByteArray::fromHex("6400")}, {2, QByteArray::fromHex("0500")},
                                 {3, QByteArray::fromHex("8000")}, {4, QByteArray::fromHex("00ff")}};
    Emulator keyboard(33, [&](const QByteArray &r) {
        QByteArray reply = r.mid(1);
        const uint8_t command = uint8_t(reply[0]);
        if (command == via::GetVersion) {
            reply[1] = 0;
            reply[2] = 12;
        } else if (uint8_t(reply[1]) != via::RgbLight) {
            reply[0] = char(via::Unhandled);
        } else if (command == via::GetValue) {
            reply.replace(3, 2, values.value(reply[2]));
        } else if (command == via::SetValue) {
            values[reply[2]] = reply.mid(3, 2);
        }
        return reply;
    });
    HidrawInfo info;
    info.node = keyboard.path;
    info.name = QStringLiteral("Test Board");
    info.phys = QStringLiteral("emulated-via/input1");
    info.bus = 3;
    info.descriptor = QByteArray::fromHex("0660ff0961a101");
    QJsonObject entry;
    {
        ViaKeyboard device(info);
        QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entry = e.first().toObject(); });
        device.start();
        check(controlOf(entry, "brightness").value(QStringLiteral("value")).toInt() == 100, "via brightness");
        check(controlOf(entry, "color").value(QStringLiteral("value")).toString() == QLatin1String("#ff0000"), "via color");
        device.submit(entry.value(QStringLiteral("id")).toString(), {{QStringLiteral("effect"), 7}});
        check(controlOf(entry, "effect").value(QStringLiteral("value")).toInt() == 7, "via effect written");
    }
    check(uint8_t(values.value(2).at(0)) == 7, "via effect kept");
}

static void testOldVia()
{
    QMap<int, uint8_t> values{{0x80, 90}, {0x81, 3}, {0x82, 1}, {0x83, 0}};
    Emulator keyboard(33, [&](const QByteArray &r) {
        QByteArray reply = r.mid(1);
        const uint8_t command = uint8_t(reply[0]);
        if (command == via::GetVersion)
            reply[2] = 9;
        else if (command == via::GetValue && values.contains(uint8_t(reply[1])))
            reply[2] = char(values.value(uint8_t(reply[1])));
        else if (command == via::SetValue)
            values[uint8_t(reply[1])] = uint8_t(reply[2]);
        return reply;
    });
    HidrawInfo info;
    info.node = keyboard.path;
    info.phys = QStringLiteral("emulated-old-via/input1");
    info.bus = 3;
    info.descriptor = QByteArray::fromHex("0660ff0961a101");
    ViaKeyboard device(info);
    QJsonObject entry;
    QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entry = e.first().toObject(); });
    device.start();
    check(controlOf(entry, "brightness").value(QStringLiteral("value")).toInt() == 90, "old via brightness");
    device.submit(entry.value(QStringLiteral("id")).toString(), {{QStringLiteral("effect"), 8}});
    check(values.value(0x81) == 8 && controlOf(entry, "effect").value(QStringLiteral("value")).toInt() == 8, "old via effect");
}

static void testWideDpi()
{
    QByteArray memory(0x1B30, '\0');
    auto put = [&](int address, uint8_t v) { memory.replace(address, 2, compx::pair(v)); };
    put(0x00, 1);
    put(0x02, 2);
    put(0x04, 0);
    put(0x0A, 4);
    for (int i = 0; i < 8; ++i)
        memory.replace(0x1B00 + i * 6, 6, compx::encodeStage(800 * (i + 1) + 1, compx::Codec::Paw3955));
    Emulator mouse(17, [&](const QByteArray &r) {
        QByteArray data(10, '\0');
        const int address = (uint8_t(r[3]) << 8) | uint8_t(r[4]);
        const int length = uint8_t(r[5]);
        switch (uint8_t(r[1])) {
        case compx::MouseCidMid:
            data[0] = 1;
            data[1] = 45;
            break;
        case compx::MouseOnline:
            data[0] = 1;
            break;
        case compx::GetEeprom:
            data.replace(0, length, memory.mid(address, length));
            break;
        case compx::SetEeprom:
            memory.replace(address, length, r.mid(6, length));
            break;
        default:
            break;
        }
        QByteArray reply = r.left(6) + data + QByteArray(1, '\0');
        reply[2] = 0;
        uint8_t sum = 0;
        for (int i = 0; i < 16; ++i)
            sum = uint8_t(sum + uint8_t(reply[i]));
        reply[16] = char(uint8_t(0x55 - sum));
        return reply;
    });
    HidrawInfo info;
    info.node = mouse.path;
    info.phys = QStringLiteral("emulated-atk/input1");
    info.bus = 3;
    info.vendor = 0x373B;
    info.descriptor = QByteArray::fromHex("0604ff0602ff0902a1018508");
    CompxMouse device(info);
    QJsonObject entry;
    QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entry = e.first().toObject(); });
    device.start();
    check(entry.value(QStringLiteral("name")).toString() == QLatin1String("X1 Extreme 2.0+"), "paw3955 name");
    check(controlOf(entry, "dpi").value(QStringLiteral("stages")).toArray() == QJsonArray({801, 1601}), "paw3955 dpi");
    check(controlOf(entry, "liftOff").value(QStringLiteral("options")).toArray().size() == 11, "paw3955 lift-off");
    const QByteArray classic = memory.mid(0x0C, 32);
    device.submit(entry.value(QStringLiteral("id")).toString(),
                  {{QStringLiteral("dpi"), QJsonObject{{QStringLiteral("stages"), QJsonArray{1234, 45000}}, {QStringLiteral("active"), 1}}}});
    check(controlOf(entry, "dpi").value(QStringLiteral("stages")).toArray() == QJsonArray({1234, 45000}), "paw3955 dpi written");
    check(memory.mid(0x0C, 32) == classic, "classic dpi table untouched");
}

static void testLogitech()
{
    QHash<int, uint8_t> diverted;
    int dpi = 1000;
    Emulator mouse(20, [&](const QByteArray &r) {
        QByteArray reply = r;
        const uint8_t feature = uint8_t(r[2]);
        const int function = uint8_t(r[3]) >> 4;
        for (int i = 4; i < 20; ++i)
            reply[i] = 0;
        if (feature == 0 && function == 0) {
            const int wanted = (uint8_t(r[4]) << 8) | uint8_t(r[5]);
            const QHash<int, int> index{{hidpp::DeviceName, 1}, {hidpp::AdjustableDpi, 2}, {hidpp::ReprogControls, 3}};
            reply[4] = char(index.value(wanted, 0));
        } else if (feature == 1 && function == 0) {
            reply[4] = 4;
        } else if (feature == 1 && function == 1) {
            reply.replace(4, 4, "Test");
        } else if (feature == 1) {
            reply[4] = 3;
        } else if (feature == 2 && function == 1) {
            reply.replace(5, 6, QByteArray::fromHex("00c8e0320fa0"));
        } else if (feature == 2 && function == 2) {
            reply[5] = char(dpi >> 8);
            reply[6] = char(dpi & 0xFF);
        } else if (feature == 2 && function == 3) {
            dpi = (uint8_t(r[5]) << 8) | uint8_t(r[6]);
        } else if (feature == 3 && function == 0) {
            reply[4] = 1;
        } else if (feature == 3 && function == 1) {
            reply.replace(4, 5, QByteArray::fromHex("0053000020"));
        } else if (feature == 3 && function == 3) {
            diverted[(uint8_t(r[4]) << 8) | uint8_t(r[5])] = uint8_t(r[6]);
        }
        return reply;
    });
    HidrawInfo info;
    info.node = mouse.path;
    info.phys = QStringLiteral("emulated-logitech/input1");
    info.bus = 3;
    info.vendor = 0x046D;
    info.product = 0x1234;
    info.descriptor = QByteArray::fromHex("0600ff8511");
    QJsonObject entry;
    {
        LogitechDevice device(info);
        QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entry = e.first().toObject(); });
        device.start();
        const QString id = entry.value(QStringLiteral("id")).toString();
        check(entry.value(QStringLiteral("name")).toString() == QLatin1String("Test"), "logitech name");
        device.submit(id, {{QStringLiteral("dpi"), 99999}});
        check(dpi == 4000, "logitech dpi stays inside the list");
        device.submit(id, {{QStringLiteral("button.0053"), QStringLiteral("overview")}});
        check((diverted.value(0x53) & 0x01) == 1, "logitech button diverted");
    }
    check((diverted.value(0x53, 1) & 0x01) == 0, "logitech button released when the daemon stops");
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("test"));
    app.setApplicationName(QStringLiteral("emulated"));
    testPulsar();
    testVia();
    testWideDpi();
    testOldVia();
    testLogitech();
    if (failures == 0)
        std::printf("emulated: all tests passed\n");
    return failures ? 1 : 0;
}
