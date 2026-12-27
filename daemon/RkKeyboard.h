#pragma once

#include <QTimer>

#include "AudioCapture.h"
#include "Device.h"
#include "RkProtocol.h"
#include "Spectrum.h"

class RkKeyboard : public Device
{
    Q_OBJECT

public:
    using Device::Device;

    static bool matches(const HidrawInfo &info);

public Q_SLOTS:
    void start() override;
    void apply(const QString &id, const QJsonObject &change) override;

private:
    void load();
    void save();
    bool send(const QByteArray &payload, int gapMs = 8, int tailMs = 50);
    void render();
    void startMusic();
    void stopMusic();
    void musicFrame();
    bool tested() const { return _node.product == 0x0089; }

    Hidraw _dev;
    rk::Lighting _lighting;
    bool _known = false;
    QString _error;
    bool _music = false;
    int _musicStyle = 0;
    bool _musicInvert = false;
    int _musicDepth = 100;
    bool _musicTempo = true;
    AudioCapture _audio{this};
    QTimer _frameTimer{this};
    spectrum::Analyzer _analyzer;
    spectrum::SceneRenderer _scenes;
    int _tick = 0;
};
