#include "FeatureDevices.h"

#include <QColor>
#include <QThread>

#include <algorithm>

#include "Log.h"

namespace {

constexpr int ReportSize = 65;

uint8_t checksum(const QByteArray &report, int count)
{
    uint8_t sum = 0;
    for (int i = 1; i <= count; ++i)
        sum = uint8_t(sum + uint8_t(report[i]));
    return uint8_t(0xFF - sum);
}

}

namespace royuan {

const char *modeName(int mode)
{
    static const char *const names[] = {
        nullptr,  "Steady", "Breathing", "Color cycle", "Wave", "Ripple", "Stars Twinkle", "Flow", "Key Shadow", "Layers",
        "Sine Wave", "Spring", "Neon", nullptr, "Radiant", "Loop", "Color Grid", "Snowfall", "Meteor", "Silent Snow",
    };
    return mode > 0 && mode < int(std::size(names)) ? names[mode] : nullptr;
}

QByteArray getLighting()
{
    QByteArray r(ReportSize, '\0');
    r[1] = char(0x87);
    r[8] = char(checksum(r, 7));
    return r;
}

QByteArray setLighting(const Lighting &l)
{
    QByteArray r(ReportSize, '\0');
    r[1] = 0x07;
    r[2] = char(l.mode);
    r[3] = char(l.speed);
    r[4] = char(l.brightness);
    r[5] = char(l.option);
    const bool white = l.red == 0xFF && l.green == 0xFF && l.blue == 0xFF;
    r[6] = char(white ? 0xFA : l.red);
    r[7] = char(white ? 0xFA : l.green);
    r[8] = char(white ? 0xFA : l.blue);
    r[9] = char(checksum(r, 8));
    return r;
}

std::optional<Lighting> parseLighting(const QByteArray &reply)
{
    if (reply.size() < 9 || uint8_t(reply[1]) != 0x87)
        return std::nullopt;
    Lighting l;
    l.mode = uint8_t(reply[2]);
    l.speed = uint8_t(reply[3]);
    l.brightness = uint8_t(reply[4]);
    l.option = uint8_t(reply[5]);
    l.red = uint8_t(reply[6]);
    l.green = uint8_t(reply[7]);
    l.blue = uint8_t(reply[8]);
    if (l.mode > 31 || l.speed > 7 || l.brightness > 7)
        return std::nullopt;
    if (reply.mid(2) == getLighting().mid(2, reply.size() - 2))
        return std::nullopt;
    return l;
}

}

namespace lamzu {

const char *modelName(uint16_t vendor, uint16_t product)
{
    if (vendor == 0x373E && product >= 0x001C && product <= 0x001E)
        return "Maya X";
    if (vendor == 0x36A7 && (product == 0xA874 || product == 0xA875))
        return "Ying";
    return nullptr;
}

QByteArray batteryRequest()
{
    QByteArray r(ReportSize, '\0');
    r[3] = 0x02;
    r[4] = 0x02;
    r[6] = char(0x83);
    return r;
}

bool pending(const QByteArray &reply)
{
    return reply.size() > 1 && uint8_t(reply[1]) == 0xA0;
}

std::optional<Charge> parseBattery(const QByteArray &reply)
{
    if (reply.size() < 9 || uint8_t(reply[1]) != 0xA1 || reply[5] != 0 || uint8_t(reply[6]) != 0x83)
        return std::nullopt;
    const Charge c{uint8_t(reply[8]), reply[7] == 1};
    return c.percent <= 100 ? std::optional(c) : std::nullopt;
}

}

using namespace royuan;

bool RoyuanKeyboard::matches(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.vendor == 0x3151 && info.hasUsagePage(0xFFFF)
        && info.descriptor.contains(QByteArray::fromHex("b102"));
}

void RoyuanKeyboard::start()
{
    if (!_dev.open(_node.node)) {
        qCWarning(lcPd) << "royuan:" << _node.node << _dev.errorString();
        Q_EMIT gone();
        return;
    }
    if (!load()) {
        qCInfo(lcPd) << "royuan:" << _node.name << "does not report its lighting";
        _dev.close();
        return;
    }
    connect(&_timer, &QTimer::timeout, this, [this] {
        if (load())
            render();
    });
    _timer.start(30000);
    render();
}

bool RoyuanKeyboard::load()
{
    if (!_dev.setFeature(getLighting()))
        return false;
    QThread::msleep(20);
    const auto reply = _dev.getFeature(0, ReportSize);
    const auto now = reply ? parseLighting(*reply) : std::nullopt;
    if (!now)
        return false;
    _lighting = *now;
    return true;
}

void RoyuanKeyboard::render()
{
    const QString section = QStringLiteral("lighting");
    QJsonObject e;
    e[QStringLiteral("id")] = QStringLiteral("royuan:") + _node.physicalKey();
    e[QStringLiteral("kind")] = QStringLiteral("keyboard");
    e[QStringLiteral("vendor")] = QStringLiteral("ROYUAN");
    e[QStringLiteral("name")] = _node.name.isEmpty() ? QStringLiteral("ROYUAN") : _node.name;
    e[QStringLiteral("transport")] = QStringLiteral("usb");
    e[QStringLiteral("online")] = true;
    e[QStringLiteral("untested")] = true;
    e[QStringLiteral("lockable")] = true;
    if (!_error.isEmpty())
        e[QStringLiteral("error")] = _error;
    QJsonArray modes;
    for (int m = 1; m < 32; ++m) {
        if (const char *name = modeName(m))
            modes.append(option(m, QString::fromLatin1(name)));
        else if (m == _lighting.mode)
            modes.append(option(m, QStringLiteral("Custom")));
    }
    QJsonArray controls;
    controls.append(choice(QStringLiteral("effect"), section, QStringLiteral("Effect"), _lighting.mode, modes));
    controls.append(slider(QStringLiteral("brightness"), section, QStringLiteral("Brightness"), _lighting.brightness, 0,
                           std::max(MaxBrightness, _lighting.brightness), 1));
    controls.append(slider(QStringLiteral("speed"), section, QStringLiteral("Speed"),
                           std::clamp(FastestSpeed + 1 - _lighting.speed, 1, FastestSpeed), 1, FastestSpeed, 1));
    controls.append(color(QStringLiteral("color"), section, QStringLiteral("Color"),
                          QColor(_lighting.red, _lighting.green, _lighting.blue).name()));
    e[QStringLiteral("controls")] = controls;
    publish({e});
}

void RoyuanKeyboard::apply(const QString &, const QJsonObject &change)
{
    if (!_dev.isOpen() || !load())
        return;
    Lighting next = _lighting;
    if (change.contains(QStringLiteral("effect"))) {
        const int mode = change.value(QStringLiteral("effect")).toInt();
        if (!modeName(mode))
            return;
        next.mode = mode;
        next.option &= 0x0F;
    }
    if (change.contains(QStringLiteral("brightness")))
        next.brightness = std::clamp(change.value(QStringLiteral("brightness")).toInt(), 0, MaxBrightness);
    if (change.contains(QStringLiteral("speed")))
        next.speed = FastestSpeed + 1 - std::clamp(change.value(QStringLiteral("speed")).toInt(), 1, FastestSpeed);
    if (change.contains(QStringLiteral("color"))) {
        const QColor c(change.value(QStringLiteral("color")).toString());
        if (c.isValid()) {
            next.red = uint8_t(c.red());
            next.green = uint8_t(c.green());
            next.blue = uint8_t(c.blue());
        }
    }
    const bool written = _dev.setFeature(setLighting(next));
    QThread::msleep(80);
    const bool confirmed = written && load() && _lighting.mode == next.mode && _lighting.brightness == next.brightness;
    _error = confirmed ? QString() : QStringLiteral("Write failed");
    render();
}

bool LamzuMouse::matches(const HidrawInfo &info)
{
    return info.bus == 0x03 && lamzu::modelName(info.vendor, info.product) && info.hasUsagePage(0xFFFF)
        && info.descriptor.contains(QByteArray::fromHex("b102"));
}

void LamzuMouse::start()
{
    if (!_dev.open(_node.node)) {
        qCWarning(lcPd) << "lamzu:" << _node.node << _dev.errorString();
        Q_EMIT gone();
        return;
    }
    connect(&_timer, &QTimer::timeout, this, &LamzuMouse::poll);
    _timer.start(60000);
    poll();
}

void LamzuMouse::poll()
{
    std::optional<lamzu::Charge> now;
    if (_dev.setFeature(lamzu::batteryRequest())) {
        for (int i = 0; i < 20; ++i) {
            QThread::msleep(10);
            const auto reply = _dev.getFeature(0, ReportSize);
            if (!reply)
                break;
            if (lamzu::pending(*reply))
                continue;
            now = lamzu::parseBattery(*reply);
            break;
        }
    }
    if (now)
        _charge = now;
    if (!_charge)
        return;
    QJsonObject e;
    e[QStringLiteral("id")] = QStringLiteral("lamzu:") + _node.physicalKey();
    e[QStringLiteral("kind")] = QStringLiteral("mouse");
    e[QStringLiteral("vendor")] = _node.vendor == 0x373E ? QStringLiteral("Lamzu") : QStringLiteral("WLmouse");
    e[QStringLiteral("name")] = QString::fromLatin1(lamzu::modelName(_node.vendor, _node.product));
    e[QStringLiteral("transport")] = _node.product == 0x001C || _node.product == 0xA875 ? QStringLiteral("usb")
                                                                                         : QStringLiteral("dongle");
    e[QStringLiteral("online")] = now.has_value();
    e[QStringLiteral("untested")] = true;
    e[QStringLiteral("bridgeBattery")] = true;
    e[QStringLiteral("battery")] = _charge->percent;
    e[QStringLiteral("charging")] = _charge->charging;
    publish({e});
}

void LamzuMouse::apply(const QString &, const QJsonObject &)
{
}
