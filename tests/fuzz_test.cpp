#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <cstdio>
#include <cstdlib>
#include <random>

#include "CompxMouse.h"
#include "CompxProtocol.h"
#include "Emulator.h"
#include "FeatureDevices.h"
#include "HidppProtocol.h"
#include "KeychronKeyboard.h"
#include "LogitechDevice.h"
#include "RkKeyboard.h"
#include "ServiceSource.h"
#include "SteelSeriesMouse.h"
#include "ViaKeyboard.h"

static std::atomic<unsigned> seed = 1;

static int random(int max)
{
    thread_local std::mt19937 rng(seed++);
    return int(rng() % unsigned(max + 1));
}

static QByteArray noise(int size)
{
    QByteArray b(size, Qt::Uninitialized);
    for (char &c : b)
        c = char(random(3) == 0 ? random(255) : random(4));
    return b;
}

static QJsonValue randomValue(const QJsonObject &control)
{
    const QString type = control.value(QStringLiteral("type")).toString();
    const QJsonArray options = control.value(QStringLiteral("options")).toArray();
    if (random(4) == 0) {
        const QJsonValue odd[] = {-1, 1000000000, true, QStringLiteral("zz:9999:-1"), QJsonValue::Null, QJsonArray{1}, QJsonObject{},
                                  1e300, QString()};
        return odd[random(8)];
    }
    if (type == QLatin1String("dpi")) {
        QJsonArray stages;
        for (int i = random(10); i >= 0; --i)
            stages.append(random(70000) - 100);
        return QJsonObject{{QStringLiteral("stages"), stages}, {QStringLiteral("active"), random(12) - 1}};
    }
    if (!options.isEmpty())
        return options[random(int(options.size()) - 1)][QStringLiteral("value")];
    if (type == QLatin1String("toggle"))
        return random(1) == 1;
    if (type == QLatin1String("color"))
        return QStringLiteral("#%1").arg(random(0xFFFFFF), 6, 16, QLatin1Char('0'));
    return random(control.value(QStringLiteral("max")).toInt(100));
}

template<typename T>
static int fuzz(const char *name, HidrawInfo info, int size, const Emulator::Handler &handler, int milliseconds)
{
    int rounds = 0;
    QElapsedTimer time;
    time.start();
    while (time.elapsed() < milliseconds) {
        Emulator emulator(size, handler);
        info.node = emulator.path;
        info.phys = QStringLiteral("fuzz-%1/input1").arg(random(20));
        info.bus = 3;
        if (!T::matches(info)) {
            std::printf("FAIL: %s does not match\n", name);
            return 1;
        }
        T device(info);
        QJsonArray entries;
        QObject::connect(&device, &Device::entriesChanged, [&](const QJsonArray &e) { entries = e; });
        device.start();
        for (int i = 0; i < 12 && time.elapsed() < milliseconds; ++i) {
            for (const QJsonValue &v : QJsonArray(entries)) {
                const QJsonObject e = v.toObject();
                const QString id = e.value(QStringLiteral("id")).toString();
                if (random(5) == 0)
                    device.submit(id, {{QStringLiteral("allowChanges"), random(3) != 0}});
                QJsonObject change;
                for (const QJsonValue &c : e.value(QStringLiteral("controls")).toArray()) {
                    const QString key = c[QStringLiteral("key")].toString();
                    if (key != QLatin1String("music") && random(3) == 0)
                        change[key] = randomValue(c.toObject());
                }
                device.submit(id, change);
                for (const QJsonValue &shown : QJsonArray(entries)) {
                    if (shown[QStringLiteral("battery")].toInt(0) < 0 || shown[QStringLiteral("battery")].toInt(0) > 100) {
                        std::printf("FAIL: %s reports battery %d\n", name, shown[QStringLiteral("battery")].toInt());
                        return 1;
                    }
                }
            }
            QCoreApplication::processEvents();
        }
        ++rounds;
    }
    std::printf("%s: %d rounds\n", name, rounds);
    return 0;
}

static QByteArray compxReply(const QByteArray &r)
{
    if (random(400) == 0)
        return noise(17);
    QByteArray reply = r.left(6) + noise(10) + QByteArray(1, '\0');
    reply[2] = char(random(200) == 0);
    if (uint8_t(r[1]) == compx::MouseOnline)
        reply[6] = 1;
    if (uint8_t(r[1]) == compx::GetEeprom && random(9) > 0) {
        for (int i = 6; i + 1 < 16; i += 2)
            reply[i + 1] = char(compx::pairCrc(uint8_t(reply[i])));
    }
    uint8_t sum = 0;
    for (int i = 0; i < 16; ++i)
        sum = uint8_t(sum + uint8_t(reply[i]));
    reply[16] = char(uint8_t(0x55 - sum));
    return reply;
}

static void fuzzParsers()
{
    QElapsedTimer time;
    time.start();
    while (time.elapsed() < 1500) {
        const QByteArray data = noise(random(80));
        HidrawInfo info;
        info.descriptor = data;
        info.hasReportId(8);
        info.hasUsagePage(0xFF02);
        hidpp::parseDpiList(data);
        compx::checksumValid(data);
        for (int codec = 0; codec <= int(compx::Codec::Unknown); ++codec) {
            compx::decodeStage(data, random(12), compx::Codec(codec));
            compx::encodeStage(random(80000), compx::Codec(codec));
        }
        royuan::parseLighting(data);
        lamzu::parseBattery(data);
        steelseries::parseBattery(*steelseries::findModel(0x1838), data);
        steelseries::parseBattery(*steelseries::findModel(0x1830), data);
        bridge::parseHttp(data);
        bridge::parseHttp("HTTP/1.0 200 OK\r\n\r\n" + data);
        const QByteArray json = R"({"A":{"GetDevice":{"MaxDPI":)" + QByteArray::number(random(90000) - 9)
            + R"(,"PollingRates":{"1":"a"},"DeviceProfile":{"PollingRate":)" + QByteArray::number(random(20) - 5)
            + R"(,"Profiles":{"x":{"Value":-5},"2":3}}}},"B":7,"C":{"GetDevice":[]}})";
        bridge::corsairEntries(QJsonDocument::fromJson(json).object(), {{QStringLiteral("A"), 5}});
    }
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    qputenv("QT_LOGGING_RULES", "*=false");
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("test"));
    app.setApplicationName(QStringLiteral("fuzz"));
    if (argc > 1)
        seed = unsigned(std::atoi(argv[1])) * 100000u;
    const int budget = argc > 2 ? std::atoi(argv[2]) : 1500;

    fuzzParsers();
    int failed = 0;
    HidrawInfo compxInfo;
    compxInfo.descriptor = QByteArray::fromHex("0604ff0602ff0902a1018508");
    for (int vendor : {0x373B, 0x3554}) {
        compxInfo.vendor = uint16_t(vendor);
        compxInfo.product = 0xF508;
        failed += fuzz<CompxMouse>("compx", compxInfo, 17, compxReply, budget);
    }
    HidrawInfo viaInfo;
    viaInfo.descriptor = QByteArray::fromHex("0660ff0961a101");
    failed += fuzz<ViaKeyboard>("via", viaInfo, 33, [](const QByteArray &r) {
        QByteArray reply = r.mid(1, 3) + noise(29);
        if (r[1] == via::GetVersion)
            reply.replace(1, 2, QByteArray::fromHex(random(1) ? "0009" : "000c"));
        return random(400) == 0 ? noise(32) : reply;
    }, budget);
    HidrawInfo keychronInfo;
    keychronInfo.vendor = 0x3434;
    keychronInfo.product = 0x0C50;
    keychronInfo.descriptor = QByteArray::fromHex("068cff0661ff0660ff0961a101");
    failed += fuzz<KeychronKeyboard>("keychron", keychronInfo, 33, [](const QByteArray &r) {
        return random(400) == 0 ? noise(32) : r.mid(1, 3) + noise(29);
    }, budget);
    HidrawInfo logitechInfo;
    logitechInfo.vendor = 0x046D;
    logitechInfo.descriptor = QByteArray::fromHex("0600ff8511");
    failed += fuzz<LogitechDevice>("logitech", logitechInfo, 20, [](const QByteArray &r) {
        return random(400) == 0 ? noise(20) : r.left(4) + noise(16);
    }, budget);
    if (failed == 0)
        std::printf("fuzz: all tests passed\n");
    return failed ? 1 : 0;
}
