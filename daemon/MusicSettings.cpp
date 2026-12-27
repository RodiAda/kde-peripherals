#include "MusicSettings.h"

#include <QSettings>

#include <algorithm>

#include "Device.h"

void MusicSettings::load(const QSettings &s)
{
    style = std::clamp(s.value(QStringLiteral("musicStyle"), 0).toInt(), 0, StyleByEffect);
    depth = std::clamp(s.value(QStringLiteral("musicDepth"), 100).toInt(), 10, 100);
    tempo = s.value(QStringLiteral("musicTempo"), true).toBool();
    invert = s.value(QStringLiteral("musicInvert"), false).toBool();
}

void MusicSettings::save(QSettings &s) const
{
    s.setValue(QStringLiteral("musicStyle"), style);
    s.setValue(QStringLiteral("musicDepth"), depth);
    s.setValue(QStringLiteral("musicTempo"), tempo);
    s.setValue(QStringLiteral("musicInvert"), invert);
}

bool MusicSettings::take(QJsonObject &change)
{
    const qsizetype before = change.size();
    if (change.contains(QStringLiteral("musicStyle")))
        style = std::clamp(change.take(QStringLiteral("musicStyle")).toInt(), 0, StyleByEffect);
    if (change.contains(QStringLiteral("musicDepth")))
        depth = std::clamp(change.take(QStringLiteral("musicDepth")).toInt(), 10, 100);
    if (change.contains(QStringLiteral("musicTempo")))
        tempo = change.take(QStringLiteral("musicTempo")).toBool();
    if (change.contains(QStringLiteral("musicInvert")))
        invert = change.take(QStringLiteral("musicInvert")).toBool();
    return change.size() != before;
}

void MusicSettings::appendControls(QJsonArray &controls, bool playing) const
{
    const QString tab = QStringLiteral("music");
    controls.append(toggle(QStringLiteral("music"), tab, QStringLiteral("Music visualization"), playing));
    if (!playing)
        return;
    controls.append(choice(QStringLiteral("musicStyle"), tab, QStringLiteral("Style"), style,
                           {option(StyleByEffect, QStringLiteral("By effect")), option(0, QStringLiteral("Spectrum")),
                            option(StyleRainbow, QStringLiteral("Rainbow")), option(StylePulse, QStringLiteral("Pulse"))}));
    controls.append(slider(QStringLiteral("musicDepth"), tab, QStringLiteral("Reaction strength"), depth, 10, 100, 10,
                           QStringLiteral("%")));
    if (style >= StylePulse)
        controls.append(toggle(QStringLiteral("musicTempo"), tab, QStringLiteral("Tempo follows the music"), tempo));
    controls.append(toggle(QStringLiteral("musicInvert"), tab, QStringLiteral("Dim to the music"), invert));
}
