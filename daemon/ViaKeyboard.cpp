#include "ViaKeyboard.h"

#include <QElapsedTimer>

#include <algorithm>

#include "Log.h"

using namespace via;

namespace {

constexpr int ReplyTimeoutMs = 300;
constexpr int RefreshIntervalMs = 15000;
constexpr int SaveDelayMs = 1500;

}

ViaKeyboard::~ViaKeyboard()
{
    if (_save.isActive())
        save();
}

bool ViaKeyboard::matches(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.hasUsagePage(UsagePage);
}

void ViaKeyboard::start()
{
    if (!_dev.open(_node.node)) {
        qCWarning(lcPd) << "via:" << _node.node << _dev.errorString();
        Q_EMIT gone();
        return;
    }
    if (!detect()) {
        qCInfo(lcPd) << "via:" << _node.name << "has no lighting this driver can control";
        _dev.close();
        return;
    }
    _save.setSingleShot(true);
    _save.setInterval(SaveDelayMs);
    connect(&_save, &QTimer::timeout, this, &ViaKeyboard::save);
    _refresh.setInterval(RefreshIntervalMs);
    connect(&_refresh, &QTimer::timeout, this, [this] {
        if (load())
            render();
    });
    _refresh.start();
    render();
}

std::optional<QByteArray> ViaKeyboard::exchange(const QByteArray &request)
{
    while (_dev.read(0)) { }
    if (!_dev.write(request))
        return std::nullopt;
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ReplyTimeoutMs) {
        const auto reply = _dev.read(int(ReplyTimeoutMs - t.elapsed()));
        if (!reply)
            break;
        if (reply->isEmpty())
            continue;
        if (uint8_t(reply->at(0)) == Unhandled)
            return std::nullopt;
        if (reply->at(0) == request.at(1))
            return reply;
    }
    return std::nullopt;
}

std::optional<QByteArray> ViaKeyboard::value(Value value)
{
    const auto reply = exchange(getRequest(*_channel, value));
    if (!reply || !answers(*reply, *_channel, value))
        return std::nullopt;
    return reply->mid(valueOffset(*_channel), 2);
}

bool ViaKeyboard::set(Value value, uint8_t first, uint8_t second)
{
    return exchange(setRequest(*_channel, value, first, second)).has_value();
}

bool ViaKeyboard::detect()
{
    const auto reply = exchange(versionRequest());
    const auto version = reply ? parseVersion(*reply) : std::nullopt;
    if (!version || *version < MinVersion || *version > MaxVersion)
        return false;
    if (*version < ChannelVersion) {
        for (Channel channel : OldChannels) {
            _channel = channel;
            if (load() && (_brightness > 0 || _effect > 0 || _speed > 0))
                return true;
        }
        _channel.reset();
        return false;
    }
    for (Channel channel : Channels) {
        _channel = channel;
        if (load())
            return true;
    }
    _channel.reset();
    return false;
}

bool ViaKeyboard::load()
{
    const auto brightness = value(Brightness);
    const auto effect = value(Effect);
    if (!brightness || !effect)
        return false;
    _brightness = uint8_t(brightness->at(0));
    _effect = uint8_t(effect->at(0));
    if (hasSpeed(*_channel)) {
        if (const auto speed = value(Speed))
            _speed = uint8_t(speed->at(0));
    }
    if (hasColor(*_channel)) {
        if (const auto color = value(Color))
            _color = toColor(uint8_t(color->at(0)), uint8_t(color->at(1)));
    }
    return true;
}

void ViaKeyboard::save()
{
    _save.stop();
    exchange(saveRequest(*_channel));
}

void ViaKeyboard::render()
{
    const QString section = QStringLiteral("lighting");
    QJsonObject e;
    e[QStringLiteral("id")] = QStringLiteral("via:") + _node.physicalKey();
    e[QStringLiteral("kind")] = QStringLiteral("keyboard");
    e[QStringLiteral("vendor")] = QStringLiteral("QMK/VIA");
    e[QStringLiteral("name")] = _node.name.isEmpty() ? QStringLiteral("QMK/VIA") : _node.name;
    e[QStringLiteral("transport")] = QStringLiteral("usb");
    e[QStringLiteral("online")] = true;
    e[QStringLiteral("untested")] = true;
    if (!_error.isEmpty())
        e[QStringLiteral("error")] = _error;
    QJsonArray controls;
    if (maxEffect(*_channel) == 1)
        controls.append(toggle(QStringLiteral("effect"), section, QStringLiteral("Breathing"), _effect != 0));
    else
        controls.append(slider(QStringLiteral("effect"), section, QStringLiteral("Effect"), _effect, 0,
                               std::max(maxEffect(*_channel), _effect), 1));
    controls.append(slider(QStringLiteral("brightness"), section, QStringLiteral("Brightness"), _brightness, 0, 255, 5));
    if (hasSpeed(*_channel))
        controls.append(slider(QStringLiteral("speed"), section, QStringLiteral("Speed"), _speed, 0, 255, 5));
    if (hasColor(*_channel) && _color.isValid())
        controls.append(color(QStringLiteral("color"), section, QStringLiteral("Color"), _color.name()));
    e[QStringLiteral("controls")] = controls;
    publish({e});
}

void ViaKeyboard::apply(const QString &, const QJsonObject &change)
{
    if (!_channel)
        return;
    bool ok = true;
    auto number = [&](const QString &key, Value target, int max) {
        if (!change.contains(key))
            return;
        const QJsonValue v = change.value(key);
        const int wanted = v.isBool() ? int(v.toBool()) : v.toInt();
        ok = set(target, uint8_t(std::clamp(wanted, 0, max))) && ok;
    };
    number(QStringLiteral("effect"), Effect, maxEffect(*_channel));
    number(QStringLiteral("brightness"), Brightness, 255);
    if (hasSpeed(*_channel))
        number(QStringLiteral("speed"), Speed, 255);
    if (hasColor(*_channel) && change.contains(QStringLiteral("color"))) {
        const QColor wanted(change.value(QStringLiteral("color")).toString());
        if (wanted.isValid()) {
            const auto hs = fromColor(wanted);
            ok = set(Color, hs[0], hs[1]) && ok;
        }
    }
    _error = ok ? QString() : QStringLiteral("Write failed");
    if (ok)
        _save.start();
    load();
    render();
}
