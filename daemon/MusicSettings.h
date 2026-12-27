#pragma once

#include <QJsonArray>
#include <QJsonObject>

class QSettings;

struct MusicSettings {
    static constexpr int StyleRainbow = 1;
    static constexpr int StylePulse = 2;
    static constexpr int StyleByEffect = 3;

    int style = 0;
    int depth = 100;
    bool tempo = true;
    bool invert = false;

    void load(const QSettings &settings);
    void save(QSettings &settings) const;
    bool take(QJsonObject &change);
    void appendControls(QJsonArray &controls, bool playing) const;
};
