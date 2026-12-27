#include <cstdio>

#include "RkProtocol.h"
#include "ServiceSource.h"
#include "SteelSeriesMouse.h"
#include "ViaKeyboard.h"
#include "ViaProtocol.h"

static int failures = 0;

static void check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main()
{
    using namespace via;
    check(versionRequest().size() == 33 && versionRequest().at(1) == 1, "via version request");
    check(setRequest(RgbMatrix, Color, 10, 20).left(6) == QByteArray::fromHex("000703040a14"), "via set request");
    check(saveRequest(RgbLight).left(3) == QByteArray::fromHex("000902"), "via save request");
    check(parseVersion(QByteArray::fromHex("01000d")) == 13 && !parseVersion(QByteArray::fromHex("ff000d")), "via version");
    check(answers(QByteArray::fromHex("0803018000"), RgbMatrix, Brightness), "via answer");
    check(!answers(QByteArray::fromHex("ff03018000"), RgbMatrix, Brightness), "via unhandled");
    for (const char *name : {"#ff0000", "#00ff00", "#0000ff"}) {
        const QColor wanted(QString::fromLatin1(name));
        const auto hs = fromColor(wanted);
        const QColor got = toColor(hs[0], hs[1]);
        check(std::abs(got.red() - wanted.red()) < 8 && std::abs(got.green() - wanted.green()) < 8
                  && std::abs(got.blue() - wanted.blue()) < 8, "via color round trip");
    }
    check(fromColor(QColor(Qt::white))[1] == 0, "via white");

    using namespace steelseries;
    const Model *aerox = steelseries::findModel(0x1838);
    const Model *cable = steelseries::findModel(0x183A);
    const Model *rival = steelseries::findModel(0x1830);
    check(aerox && batteryRequest(*aerox) == QByteArray::fromHex("00d2"), "aerox wireless request");
    check(cable && batteryRequest(*cable) == QByteArray::fromHex("0092"), "aerox cable request");
    check(rival && batteryRequest(*rival) == QByteArray::fromHex("00aa01"), "rival request");
    const auto charge = parseBattery(*aerox, QByteArray::fromHex("d295"));
    check(charge && charge->percent == 100 && charge->charging, "aerox battery");
    check(!parseBattery(*aerox, QByteArray::fromHex("d200")), "aerox asleep");
    check(parseBattery(*rival, QByteArray::fromHex("4b0001"))->percent == 75, "rival battery");

    check(rk::findModel(0x0089) && rk::findModel(0x004A) && !rk::findModel(0x0012), "rk models");

    HidrawInfo mouse;
    mouse.bus = 3;
    mouse.vendor = 0x1532;
    mouse.interface = 0;
    mouse.descriptor = QByteArray::fromHex("05010902a101");
    check(bridge::needsRazer(mouse) && bridge::kindOf(mouse) == QLatin1String("mouse"), "razer mouse");
    mouse.interface = 1;
    check(!bridge::needsRazer(mouse), "razer secondary interface");
    mouse.vendor = 0x0B05;
    mouse.product = 0x1877;
    check(bridge::needsRatbag(mouse), "asus through ratbagd");
    check(bridge::nearest(830, {400, 800, 1600}) == 800 && bridge::nearest(5, {}) == 5, "nearest dpi");

    HidrawInfo board;
    board.bus = 3;
    board.descriptor = QByteArray::fromHex("0660ff0961a101");
    check(ViaKeyboard::matches(board), "via interface");

    if (failures == 0)
        std::printf("brands: all tests passed\n");
    return failures ? 1 : 0;
}
