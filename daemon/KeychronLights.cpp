#include "KeychronLights.h"

#include <algorithm>
#include <cmath>

namespace keychron {

namespace {

constexpr float KeyPitchX = 13.0f;
constexpr float KeyPitchY = 12.2f;
constexpr float RingWidth = 1.3f;
constexpr float RingLife = 1.28f;
constexpr float RingDecay = 1.1f;
constexpr float FlashLife = 0.6f;
constexpr int MaxRings = 8;
constexpr float DarkRingLevel = 0.55f;
constexpr float CalmLevel = 0.42f;
constexpr float FlashDecay = 0.3f;
constexpr float Gamma = 2.2f;
constexpr float GoldenAngle = 0.618034f;

struct Point {
    uint8_t x;
    uint8_t y;
};

constexpr Point V5Ansi[] = {
    {0, 0}, {26, 0}, {39, 0}, {52, 0}, {65, 0}, {85, 0}, {98, 0}, {111, 0}, {124, 0}, {143, 0}, {158, 0},
    {171, 0}, {184, 0}, {196, 0}, {208, 0}, {228, 0}, {0, 15}, {13, 15}, {26, 15}, {39, 15}, {52, 15},
    {65, 15}, {78, 15}, {91, 15}, {104, 15}, {117, 15}, {130, 15}, {143, 15}, {158, 15}, {179, 15}, {197, 15},
    {210, 15}, {230, 15}, {240, 15}, {1, 26}, {14, 26}, {27, 26}, {40, 26}, {53, 26}, {66, 26}, {79, 26},
    {94, 26}, {105, 26}, {118, 26}, {131, 26}, {144, 26}, {159, 26}, {179, 26}, {197, 26}, {210, 26},
    {230, 26}, {2, 38}, {15, 38}, {28, 38}, {41, 38}, {54, 38}, {67, 38}, {80, 38}, {94, 38}, {106, 38},
    {119, 38}, {132, 38}, {150, 38}, {176, 38}, {197, 38}, {210, 38}, {230, 38}, {240, 32}, {3, 49}, {26, 49},
    {39, 49}, {52, 49}, {65, 49}, {78, 49}, {91, 49}, {104, 49}, {117, 49}, {130, 49}, {143, 49}, {164, 49},
    {185, 52}, {197, 49}, {210, 49}, {230, 49}, {240, 55}, {0, 61}, {13, 61}, {27, 61}, {79, 61}, {128, 61},
    {143, 61}, {158, 61}, {171, 64}, {185, 64}, {197, 61}, {210, 61}, {230, 61},
};

float smooth(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float keysPerSecond(int speed)
{
    return 4.0f + 0.24f * float(std::clamp(speed, 0, 100));
}

int slotFor(const LedPosition &led, float width, float height)
{
    const int col = std::clamp(int(std::lround(led.x / width * float(spectrum::Columns - 1))), 0, spectrum::Columns - 1);
    const int row = std::clamp(int(std::lround(led.y / height * float(spectrum::Rows - 1))), 0, spectrum::Rows - 1);
    return col * spectrum::Rows + row;
}

QVector<int> slotsFor(const QVector<LedPosition> &leds)
{
    float width = 1.0f, height = 1.0f;
    for (const LedPosition &p : leds) {
        width = std::max(width, p.x);
        height = std::max(height, p.y);
    }
    QVector<int> result;
    for (const LedPosition &p : leds)
        result.append(slotFor(p, width, height));
    return result;
}

float channel(const QByteArray &rgb, int slot, int c)
{
    return float(uint8_t(rgb[slot * 3 + c])) / 255.0f;
}

float peak(const QByteArray &rgb, int slot)
{
    return std::max({channel(rgb, slot, 0), channel(rgb, slot, 1), channel(rgb, slot, 2)});
}

}

KeyColor toKeyColor(float r, float g, float b)
{
    const float high = std::max({r, g, b});
    const float low = std::min({r, g, b});
    if (high <= 0.0f || high - low < 1e-4f)
        return {};
    const float span = high - low;
    float hue = high == r ? (g - b) / span : high == g ? 2.0f + (b - r) / span : 4.0f + (r - g) / span;
    hue = hue / 6.0f;
    hue -= std::floor(hue);
    return {uint8_t(int(std::lround(hue * 256.0f)) & 0xFF), uint8_t(std::lround(span / high * 255.0f))};
}

KeyColor toShadedColor(float r, float g, float b)
{
    KeyColor color = toKeyColor(r, g, b);
    color.value = uint8_t(std::lround(std::clamp(std::max({r, g, b}), 0.0f, 1.0f) * 255.0f));
    return color;
}

QVector<LedPosition> ledPositions(uint16_t product, const QVector<QVector<int>> &matrix, int leds)
{
    QVector<LedPosition> result(leds);
    if (product == 0x0C50 && leds == int(std::size(V5Ansi))) {
        for (int i = 0; i < leds; ++i)
            result[i] = {float(V5Ansi[i].x) / KeyPitchX, float(V5Ansi[i].y) / KeyPitchY};
        return result;
    }
    for (int row = 0; row < matrix.size(); ++row) {
        for (int col = 0; col < matrix[row].size(); ++col) {
            const int led = matrix[row][col];
            if (led >= 0 && led < leds)
                result[led] = {float(col), float(row)};
        }
    }
    return result;
}

void RippleField::press(const LedPosition &origin, const RippleStyle &style)
{
    QColor color = style.color;
    if (style.rainbow) {
        _hue = std::fmod(_hue + GoldenAngle, 1.0f);
        color = QColor::fromHsvF(_hue, 1.0f, 1.0f);
    }
    if (_rings.size() >= MaxRings)
        _rings.removeFirst();
    _rings.append({origin, 0.0f, 0.0f, color});
}

void RippleField::advance(float seconds, const RippleStyle &style)
{
    for (Ring &ring : _rings) {
        ring.age += seconds;
        ring.radius += seconds * keysPerSecond(style.speed);
    }
    _rings.removeIf([](const Ring &ring) { return ring.age >= RingLife; });
}

RippleField::Frame RippleField::render(const QVector<LedPosition> &leds, const RippleStyle &style) const
{
    if (style.shaded)
        return renderShaded(leds, style);
    const float base[3] = {style.background.redF(), style.background.greenF(), style.background.blueF()};
    Frame result;
    for (const LedPosition &led : leds) {
        float level = 0.0f;
        const Ring *strongest = nullptr;
        for (const Ring &ring : _rings) {
            const float distance = std::hypot(led.x - ring.origin.x, led.y - ring.origin.y);
            const float offset = (distance - ring.radius) / RingWidth;
            const float fade = 1.0f - smooth((ring.age / RingLife - 0.6f) / 0.4f);
            float value = std::min(1.0f, 1.6f * std::exp(-offset * offset) * std::exp(-ring.age / RingDecay) * fade);
            if (distance < 0.3f)
                value = std::max(value, 1.0f - smooth((ring.age - 0.25f) / (FlashLife - 0.25f)));
            if (value > level) {
                level = value;
                strongest = &ring;
            }
        }
        float rgb[3] = {base[0], base[1], base[2]};
        if (strongest) {
            const float mix = style.dark ? 1.0f : std::pow(level, 0.6f);
            const float target[3] = {strongest->color.redF(), strongest->color.greenF(), strongest->color.blueF()};
            for (int c = 0; c < 3; ++c)
                rgb[c] += (target[c] - rgb[c]) * mix;
        }
        result.colors.append(toKeyColor(rgb[0], rgb[1], rgb[2]));
        result.lit.append(level >= DarkRingLevel);
    }
    return result;
}

RippleField::Frame RippleField::renderShaded(const QVector<LedPosition> &leds, const RippleStyle &style) const
{
    const float calm = style.dark ? 0.0f : CalmLevel;
    const float base[3] = {style.background.redF() * calm, style.background.greenF() * calm, style.background.blueF() * calm};
    Frame result;
    result.lit.fill(true, leds.size());
    for (const LedPosition &led : leds) {
        float level = 0.0f, white = 0.0f;
        const Ring *strongest = nullptr;
        for (const Ring &ring : _rings) {
            const float distance = std::hypot(led.x - ring.origin.x, led.y - ring.origin.y);
            const float offset = (distance - ring.radius) / RingWidth;
            const float fade = 1.0f - smooth((ring.age / RingLife - 0.6f) / 0.4f);
            float value = std::min(1.0f, 1.6f * std::exp(-offset * offset) * std::exp(-ring.age / RingDecay) * fade);
            float flash = 0.0f;
            if (distance < 0.3f) {
                const float raw = 1.25f * std::exp(-ring.age / FlashDecay) * (1.0f - smooth((ring.age - 0.25f) / (FlashLife - 0.25f)));
                if (raw >= value) {
                    value = std::min(1.0f, raw);
                    flash = std::clamp((raw - 1.0f) * 4.0f, 0.0f, 1.0f);
                }
            }
            if (value > level) {
                level = value;
                white = flash;
                strongest = &ring;
            }
        }
        float rgb[3] = {base[0], base[1], base[2]};
        if (strongest) {
            const float mix = std::pow(level, 0.6f);
            const float target[3] = {strongest->color.redF(), strongest->color.greenF(), strongest->color.blueF()};
            for (int c = 0; c < 3; ++c) {
                rgb[c] += (target[c] - rgb[c]) * mix;
                rgb[c] += (1.0f - rgb[c]) * white;
            }
        }
        result.colors.append(toShadedColor(std::pow(rgb[0], Gamma), std::pow(rgb[1], Gamma), std::pow(rgb[2], Gamma)));
    }
    return result;
}

QVector<float> sharpen(const QVector<float> &levels, float depth)
{
    QVector<float> result = levels;
    for (float &level : result)
        level = std::pow(std::clamp(level, 0.0f, 1.0f), 1.6f) * depth;
    return result;
}

spectrum::Scene sceneForEffect(int effect)
{
    if (effect <= 2)
        return spectrum::Scene::Pulse;
    if (effect >= 14 && effect <= 17)
        return spectrum::Scene::Sparkle;
    if (effect >= 18 && effect <= 22)
        return spectrum::Scene::Ripples;
    return spectrum::Scene::Wave;
}

static MusicFrame threshold(const QByteArray &rgb, const QVector<LedPosition> &leds, float limit)
{
    MusicFrame frame;
    const QVector<int> slots_ = slotsFor(leds);
    for (int slot : slots_) {
        frame.colors.append(toKeyColor(channel(rgb, slot, 0), channel(rgb, slot, 1), channel(rgb, slot, 2)));
        frame.lit.append(peak(rgb, slot) >= limit);
    }
    return frame;
}

MusicFrame shadedFrame(const QByteArray &rgb, const QVector<LedPosition> &leds)
{
    MusicFrame frame;
    const QVector<int> ledSlots = slotsFor(leds);
    for (int slot : ledSlots)
        frame.colors.append(toShadedColor(channel(rgb, slot, 0), channel(rgb, slot, 1), channel(rgb, slot, 2)));
    frame.lit.fill(true, leds.size());
    return frame;
}

MusicFrame barsFrame(const QByteArray &rgb, const QVector<LedPosition> &leds)
{
    return threshold(rgb, leds, 0.5f);
}

MusicFrame sceneFrame(const QByteArray &rgb, const QVector<LedPosition> &leds, spectrum::Scene scene, bool inverted)
{
    const auto encoded = [](float v) { return std::pow(v, 2.2f); };
    if (scene == spectrum::Scene::Pulse || (scene == spectrum::Scene::Wave && !inverted)) {
        float sum = 0.0f, high = 0.0f;
        int count = 0;
        for (int slot = 0; slot < spectrum::Slots; ++slot) {
            const float v = std::pow(peak(rgb, slot), 1.0f / 2.2f);
            sum += v;
            high = std::max(high, v);
            ++count;
        }
        MusicFrame frame = threshold(rgb, leds, scene == spectrum::Scene::Pulse ? 0.0f : encoded(0.45f));
        frame.level = std::max(0.15f, scene == spectrum::Scene::Pulse ? high : std::min(1.0f, 1.5f * sum / float(count)));
        return frame;
    }
    return threshold(rgb, leds, encoded(inverted || scene == spectrum::Scene::Ripples ? 0.6f : 0.45f));
}

}
