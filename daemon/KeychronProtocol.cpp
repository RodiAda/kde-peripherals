#include "KeychronProtocol.h"

#include <QElapsedTimer>

#include <algorithm>

namespace keychron {

namespace {

constexpr int ReplyTimeoutMs = 400;
constexpr int Attempts = 2;

constexpr uint8_t CmdSet = 0x07;
constexpr uint8_t CmdGet = 0x08;
constexpr uint8_t CmdSave = 0x09;
constexpr uint8_t CmdKeyboardValue = 0x02;
constexpr uint8_t ValueMatrix = 0x03;
constexpr uint8_t CmdFirmware = 0xA1;
constexpr uint8_t CmdFeatures = 0xA2;
constexpr uint8_t CmdVendor = 0xA7;
constexpr uint8_t CmdRgb = 0xA8;
constexpr uint8_t CmdReceiverState = 0xB2;
constexpr uint8_t Unhandled = 0xFF;

constexpr uint8_t ChannelRgbMatrix = 0x03;
constexpr uint8_t RgbBrightness = 0x01;
constexpr uint8_t RgbEffect = 0x02;
constexpr uint8_t RgbSpeed = 0x03;
constexpr uint8_t RgbColor = 0x04;

constexpr uint8_t FeatureKeychronRgb = 0x80;

constexpr uint8_t VendorProtocol = 0x01;
constexpr uint8_t VendorDebounce = 0x05;
constexpr uint8_t VendorSetDebounce = 0x06;
constexpr uint8_t VendorSleep = 0x0B;
constexpr uint8_t VendorSetSleep = 0x0C;
constexpr uint8_t VendorRate = 0x0D;
constexpr uint8_t VendorSetRate = 0x0E;
constexpr uint8_t VendorBattery = 0x31;
constexpr int SeparateRatesProtocol = 3;

constexpr uint8_t RgbSave = 0x02;
constexpr uint8_t RgbLedCount = 0x05;
constexpr uint8_t RgbLedIndex = 0x06;
constexpr uint8_t RgbGetType = 0x07;
constexpr uint8_t RgbSetType = 0x08;
constexpr uint8_t RgbGetColors = 0x09;
constexpr uint8_t RgbSetColors = 0x0A;
constexpr uint8_t RgbGetZones = 0x0C;
constexpr uint8_t RgbSetZones = 0x0D;
constexpr uint8_t RgbGetZoneEffects = 0x0E;
constexpr uint8_t RgbSetZoneEffects = 0x0F;
constexpr int ColorsPerReport = 9;
constexpr int ZonesPerReport = 28;
constexpr int EffectsPerReport = 3;

constexpr Model Models[] = {
    {0x0C50, "V5 Ultra 8K", true},
    {0x0C51, "V5 Ultra 8K ISO", false},
    {0x0C52, "V5 Ultra 8K JIS", false},
};

constexpr const char *Effects[EffectCount] = {
    "Off",
    "Solid color",
    "Breathing",
    "Spiral band",
    "Color cycle",
    "Cycle left to right",
    "Cycle up and down",
    "Moving rainbow chevron",
    "Cycle out and in",
    "Dual cycle out and in",
    "Cycle pinwheel",
    "Cycle spiral",
    "Dual beacon",
    "Rainbow beacon",
    "Jellybean raindrops",
    "Pixel rain",
    "Typing heatmap",
    "Digital rain",
    "Reactive",
    "Reactive wide",
    "Reactive nexus",
    "Splash",
    "Solid splash",
};

QByteArray bytes(std::initializer_list<int> values)
{
    QByteArray b;
    for (int v : values)
        b.append(char(v));
    return b;
}

int at(const QByteArray &b, int i)
{
    return i < b.size() ? int(uint8_t(b[i])) : 0;
}

int word(const QByteArray &b, int i)
{
    return at(b, i) | (at(b, i + 1) << 8);
}

}

const Model *findModel(uint16_t product)
{
    for (const Model &m : Models) {
        if (m.product == product)
            return &m;
    }
    return nullptr;
}

const char *effectName(int effect)
{
    if (effect == EffectPerKey)
        return "Per-key colors";
    if (effect == EffectMixed)
        return "Mixed effects";
    if (effect == EffectRipple)
        return "Ripple";
    if (effect == EffectKeyRipple)
        return "Ripple in key colors";
    return effect >= 0 && effect < EffectCount ? Effects[effect] : "Custom";
}

bool effectHasSpeed(int effect)
{
    return (effect > EffectSolid && effect < EffectCount) || effect == EffectRipple || effect == EffectKeyRipple;
}

bool effectHasColor(int effect)
{
    return effect == EffectRipple || effect == EffectKeyRipple || (effect >= EffectSolid && effect <= 3)
        || (effect >= EffectReactiveSimple && effect < EffectCount && effect != EffectSplash);
}

int rateFromDivider(int divider)
{
    return divider >= 0 && divider < RateSteps ? 8000 >> divider : 0;
}

int dividerFromRate(int hz)
{
    for (int d = 0; d < RateSteps; ++d) {
        if (rateFromDivider(d) == hz)
            return d;
    }
    return -1;
}

std::optional<QByteArray> Session::transact(const QByteArray &request, int echo)
{
    QByteArray report(1, '\0');
    report += request;
    report.resize(PayloadSize + 1, '\0');
    for (int attempt = 0; attempt < Attempts; ++attempt) {
        while (_dev.read(0)) { }
        if (!_dev.write(report))
            return std::nullopt;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ReplyTimeoutMs) {
            const auto reply = _dev.read(int(ReplyTimeoutMs - t.elapsed()));
            if (!reply)
                break;
            if (reply->size() < PayloadSize)
                continue;
            if (reply->left(echo) == request.left(echo))
                return reply;
            if (at(*reply, 0) == Unhandled && reply->mid(1, echo - 1) == request.mid(1, echo - 1))
                return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<QByteArray> Session::vendorGet(uint8_t command)
{
    const auto r = transact(bytes({CmdVendor, command}), 2);
    return r && at(*r, 2) == 0 ? r : std::nullopt;
}

bool Session::vendorSet(const QByteArray &request)
{
    const auto r = transact(request, 2);
    return r && at(*r, 2) == 0;
}

std::optional<std::array<Slot, 3>> Session::receiverSlots()
{
    const auto r = transact(bytes({CmdReceiverState}), 1);
    if (!r)
        return std::nullopt;
    std::array<Slot, 3> result;
    for (int i = 0; i < int(result.size()); ++i) {
        const int o = 2 + i * 5;
        result[size_t(i)] = {uint16_t(word(*r, o)), uint16_t(word(*r, o + 2)), at(*r, o + 4) == 1};
    }
    return result;
}

QString Session::firmware()
{
    const auto r = transact(bytes({CmdFirmware}), 1);
    if (!r)
        return {};
    const QByteArray text = r->mid(1).split('\0').constFirst();
    return QString::fromLatin1(text.split(' ').constFirst());
}

bool Session::hasKeychronRgb()
{
    const auto r = transact(bytes({CmdFeatures}), 1);
    return r && (at(*r, 1) & FeatureKeychronRgb);
}

std::optional<Lighting> Session::lighting()
{
    const auto get = [this](uint8_t value) { return transact(bytes({CmdGet, ChannelRgbMatrix, value}), 3); };
    const auto brightness = get(RgbBrightness);
    if (!brightness)
        return std::nullopt;
    const auto effect = get(RgbEffect);
    const auto speed = get(RgbSpeed);
    const auto color = get(RgbColor);
    if (!effect || !speed || !color)
        return std::nullopt;
    return Lighting{at(*brightness, 3), at(*effect, 3), at(*speed, 3), at(*color, 3), at(*color, 4)};
}

bool Session::setLighting(uint8_t value, const QByteArray &data)
{
    return transact(bytes({CmdSet, ChannelRgbMatrix, value}) + data, 3).has_value();
}

bool Session::setBrightness(int value)
{
    const int compensated = value > 0 ? std::min(value + 1, 255) : 0;
    return setLighting(RgbBrightness, bytes({compensated}));
}

bool Session::setEffect(int effect)
{
    return setLighting(RgbEffect, bytes({std::clamp(effect, 0, EffectKeyRipple)}));
}

std::optional<int> Session::effect()
{
    const auto r = transact(bytes({CmdGet, ChannelRgbMatrix, RgbEffect}), 3);
    return r ? std::optional<int>(at(*r, 3)) : std::nullopt;
}

bool Session::setSpeed(int value)
{
    return setLighting(RgbSpeed, bytes({std::clamp(value, 0, 255)}));
}

bool Session::setColor(int hue, int saturation)
{
    return setLighting(RgbColor, bytes({std::clamp(hue, 0, 255), std::clamp(saturation, 0, 255)}));
}

bool Session::saveLighting()
{
    return transact(bytes({CmdSave, ChannelRgbMatrix}), 2).has_value();
}

std::optional<ReportRate> Session::reportRate()
{
    const auto protocol = vendorGet(VendorProtocol);
    const auto r = protocol ? vendorGet(VendorRate) : std::nullopt;
    if (!r || at(*protocol, 3) == 0)
        return std::nullopt;
    ReportRate rate;
    rate.separate = at(*protocol, 3) >= SeparateRatesProtocol;
    rate.usb = at(*r, rate.separate ? 6 : 3);
    rate.receiver = rate.separate ? at(*r, 11) : rate.usb;
    if (!rateFromDivider(rate.usb) || !rateFromDivider(rate.receiver))
        return std::nullopt;
    return rate;
}

bool Session::setReportRate(const ReportRate &rate)
{
    if (!rateFromDivider(rate.usb) || !rateFromDivider(rate.receiver))
        return false;
    return vendorSet(bytes({CmdVendor, VendorSetRate, rate.usb, rate.receiver, RateSteps - 1}));
}

std::optional<Debounce> Session::debounce()
{
    const auto r = vendorGet(VendorDebounce);
    if (!r || at(*r, 5) == 0)
        return std::nullopt;
    return Debounce{at(*r, 4), at(*r, 5)};
}

bool Session::setDebounce(const Debounce &debounce)
{
    if (debounce.press < 0 || debounce.press > DebounceMax || debounce.release < 1 || debounce.release > DebounceMax)
        return false;
    return vendorSet(bytes({CmdVendor, VendorSetDebounce, debounce.press, debounce.release}));
}

std::optional<SleepTimes> Session::sleepTimes()
{
    const auto r = vendorGet(VendorSleep);
    if (!r || word(*r, 3) < IdleMin || word(*r, 5) < SleepMin)
        return std::nullopt;
    return SleepTimes{word(*r, 3), word(*r, 5)};
}

bool Session::setSleepTimes(const SleepTimes &times)
{
    if (times.idle < IdleMin || times.idle > 0xFFFF || times.sleep < SleepMin || times.sleep > 0xFFFF)
        return false;
    return vendorSet(bytes({CmdVendor, VendorSetSleep, times.idle & 0xFF, times.idle >> 8, times.sleep & 0xFF, times.sleep >> 8}));
}

std::optional<QByteArray> Session::rgb(const QByteArray &request)
{
    const auto r = transact(bytes({CmdRgb}) + request, 2);
    return r && at(*r, 2) == 0 ? r : std::nullopt;
}

std::optional<Battery> Session::battery()
{
    const auto r = transact(bytes({CmdVendor, VendorBattery}), 2);
    if (!r || at(*r, 2) < 1 || at(*r, 2) > 100)
        return std::nullopt;
    return Battery{at(*r, 2), at(*r, 3) != 0};
}

std::optional<QByteArray> Session::matrix()
{
    const auto r = transact(bytes({CmdKeyboardValue, ValueMatrix, 0}), 2);
    if (!r)
        return std::nullopt;
    return r->mid(3, MatrixRows * MatrixRowBytes);
}

int Session::ledCount()
{
    const auto r = rgb(bytes({RgbLedCount}));
    return r ? at(*r, 3) : 0;
}

std::optional<QVector<int>> Session::ledRow(int row)
{
    const auto r = rgb(bytes({RgbLedIndex, row, 0xFF, 0xFF, 0x07}));
    if (!r)
        return std::nullopt;
    QVector<int> leds;
    for (int c = 0; c < MatrixColumns; ++c)
        leds.append(at(*r, 3 + c) == 0xFF ? -1 : at(*r, 3 + c));
    return leds;
}

std::optional<Canvas> Session::canvas(int leds)
{
    Canvas canvas;
    const auto type = rgb(bytes({RgbGetType}));
    if (!type)
        return std::nullopt;
    canvas.type = at(*type, 3);
    const auto colors = keyColors(leds);
    if (!colors)
        return std::nullopt;
    canvas.colors = *colors;
    for (int i = 0; i < leds; i += ZonesPerReport) {
        const int n = std::min(ZonesPerReport, leds - i);
        const auto r = rgb(bytes({RgbGetZones, i, n}));
        if (!r)
            return std::nullopt;
        canvas.zones += r->mid(3, n);
    }
    for (int zone = 0; zone < Zones; ++zone) {
        for (int i = 0; i < EffectsPerZone; i += EffectsPerReport) {
            const int n = std::min(EffectsPerReport, EffectsPerZone - i);
            const auto r = rgb(bytes({RgbGetZoneEffects, zone, i, n}));
            if (!r)
                return std::nullopt;
            canvas.effects[size_t(zone)] += r->mid(3, n * EffectEntrySize);
        }
    }
    return canvas;
}

bool Session::setCanvas(const Canvas &canvas)
{
    bool ok = setKeyType(canvas.type) && setKeyColors(0, canvas.colors) && setKeyZones(0, canvas.zones);
    for (int zone = 0; zone < Zones; ++zone)
        ok = setZoneEffects(zone, canvas.effects[size_t(zone)]) && ok;
    return ok;
}

std::optional<QByteArray> Session::keyColors(int leds)
{
    QByteArray colors;
    for (int i = 0; i < leds; i += ColorsPerReport) {
        const int n = std::min(ColorsPerReport, leds - i);
        const auto r = rgb(bytes({RgbGetColors, i, n}));
        if (!r)
            return std::nullopt;
        colors += r->mid(3, n * 3);
    }
    return colors;
}

bool Session::saveKeyColors()
{
    return rgb(bytes({RgbSave})).has_value();
}

bool Session::setKeyType(int type)
{
    return rgb(bytes({RgbSetType, type})).has_value();
}

bool Session::setKeyColors(int first, const QByteArray &hsv)
{
    const int count = int(hsv.size()) / 3;
    for (int i = 0; i < count; i += ColorsPerReport) {
        const int n = std::min(ColorsPerReport, count - i);
        if (!rgb(bytes({RgbSetColors, first + i, n}) + hsv.mid(i * 3, n * 3)))
            return false;
    }
    return true;
}

bool Session::setKeyZones(int first, const QByteArray &zones)
{
    for (int i = 0; i < zones.size(); i += ZonesPerReport) {
        const QByteArray part = zones.mid(i, ZonesPerReport);
        if (!rgb(bytes({RgbSetZones, first + i, int(part.size())}) + part))
            return false;
    }
    return true;
}

bool Session::setZoneEffects(int zone, const QByteArray &entries)
{
    const int count = int(entries.size()) / EffectEntrySize;
    for (int i = 0; i < count; i += EffectsPerReport) {
        const int n = std::min(EffectsPerReport, count - i);
        if (!rgb(bytes({RgbSetZoneEffects, zone, i, n}) + entries.mid(i * EffectEntrySize, n * EffectEntrySize)))
            return false;
    }
    return true;
}

}
