#pragma once

#include <QElapsedTimer>
#include <QTimer>

#include "AudioCapture.h"
#include "Device.h"
#include "KeychronLights.h"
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
    enum class Animation { None, Ripple, Music };

    bool viaReceiver() const { return _node.product == keychron::ReceiverId; }
    bool findKeyboard();
    void poll();
    bool readAll();
    bool followLighting();
    void saveNow();
    void render();
    QString applyChange(const QJsonObject &change);
    QString applyAnimation(QJsonObject &change);
    QString settingsGroup() const;
    void loadAnimation();
    void saveAnimation();
    void storeBackup();
    void recoverBackup();
    bool loadLayout();
    bool startAnimation();
    void stopAnimation(bool restoreLighting = true);
    bool usesZones() const;
    int animationEffect() const;
    void suspendAnimation();
    void tick();
    void scanKeys();
    void drawRipple();
    bool sendRipple();
    void drawMusic();
    bool sendColors(const QVector<keychron::KeyColor> &colors);
    bool sendZones(const QVector<bool> &lit);
    void sendLevel(float level);
    bool restoreLighting();
    void readRingColors();
    QString applyRingColors(const QJsonObject &change);
    void renderAnimation(QJsonArray &controls) const;

    Hidraw _dev;
    keychron::Session _session{_dev};
    QTimer _timer{this};
    QTimer _saveTimer{this};
    const keychron::Model *_model = nullptr;
    bool _online = false;
    bool _loaded = false;
    bool _savePending = false;
    bool _saveKeyColors = false;
    bool _ringsVaried = true;
    QColor _ringColor = QColor(255, 72, 0);
    int _failures = 0;
    QString _firmware;
    QString _error;
    bool _keychronRgb = false;
    keychron::Lighting _lighting;
    std::optional<keychron::ReportRate> _rate;
    std::optional<keychron::Debounce> _debounce;
    std::optional<keychron::SleepTimes> _sleep;
    std::optional<keychron::Battery> _battery;
    QElapsedTimer _sinceBattery;

    Animation _wanted = Animation::None;
    Animation _running = Animation::None;
    keychron::Canvas _canvas;
    QVector<QVector<int>> _matrixLeds;
    QVector<keychron::LedPosition> _positions;
    QByteArray _keys;
    QTimer _animationTimer{this};
    QElapsedTimer _sinceFrame;
    keychron::RippleStyle _rippleStyle;
    keychron::RippleField _ripples;
    AudioCapture _audio{this};
    spectrum::Analyzer _analyzer;
    spectrum::SceneRenderer _scenes;
    QVector<keychron::KeyColor> _sentColors;
    QByteArray _sentZones;
    int _sentLevel = -1;
    int _tick = 0;
    int _missedScans = 0;
    bool _recheckLighting = false;
    int _musicStyle = 0;
    int _musicDepth = 100;
    bool _musicTempo = true;
    bool _musicInvert = false;
};
