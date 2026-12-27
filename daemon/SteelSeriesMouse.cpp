#include "SteelSeriesMouse.h"

#include "Log.h"

namespace steelseries {

static constexpr Model models[] = {
    {0x1838, "Aerox 3 Wireless", false, true},
    {0x1878, "Aerox 3 Wireless CS2 Dragon Lore Edition", false, true},
    {0x183A, "Aerox 3 Wireless", false, false},
    {0x187A, "Aerox 3 Wireless CS2 Dragon Lore Edition", false, false},
    {0x1852, "Aerox 5 Wireless", false, true},
    {0x185C, "Aerox 5 Wireless Destiny 2 Edition", false, true},
    {0x1860, "Aerox 5 Wireless Diablo IV Edition", false, true},
    {0x1854, "Aerox 5 Wireless", false, false},
    {0x185E, "Aerox 5 Wireless Destiny 2 Edition", false, false},
    {0x1862, "Aerox 5 Wireless Diablo IV Edition", false, false},
    {0x1858, "Aerox 9 Wireless", false, true},
    {0x1874, "Aerox 9 Wireless WOW Edition", false, true},
    {0x185A, "Aerox 9 Wireless", false, false},
    {0x1876, "Aerox 9 Wireless WOW Edition", false, false},
    {0x1840, "Prime Wireless", false, true},
    {0x1848, "Prime Mini Wireless", false, true},
    {0x1842, "Prime Wireless", false, false},
    {0x184A, "Prime Mini Wireless", false, false},
    {0x1872, "Rival 3 Wireless Gen 2", true, true},
    {0x1830, "Rival 3 Wireless", true, true},
};

const Model *findModel(uint16_t product)
{
    for (const Model &m : models) {
        if (m.product == product)
            return &m;
    }
    return nullptr;
}

QByteArray batteryRequest(const Model &model)
{
    if (model.percent)
        return QByteArray::fromHex("00aa01");
    return model.wireless ? QByteArray::fromHex("00d2") : QByteArray::fromHex("0092");
}

std::optional<Charge> parseBattery(const Model &model, const QByteArray &reply)
{
    Charge c{-1, false};
    if (model.percent) {
        if (reply.size() < 3)
            return std::nullopt;
        c = {uint8_t(reply[0]), reply[2] != 0};
    } else {
        if (reply.size() < 2)
            return std::nullopt;
        c = {((uint8_t(reply[1]) & 0x7F) - 1) * 5, (uint8_t(reply[1]) & 0x80) != 0};
    }
    if (c.percent < 0 || c.percent > 100)
        return std::nullopt;
    return c;
}

}

using namespace steelseries;

bool SteelSeriesMouse::matches(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.vendor == 0x1038 && info.interface == 3 && findModel(info.product);
}

void SteelSeriesMouse::start()
{
    if (!_dev.open(_node.node)) {
        qCWarning(lcPd) << "steelseries:" << _node.node << _dev.errorString();
        Q_EMIT gone();
        return;
    }
    _model = findModel(_node.product);
    connect(&_timer, &QTimer::timeout, this, &SteelSeriesMouse::poll);
    _timer.start(60000);
    poll();
}

void SteelSeriesMouse::poll()
{
    while (_dev.read(0)) { }
    std::optional<Charge> now;
    if (_dev.write(batteryRequest(*_model))) {
        if (const auto reply = _dev.read(200))
            now = parseBattery(*_model, *reply);
    }
    if (now)
        _charge = now;
    QJsonObject e;
    e[QStringLiteral("id")] = QStringLiteral("steelseries:") + _node.physicalKey();
    e[QStringLiteral("kind")] = QStringLiteral("mouse");
    e[QStringLiteral("vendor")] = QStringLiteral("SteelSeries");
    e[QStringLiteral("name")] = QString::fromLatin1(_model->name);
    e[QStringLiteral("transport")] = _model->wireless ? QStringLiteral("dongle") : QStringLiteral("usb");
    e[QStringLiteral("online")] = now.has_value();
    e[QStringLiteral("untested")] = true;
    e[QStringLiteral("bridgeBattery")] = true;
    if (_charge) {
        e[QStringLiteral("battery")] = _charge->percent;
        e[QStringLiteral("charging")] = _charge->charging;
    }
    publish({e});
}

void SteelSeriesMouse::apply(const QString &, const QJsonObject &)
{
}
