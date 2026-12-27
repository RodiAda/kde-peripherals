#include "ViaProtocol.h"

#include <algorithm>
#include <cmath>

namespace via {

static QByteArray request(std::initializer_list<uint8_t> bytes)
{
    QByteArray r(ReportSize + 1, '\0');
    int i = 1;
    for (uint8_t b : bytes)
        r[i++] = char(b);
    return r;
}

bool isOld(Channel channel)
{
    return channel == OldBacklight || channel == OldRgbLight;
}

int valueOffset(Channel channel)
{
    return isOld(channel) ? 2 : 3;
}

static uint8_t oldValue(Channel channel, Value value)
{
    return uint8_t((channel == OldBacklight ? 0x08 : 0x7F) + value);
}

bool hasSpeed(Channel channel)
{
    return channel != Backlight && channel != OldBacklight;
}

bool hasColor(Channel channel)
{
    return channel == RgbLight || channel == RgbMatrix || channel == OldRgbLight;
}

int maxEffect(Channel channel)
{
    return channel == Backlight || channel == OldBacklight ? 1 : 45;
}

QByteArray versionRequest()
{
    return request({GetVersion});
}

QByteArray getRequest(Channel channel, Value value)
{
    if (isOld(channel))
        return request({GetValue, oldValue(channel, value)});
    return request({GetValue, channel, value});
}

QByteArray setRequest(Channel channel, Value value, uint8_t first, uint8_t second)
{
    if (isOld(channel))
        return request({SetValue, oldValue(channel, value), first, second});
    return request({SetValue, channel, value, first, second});
}

QByteArray saveRequest(Channel channel)
{
    return isOld(channel) ? request({Save}) : request({Save, channel});
}

std::optional<int> parseVersion(const QByteArray &reply)
{
    if (reply.size() < 3 || uint8_t(reply[0]) != GetVersion)
        return std::nullopt;
    return (uint8_t(reply[1]) << 8) | uint8_t(reply[2]);
}

bool answers(const QByteArray &reply, Channel channel, Value value)
{
    if (isOld(channel))
        return reply.size() >= 4 && uint8_t(reply[0]) == GetValue && uint8_t(reply[1]) == oldValue(channel, value);
    return reply.size() >= 5 && uint8_t(reply[0]) == GetValue && uint8_t(reply[1]) == channel && uint8_t(reply[2]) == value;
}

QColor toColor(uint8_t hue, uint8_t saturation)
{
    return QColor::fromHsv(hue * 360 / 256, saturation, 255);
}

std::array<uint8_t, 2> fromColor(const QColor &color)
{
    const QColor hsv = color.toHsv();
    const int hue = std::max(0, hsv.hue());
    return {uint8_t(int(std::lround(hue * 256.0 / 360.0)) & 0xFF), uint8_t(hsv.saturation())};
}

}
