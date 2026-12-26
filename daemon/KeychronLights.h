#pragma once

#include <QByteArray>
#include <QColor>
#include <QVector>

#include "Spectrum.h"

namespace keychron {

struct LedPosition {
    float x = 0.0f;
    float y = 0.0f;
};

struct KeyColor {
    uint8_t hue = 0;
    uint8_t saturation = 0;
    uint8_t value = 255;
    bool operator==(const KeyColor &) const = default;
};

KeyColor toKeyColor(float r, float g, float b);
KeyColor toShadedColor(float r, float g, float b);
QVector<LedPosition> ledPositions(uint16_t product, const QVector<QVector<int>> &matrix, int leds);

struct RippleStyle {
    QColor background = Qt::white;
    QColor color = QColor(255, 72, 0);
    bool rainbow = true;
    bool dark = false;
    bool shaded = false;
    int speed = 50;
};

class RippleField
{
public:
    void press(const LedPosition &origin, const RippleStyle &style);
    void advance(float seconds, const RippleStyle &style);
    bool active() const { return !_rings.isEmpty(); }
    void clear() { _rings.clear(); }
    struct Frame {
        QVector<KeyColor> colors;
        QVector<bool> lit;
    };
    Frame render(const QVector<LedPosition> &leds, const RippleStyle &style) const;

private:
    struct Ring {
        LedPosition origin;
        float radius;
        float age;
        QColor color;
    };

    Frame renderShaded(const QVector<LedPosition> &leds, const RippleStyle &style) const;

    QVector<Ring> _rings;
    float _hue = 0.0f;
};

struct MusicFrame {
    QVector<KeyColor> colors;
    QVector<bool> lit;
    float level = 1.0f;
};

spectrum::Scene sceneForEffect(int effect);
QVector<float> sharpen(const QVector<float> &levels, float depth);
MusicFrame shadedFrame(const QByteArray &rgb, const QVector<LedPosition> &leds);
MusicFrame barsFrame(const QByteArray &rgb, const QVector<LedPosition> &leds);
MusicFrame sceneFrame(const QByteArray &rgb, const QVector<LedPosition> &leds, spectrum::Scene scene, bool inverted);

}
