#pragma once

#include <QTimer>

#include "Device.h"

namespace steelseries {

struct Model {
    uint16_t product;
    const char *name;
    bool percent;
    bool wireless;
};

struct Charge {
    int percent;
    bool charging;
};

const Model *findModel(uint16_t product);
QByteArray batteryRequest(const Model &model);
std::optional<Charge> parseBattery(const Model &model, const QByteArray &reply);

}

class SteelSeriesMouse : public Device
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
    const steelseries::Model *_model = nullptr;
    std::optional<steelseries::Charge> _charge;
};
