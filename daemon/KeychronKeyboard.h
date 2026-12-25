#pragma once

#include <QTimer>

#include "Device.h"
#include "KeychronProtocol.h"

class KeychronKeyboard : public Device
{
    Q_OBJECT

public:
    using Device::Device;
    ~KeychronKeyboard() override;

    static bool matches(const HidrawInfo &info);

public Q_SLOTS:
    void start() override;
    void apply(const QString &id, const QJsonObject &change) override;

private:
    bool viaReceiver() const { return _node.product == keychron::ReceiverId; }
    bool findKeyboard();
    void poll();
    bool readAll();
    void saveNow();
    void render();
    QString applyChange(const QJsonObject &change);

    Hidraw _dev;
    keychron::Session _session{_dev};
    QTimer _timer{this};
    QTimer _saveTimer{this};
    const keychron::Model *_model = nullptr;
    bool _online = false;
    bool _loaded = false;
    bool _savePending = false;
    int _failures = 0;
    QString _firmware;
    QString _error;
    bool _keychronRgb = false;
    keychron::Lighting _lighting;
    std::optional<keychron::ReportRate> _rate;
    std::optional<keychron::Debounce> _debounce;
    std::optional<keychron::SleepTimes> _sleep;
};
