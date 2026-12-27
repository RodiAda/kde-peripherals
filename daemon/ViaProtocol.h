#pragma once

#include <QByteArray>
#include <QColor>

#include <array>
#include <cstdint>
#include <optional>

namespace via {

constexpr uint16_t UsagePage = 0xFF60;
constexpr int ReportSize = 32;
constexpr int MinVersion = 0x0009;
constexpr int ChannelVersion = 0x000B;
constexpr int MaxVersion = 0x00FF;

enum Command : uint8_t { GetVersion = 0x01, SetValue = 0x07, GetValue = 0x08, Save = 0x09, Unhandled = 0xFF };
enum Channel : uint8_t { Backlight = 1, RgbLight = 2, RgbMatrix = 3, LedMatrix = 5, OldBacklight = 0x40, OldRgbLight = 0x41 };
enum Value : uint8_t { Brightness = 1, Effect = 2, Speed = 3, Color = 4 };

constexpr std::array<Channel, 4> Channels{RgbMatrix, LedMatrix, RgbLight, Backlight};

constexpr std::array<Channel, 2> OldChannels{OldRgbLight, OldBacklight};

bool isOld(Channel channel);
int valueOffset(Channel channel);
bool hasSpeed(Channel channel);
bool hasColor(Channel channel);
int maxEffect(Channel channel);

QByteArray versionRequest();
QByteArray getRequest(Channel channel, Value value);
QByteArray setRequest(Channel channel, Value value, uint8_t first, uint8_t second = 0);
QByteArray saveRequest(Channel channel);

std::optional<int> parseVersion(const QByteArray &reply);
bool answers(const QByteArray &reply, Channel channel, Value value);

QColor toColor(uint8_t hue, uint8_t saturation);
std::array<uint8_t, 2> fromColor(const QColor &color);

}
