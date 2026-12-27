#pragma once

#include <QTimer>

#include <optional>

#include "Device.h"

namespace royuan {

struct Lighting {
    int mode = 1;
    int speed = 0;
    int brightness = 0;
    uint8_t option = 0;
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;
};

constexpr int MaxBrightness = 4;
constexpr int FastestSpeed = 4;

const char *modeName(int mode);
QByteArray getLighting();
QByteArray setLighting(const Lighting &l);
std::optional<Lighting> parseLighting(const QByteArray &reply);

}

namespace lamzu {

struct Charge {
    int percent;
    bool charging;
};

const char *modelName(uint16_t vendor, uint16_t product);
QByteArray batteryRequest();
bool pending(const QByteArray &reply);
std::optional<Charge> parseBattery(const QByteArray &reply);

}

class RoyuanKeyboard : public Device
{
    Q_OBJECT

public:
    using Device::Device;

    static bool matches(const HidrawInfo &info);

public Q_SLOTS:
    void start() override;
    void apply(const QString &id, const QJsonObject &change) override;

private:
    bool load();
    void render();

    Hidraw _dev;
    QTimer _timer{this};
    royuan::Lighting _lighting;
    QString _error;
};

class LamzuMouse : public Device
{
    Q_OBJECT

public:
    using Device::Device;

    static bool matches(const HidrawInfo &info);

public Q_SLOTS:
    void start() override;
    void apply(const QString &id, const QJsonObject &change) override;

private:
    void poll();

    Hidraw _dev;
    QTimer _timer{this};
    std::optional<lamzu::Charge> _charge;
};
