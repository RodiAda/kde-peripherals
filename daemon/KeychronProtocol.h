#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <array>
#include <cstdint>
#include <optional>

#include "Hidraw.h"

namespace keychron {

constexpr uint16_t VendorId = 0x3434;
constexpr uint16_t ReceiverId = 0xD028;
constexpr uint16_t RawUsagePage = 0xFF60;
constexpr int PayloadSize = 32;

constexpr int EffectSolid = 1;
constexpr int EffectReactiveSimple = 18;
constexpr int EffectSplash = 21;
constexpr int EffectCount = 23;
constexpr int EffectPerKey = 23;
constexpr int EffectMixed = 24;
constexpr int EffectRipple = 25;
constexpr int EffectKeyRipple = 26;
constexpr int EffectIndicator = 0x3F;

constexpr int RateSteps = 7;
constexpr int MatrixRows = 6;
constexpr int MatrixColumns = 19;
constexpr int MatrixRowBytes = 3;
constexpr int Zones = 2;
constexpr int EffectsPerZone = 5;
constexpr int EffectEntrySize = 8;

constexpr int DebounceMax = 50;
constexpr int IdleMin = 5;
constexpr int SleepMin = 60;

struct Model {
    uint16_t product;
    const char *name;
    bool tested;
};

const Model *findModel(uint16_t product);
const char *effectName(int effect);
bool effectHasSpeed(int effect);
bool effectHasColor(int effect);
int rateFromDivider(int divider);
int dividerFromRate(int hz);

struct Lighting {
    int brightness = 0;
    int effect = 0;
    int speed = 0;
    int hue = 0;
    int saturation = 0;
    bool operator==(const Lighting &) const = default;
};

struct ReportRate {
    bool separate = false;
    int usb = 0;
    int receiver = 0;
};

struct Debounce {
    int press = 0;
    int release = 0;
};

struct Battery {
    int percent = 0;
    bool charging = false;
};

struct SleepTimes {
    int idle = 0;
    int sleep = 0;
};

struct Canvas {
    int type = 0;
    QByteArray colors;
    QByteArray zones;
    std::array<QByteArray, Zones> effects;
};

struct Slot {
    uint16_t vendor = 0;
    uint16_t product = 0;
    bool connected = false;
};

class Session
{
public:
    explicit Session(Hidraw &dev)
        : _dev(dev)
    {
    }

    std::optional<std::array<Slot, 3>> receiverSlots();
    QString firmware();
    bool hasKeychronRgb();
    std::optional<Lighting> lighting();
    bool setBrightness(int value);
    bool setEffect(int effect);
    std::optional<int> effect();
    bool setSpeed(int value);
    bool setColor(int hue, int saturation);
    bool saveLighting();
    std::optional<ReportRate> reportRate();
    bool setReportRate(const ReportRate &rate);
    std::optional<Debounce> debounce();
    bool setDebounce(const Debounce &debounce);
    std::optional<SleepTimes> sleepTimes();
    bool setSleepTimes(const SleepTimes &times);
    std::optional<Battery> battery();
    std::optional<QByteArray> matrix();
    int ledCount();
    std::optional<QVector<int>> ledRow(int row);
    std::optional<Canvas> canvas(int leds);
    bool setCanvas(const Canvas &canvas);
    bool setKeyType(int type);
    std::optional<QByteArray> keyColors(int leds);
    bool setKeyColors(int first, const QByteArray &hsv);
    bool saveKeyColors();
    bool setKeyZones(int first, const QByteArray &zones);
    bool setZoneEffects(int zone, const QByteArray &entries);

private:
    std::optional<QByteArray> transact(const QByteArray &request, int echo);
    std::optional<QByteArray> vendorGet(uint8_t command);
    bool vendorSet(const QByteArray &request);
    std::optional<QByteArray> rgb(const QByteArray &request);
    bool setLighting(uint8_t value, const QByteArray &data);

    Hidraw &_dev;
};

}
