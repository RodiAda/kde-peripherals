#pragma once

#include <QTimer>

#include <optional>

#include "Device.h"
#include "ViaProtocol.h"

class ViaKeyboard : public Device
{
    Q_OBJECT

public:
    using Device::Device;
    ~ViaKeyboard() override;

    static bool matches(const HidrawInfo &info);

public Q_SLOTS:
    void start() override;
    void apply(const QString &id, const QJsonObject &change) override;

private:
    std::optional<QByteArray> exchange(const QByteArray &request);
    std::optional<QByteArray> value(via::Value value);
    bool set(via::Value value, uint8_t first, uint8_t second = 0);
    bool detect();
    bool load();
    void save();
    void render();

    Hidraw _dev;
    QTimer _refresh{this};
    QTimer _save{this};
    std::optional<via::Channel> _channel;
    int _brightness = 0;
    int _effect = 0;
    int _speed = 0;
    QColor _color;
    QString _error;
};
