#include "KeychronKeyboard.h"

#include <QColor>
#include <QJsonDocument>
#include <QSettings>
#include <QThread>

#include <algorithm>
#include <utility>

#include "Log.h"

using namespace keychron;

namespace {

constexpr int PollIntervalMs = 3000;
constexpr int SaveDelayMs = 1500;
constexpr qint64 BatteryIntervalMs = 60000;
constexpr int MaxFailures = 5;
constexpr int KeyScanMs = 8;
constexpr int RippleFrameMs = 25;
constexpr int MusicFrameMs = 40;
constexpr int ReceiverKeyScanMs = 24;
constexpr int ReceiverMusicFrameMs = 50;
constexpr int MaxMissedScans = 3;
constexpr int EffectSwitchMs = 40;
constexpr int TypeSolid = 0;
constexpr float IdleGlow = 0.08f;
const QString FirmwareHelpUrl = QStringLiteral("https://github.com/RodiAda/kde-peripherals#keychron-per-key-brightness");
constexpr int StyleByEffect = 3;
constexpr int StylePulse = 2;

int toPercent(int value)
{
    return (value * 100 + 127) / 255;
}

int fromPercent(int percent)
{
    return (std::clamp(percent, 0, 100) * 255 + 50) / 100;
}

QJsonArray minuteOptions(std::initializer_list<int> minutes, int currentSeconds)
{
    QList<int> seconds;
    for (int m : minutes)
        seconds.append(m * 60);
    if (!seconds.contains(currentSeconds))
        seconds.append(currentSeconds);
    std::sort(seconds.begin(), seconds.end());
    QJsonArray options;
    for (int s : std::as_const(seconds)) {
        const bool whole = s % 60 == 0;
        options.append(QJsonObject{{QStringLiteral("value"), s},
                                   {QStringLiteral("number"), whole ? s / 60 : s},
                                   {QStringLiteral("unit"), whole ? QStringLiteral("min") : QStringLiteral("s")}});
    }
    return options;
}

}

KeychronKeyboard::~KeychronKeyboard()
{
    stopAnimation();
    if (_savePending && _dev.isOpen())
        _session.saveLighting();
}

bool KeychronKeyboard::matches(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.vendor == VendorId && (info.product == ReceiverId || findModel(info.product))
        && info.hasUsagePage(RawUsagePage);
}

void KeychronKeyboard::start()
{
    if (!_dev.open(_node.node)) {
        qCWarning(lcPd) << "keychron:" << _node.node << _dev.errorString();
        Q_EMIT gone();
        return;
    }
    if (!viaReceiver()) {
        _model = findModel(_node.product);
        loadAnimation();
    }
    _saveTimer.setSingleShot(true);
    _saveTimer.setInterval(SaveDelayMs);
    connect(&_saveTimer, &QTimer::timeout, this, &KeychronKeyboard::saveNow);
    _animationTimer.setTimerType(Qt::PreciseTimer);
    connect(&_animationTimer, &QTimer::timeout, this, &KeychronKeyboard::tick);
    connect(&_audio, &AudioCapture::failed, this, [this](const QString &reason) {
        qCWarning(lcPd) << "keychron: audio capture stopped:" << reason;
        _wanted = Animation::None;
        stopAnimation();
        _error = QStringLiteral("Audio capture failed");
        render();
    });
    _timer.setInterval(PollIntervalMs);
    connect(&_timer, &QTimer::timeout, this, &KeychronKeyboard::poll);
    _timer.start();
    poll();
}

bool KeychronKeyboard::findKeyboard()
{
    const auto paired = _session.receiverSlots();
    if (!paired)
        return false;
    const Model *known = nullptr;
    bool connected = false;
    for (const Slot &slot : *paired) {
        const Model *m = slot.vendor == VendorId ? findModel(slot.product) : nullptr;
        if (m && (!known || (slot.connected && !connected))) {
            known = m;
            connected = slot.connected;
        }
    }
    if (known != _model) {
        suspendAnimation();
        _loaded = false;
        _model = known;
        if (_model)
            loadAnimation();
    }
    _online = connected;
    return true;
}

void KeychronKeyboard::poll()
{
    bool answered = false;
    if (viaReceiver()) {
        answered = findKeyboard();
        if (!_online) {
            suspendAnimation();
            _loaded = false;
        } else if (!_loaded) {
            _loaded = readAll();
        } else if (_running != Animation::None || _recheckLighting) {
            followLighting();
        }
    } else if (!_loaded) {
        answered = _loaded = readAll();
        _online = answered;
    } else if (followLighting()) {
        answered = _online = true;
    }
    if (_loaded && _battery && _sinceBattery.elapsed() > BatteryIntervalMs) {
        if (const auto battery = _session.battery())
            _battery = battery;
        _sinceBattery.start();
    }
    if (answered) {
        _failures = 0;
    } else if (++_failures >= MaxFailures) {
        _failures = 0;
        _online = false;
        _loaded = false;
        suspendAnimation();
    }
    render();
}

bool KeychronKeyboard::followLighting()
{
    const auto lighting = _session.lighting();
    if (!lighting)
        return false;
    if (lighting->effect == EffectIndicator)
        return true;
    _recheckLighting = false;
    if (_running == Animation::None) {
        if (!_savePending) {
            const bool entered = lighting->effect == EffectKeyRipple && _lighting.effect != EffectKeyRipple;
            _lighting = *lighting;
            if (entered)
                readRingColors();
        }
    } else if (lighting->effect != 0 && lighting->effect != animationEffect()) {
        _wanted = Animation::None;
        stopAnimation(false);
        _lighting = *lighting;
        saveAnimation();
    } else if (_running == Animation::Ripple) {
        _lighting.brightness = lighting->brightness;
    }
    return true;
}

bool KeychronKeyboard::readAll()
{
    recoverBackup();
    const auto lighting = _session.lighting();
    if (!lighting)
        return false;
    _recheckLighting = lighting->effect == EffectIndicator;
    _lighting = *lighting;
    _firmware = _session.firmware();
    _keychronRgb = _session.hasKeychronRgb();
    _rate = _session.reportRate();
    _debounce = _session.debounce();
    _sleep = _session.sleepTimes();
    _battery = _session.battery();
    _sinceBattery.start();
    if (_lighting.effect == EffectKeyRipple)
        readRingColors();
    if (_wanted != Animation::None && !_recheckLighting)
        startAnimation();
    return true;
}

void KeychronKeyboard::saveNow()
{
    if (!_savePending || _running != Animation::None)
        return;
    _savePending = false;
    const bool colorsSaved = !std::exchange(_saveKeyColors, false) || _session.saveKeyColors();
    if (!_session.saveLighting() || !colorsSaved) {
        qCWarning(lcPd) << "keychron: saving the lighting failed";
        _error = QStringLiteral("Write failed");
        render();
    }
}

void KeychronKeyboard::render()
{
    if (!_model) {
        publish({});
        return;
    }
    QJsonObject e;
    e[QStringLiteral("id")] = QStringLiteral("keychron:") + _node.physicalKey();
    e[QStringLiteral("kind")] = QStringLiteral("keyboard");
    e[QStringLiteral("vendor")] = QStringLiteral("Keychron");
    e[QStringLiteral("name")] = QString::fromLatin1(_model->name);
    e[QStringLiteral("transport")] = viaReceiver() ? QStringLiteral("dongle") : QStringLiteral("usb");
    e[QStringLiteral("online")] = _online;
    e[QStringLiteral("untested")] = !_model->tested;
    if (_battery) {
        e[QStringLiteral("battery")] = _battery->percent;
        e[QStringLiteral("charging")] = _battery->charging;
        e[QStringLiteral("bridgeBattery")] = true;
    }
    if (!_firmware.isEmpty())
        e[QStringLiteral("firmware")] = _firmware;
    if (!_error.isEmpty())
        e[QStringLiteral("error")] = _error;
    if (!_online || !_loaded) {
        publish({e});
        return;
    }

    QJsonArray effects;
    for (int i = 0; i < EffectCount; ++i)
        effects.append(option(i, QString::fromLatin1(effectName(i))));
    if (_keychronRgb) {
        effects.append(option(EffectPerKey, QString::fromLatin1(effectName(EffectPerKey))));
        effects.append(option(EffectMixed, QString::fromLatin1(effectName(EffectMixed))));
        if (_rippleStyle.shaded || _lighting.effect == EffectRipple || _lighting.effect == EffectKeyRipple)
            for (int e : {EffectRipple, EffectKeyRipple})
                effects.append(option(e, QString::fromLatin1(effectName(e))));
    }
    if (_lighting.effect >= effects.size())
        effects.append(option(_lighting.effect, QStringLiteral("Custom")));

    QJsonArray controls;
    const bool ripple = _running == Animation::Ripple;
    if (!ripple)
        controls.append(choice(QStringLiteral("effect"), QStringLiteral("lighting"), QStringLiteral("Effect"), _lighting.effect, effects));
    if (_lighting.effect != 0 || _running != Animation::None)
        controls.append(slider(QStringLiteral("brightness"), QStringLiteral("lighting"), QStringLiteral("Brightness"),
                               toPercent(_lighting.brightness), 0, 100, 1, QStringLiteral("%")));
    if (!ripple && effectHasSpeed(_lighting.effect))
        controls.append(slider(QStringLiteral("speed"), QStringLiteral("lighting"), QStringLiteral("Speed"),
                               toPercent(_lighting.speed), 0, 100, 1, QStringLiteral("%")));
    if (!ripple && effectHasColor(_lighting.effect))
        controls.append(color(QStringLiteral("color"), QStringLiteral("lighting"), QStringLiteral("Color"),
                              QColor::fromHsvF(float(_lighting.hue) / 256.0f, float(_lighting.saturation) / 255.0f, 1.0f).name()));
    if (!ripple && _lighting.effect == EffectKeyRipple) {
        controls.append(toggle(QStringLiteral("ringsVaried"), QStringLiteral("lighting"), QStringLiteral("Different ring colors"), _ringsVaried));
        if (!_ringsVaried)
            controls.append(color(QStringLiteral("ringColor"), QStringLiteral("lighting"), QStringLiteral("Ring color"), _ringColor.name()));
    }
    if (_keychronRgb)
        renderAnimation(controls);
    if (_rate) {
        QJsonArray rates;
        for (int d = RateSteps - 1; d >= 0; --d)
            rates.append(option(rateFromDivider(d)));
        controls.append(choice(QStringLiteral("pollingRate"), QStringLiteral("performance"), QStringLiteral("Polling rate"),
                               rateFromDivider(viaReceiver() ? _rate->receiver : _rate->usb), rates, QStringLiteral("Hz")));
    }
    if (_debounce) {
        controls.append(slider(QStringLiteral("debouncePress"), QStringLiteral("performance"), QStringLiteral("Press debounce"),
                               _debounce->press, 0, DebounceMax, 1, QStringLiteral("ms")));
        controls.append(slider(QStringLiteral("debounceRelease"), QStringLiteral("performance"), QStringLiteral("Release debounce"),
                               _debounce->release, 1, DebounceMax, 1, QStringLiteral("ms")));
    }
    if (_sleep) {
        controls.append(choice(QStringLiteral("idle"), QStringLiteral("power"), QStringLiteral("Lighting off after"), _sleep->idle,
                               minuteOptions({1, 3, 5, 10, 30}, _sleep->idle)));
        controls.append(choice(QStringLiteral("sleep"), QStringLiteral("power"), QStringLiteral("Sleep after"), _sleep->sleep,
                               minuteOptions({10, 30, 60, 120, 240}, _sleep->sleep)));
    }
    e[QStringLiteral("controls")] = controls;
    publish({e});
}

void KeychronKeyboard::apply(const QString &, const QJsonObject &input)
{
    QJsonObject change = input;
    if (!_online || !_loaded) {
        _error = QStringLiteral("Device is asleep");
        render();
        return;
    }
    _error = applyAnimation(change);
    if (_error.isEmpty())
        _error = applyChange(change);
    if (!_error.isEmpty()) {
        qCWarning(lcPd) << "keychron apply:" << _error << QJsonDocument(change).toJson(QJsonDocument::Compact);
        if (const auto lighting = _session.lighting(); lighting && _running == Animation::None)
            _lighting = *lighting;
    }
    render();
}

QString KeychronKeyboard::applyChange(const QJsonObject &change)
{
    const QString failed = QStringLiteral("Write failed");
    const auto number = [&change](const char *key) -> std::optional<int> {
        const QJsonValue v = change.value(QLatin1String(key));
        return v.isDouble() ? std::optional<int>(v.toInt()) : std::nullopt;
    };
    const auto lightingChanged = [this] {
        _savePending = true;
        if (_running == Animation::None)
            _saveTimer.start();
        else
            storeBackup();
    };

    if (const auto v = number("effect")) {
        if (*v < 0 || *v > (!_keychronRgb ? EffectCount - 1 : _rippleStyle.shaded ? EffectKeyRipple : EffectMixed))
            return QStringLiteral("Invalid value");
        if (_running == Animation::None && !_session.setEffect(*v))
            return failed;
        if (_running == Animation::None && *v > EffectMixed && _session.effect() != *v) {
            _session.setEffect(_lighting.effect);
            return QStringLiteral("This firmware does not have this effect");
        }
        _lighting.effect = *v;
        if (*v == EffectKeyRipple)
            readRingColors();
        lightingChanged();
    }
    if (const auto v = number("brightness")) {
        const int raw = fromPercent(*v);
        if (_running != Animation::Music && !_session.setBrightness(raw))
            return failed;
        _lighting.brightness = raw;
        lightingChanged();
    }
    if (const auto v = number("speed")) {
        const int raw = fromPercent(*v);
        if (_running == Animation::None && !_session.setSpeed(raw))
            return failed;
        _lighting.speed = raw;
        lightingChanged();
    }
    if (change.contains(QStringLiteral("color"))) {
        const QColor c(change.value(QStringLiteral("color")).toString());
        if (!c.isValid())
            return QStringLiteral("Invalid value");
        const int hue = std::max(0, qRound(c.hsvHueF() * 256.0f)) % 256;
        const int saturation = qRound(c.hsvSaturationF() * 255.0f);
        if (_running == Animation::None && !_session.setColor(hue, saturation))
            return failed;
        _lighting.hue = hue;
        _lighting.saturation = saturation;
        lightingChanged();
    }
    if (change.contains(QStringLiteral("ringsVaried")) || change.contains(QStringLiteral("ringColor"))) {
        const QString error = applyRingColors(change);
        if (!error.isEmpty())
            return error;
        _saveKeyColors = true;
        lightingChanged();
    }
    if (const auto v = number("pollingRate"); v && _rate) {
        const int divider = dividerFromRate(*v);
        if (divider < 0)
            return QStringLiteral("Unsupported polling rate");
        ReportRate next = *_rate;
        if (viaReceiver() && next.separate)
            next.receiver = divider;
        else
            next.usb = divider;
        if (!next.separate)
            next.receiver = next.usb;
        if (!_session.setReportRate(next)) {
            const auto actual = _session.reportRate();
            if (!actual || actual->usb != next.usb || actual->receiver != next.receiver)
                return failed;
        }
        _rate = next;
    }
    if ((change.contains(QStringLiteral("debouncePress")) || change.contains(QStringLiteral("debounceRelease"))) && _debounce) {
        const Debounce next{number("debouncePress").value_or(_debounce->press), number("debounceRelease").value_or(_debounce->release)};
        if (!_session.setDebounce(next))
            return failed;
        _debounce = next;
    }
    if ((change.contains(QStringLiteral("idle")) || change.contains(QStringLiteral("sleep"))) && _sleep) {
        SleepTimes next{number("idle").value_or(_sleep->idle), number("sleep").value_or(_sleep->sleep)};
        if (next.sleep < next.idle) {
            if (change.contains(QStringLiteral("sleep")))
                next.idle = next.sleep;
            else
                next.sleep = next.idle;
        }
        if (!_session.setSleepTimes(next))
            return failed;
        _sleep = next;
    }
    return {};
}

QString KeychronKeyboard::settingsGroup() const
{
    return QStringLiteral("keychron-%1").arg(_model ? _model->product : _node.product, 4, 16, QLatin1Char('0'));
}

bool KeychronKeyboard::usesZones() const
{
    if (_rippleStyle.shaded)
        return false;
    return _running == Animation::Music || (_running == Animation::Ripple && _rippleStyle.dark);
}

int KeychronKeyboard::animationEffect() const
{
    return usesZones() ? EffectMixed : EffectPerKey;
}

void KeychronKeyboard::loadAnimation()
{
    QSettings s;
    s.beginGroup(settingsGroup());
    const QString animation = s.value(QStringLiteral("animation")).toString();
    _wanted = animation == QLatin1String("ripple") ? Animation::Ripple
        : animation == QLatin1String("music") ? Animation::Music
                                              : Animation::None;
    _rippleStyle.background = QColor(s.value(QStringLiteral("rippleBackground"), QStringLiteral("#ffffff")).toString());
    _rippleStyle.color = QColor(s.value(QStringLiteral("rippleColor"), QStringLiteral("#ff4800")).toString());
    _rippleStyle.rainbow = s.value(QStringLiteral("rippleRainbow"), true).toBool();
    _rippleStyle.shaded = s.value(QStringLiteral("perKeyBrightness"), false).toBool();
    _rippleStyle.dark = s.value(QStringLiteral("rippleDark"), false).toBool();
    _rippleStyle.speed = std::clamp(s.value(QStringLiteral("rippleSpeed"), 50).toInt(), 0, 100);
    _musicStyle = std::clamp(s.value(QStringLiteral("musicStyle"), 0).toInt(), 0, StyleByEffect);
    _musicDepth = std::clamp(s.value(QStringLiteral("musicDepth"), 100).toInt(), 10, 100);
    _musicTempo = s.value(QStringLiteral("musicTempo"), true).toBool();
    _musicInvert = s.value(QStringLiteral("musicInvert"), false).toBool();
}

void KeychronKeyboard::saveAnimation()
{
    QSettings s;
    s.beginGroup(settingsGroup());
    s.setValue(QStringLiteral("animation"), _wanted == Animation::Ripple ? QStringLiteral("ripple")
                                                : _wanted == Animation::Music ? QStringLiteral("music")
                                                                              : QStringLiteral("off"));
    s.setValue(QStringLiteral("rippleBackground"), _rippleStyle.background.name());
    s.setValue(QStringLiteral("rippleColor"), _rippleStyle.color.name());
    s.setValue(QStringLiteral("rippleRainbow"), _rippleStyle.rainbow);
    s.setValue(QStringLiteral("perKeyBrightness"), _rippleStyle.shaded);
    s.setValue(QStringLiteral("rippleDark"), _rippleStyle.dark);
    s.setValue(QStringLiteral("rippleSpeed"), _rippleStyle.speed);
    s.setValue(QStringLiteral("musicStyle"), _musicStyle);
    s.setValue(QStringLiteral("musicDepth"), _musicDepth);
    s.setValue(QStringLiteral("musicTempo"), _musicTempo);
    s.setValue(QStringLiteral("musicInvert"), _musicInvert);
}

void KeychronKeyboard::storeBackup()
{
    QSettings s;
    s.beginGroup(settingsGroup() + QStringLiteral("-backup"));
    s.setValue(QStringLiteral("lighting"), QVariantList{_lighting.brightness, _lighting.effect, _lighting.speed, _lighting.hue, _lighting.saturation});
    s.setValue(QStringLiteral("type"), _canvas.type);
    s.setValue(QStringLiteral("colors"), _canvas.colors);
    s.setValue(QStringLiteral("zones"), _canvas.zones);
    for (int zone = 0; zone < Zones; ++zone)
        s.setValue(QStringLiteral("effects%1").arg(zone), _canvas.effects[size_t(zone)]);
    s.endGroup();
    s.sync();
}

void KeychronKeyboard::recoverBackup()
{
    const QString group = settingsGroup() + QStringLiteral("-backup");
    QSettings s;
    s.beginGroup(group);
    const QVariantList values = s.value(QStringLiteral("lighting")).toList();
    if (values.size() != 5)
        return;
    const auto current = _session.lighting();
    if (!current)
        return;
    _canvas.type = s.value(QStringLiteral("type")).toInt();
    _canvas.colors = s.value(QStringLiteral("colors")).toByteArray();
    _canvas.zones = s.value(QStringLiteral("zones")).toByteArray();
    for (int zone = 0; zone < Zones; ++zone)
        _canvas.effects[size_t(zone)] = s.value(QStringLiteral("effects%1").arg(zone)).toByteArray();
    bool ok = _session.setCanvas(_canvas);
    if (current->effect == EffectPerKey || current->effect == EffectMixed || current->effect == EffectIndicator) {
        _lighting = {values[0].toInt(), values[1].toInt(), values[2].toInt(), values[3].toInt(), values[4].toInt()};
        ok = restoreLighting() && ok;
    }
    s.endGroup();
    if (ok)
        s.remove(group);
    qCInfo(lcPd) << "keychron: restored the lighting left by an interrupted animation" << ok;
}

bool KeychronKeyboard::restoreLighting()
{
    bool ok = _session.setEffect(_lighting.effect);
    QThread::msleep(EffectSwitchMs);
    ok = _session.setSpeed(_lighting.speed) && ok;
    ok = _session.setColor(_lighting.hue, _lighting.saturation) && ok;
    return _session.setBrightness(_lighting.brightness) && ok;
}

void KeychronKeyboard::readRingColors()
{
    const auto colors = _session.keyColors(_session.ledCount());
    if (!colors || colors->size() < 3)
        return;
    _ringsVaried = false;
    for (int i = 3; i + 1 < colors->size(); i += 3)
        _ringsVaried = _ringsVaried || colors->at(i) != colors->at(0) || colors->at(i + 1) != colors->at(1);
    if (!_ringsVaried)
        _ringColor = QColor::fromHsvF(float(uint8_t(colors->at(0))) / 256.0f, float(uint8_t(colors->at(1))) / 255.0f, 1.0f);
}

QString KeychronKeyboard::applyRingColors(const QJsonObject &change)
{
    constexpr int HueStep = 97;
    if (_running != Animation::None)
        return QStringLiteral("Invalid value");
    QColor ring = _ringColor;
    bool varied = false;
    if (const QJsonValue v = change.value(QStringLiteral("ringsVaried")); v.isBool())
        varied = v.toBool();
    if (change.contains(QStringLiteral("ringColor"))) {
        ring = QColor(change.value(QStringLiteral("ringColor")).toString());
        if (!ring.isValid())
            return QStringLiteral("Invalid value");
    }
    const int leds = _session.ledCount();
    const KeyColor single = toKeyColor(ring.redF(), ring.greenF(), ring.blueF());
    QByteArray hsv;
    for (int i = 0; i < leds; ++i) {
        hsv.append(char(varied ? (i * HueStep) & 0xFF : single.hue));
        hsv.append(char(varied ? 255 : single.saturation));
        hsv.append(char(255));
    }
    if (leds <= 0 || !_session.setKeyColors(0, hsv))
        return QStringLiteral("Write failed");
    _ringColor = ring;
    _ringsVaried = varied;
    return {};
}

bool KeychronKeyboard::loadLayout()
{
    if (!_positions.isEmpty())
        return true;
    const int leds = _session.ledCount();
    if (leds <= 0 || leds > MatrixRows * MatrixColumns)
        return false;
    QVector<QVector<int>> rows;
    for (int row = 0; row < MatrixRows; ++row) {
        const auto r = _session.ledRow(row);
        if (!r)
            return false;
        rows.append(*r);
    }
    _matrixLeds = rows;
    _positions = ledPositions(_model->product, rows, leds);
    return true;
}

bool KeychronKeyboard::startAnimation()
{
    if (_running != Animation::None)
        stopAnimation();
    if (!_keychronRgb || !loadLayout())
        return false;
    const int leds = int(_positions.size());
    const auto canvas = _session.canvas(leds);
    if (!canvas)
        return false;
    _canvas = *canvas;
    storeBackup();
    _running = _wanted;
    _sentColors.clear();
    _sentZones.clear();
    _sentLevel = -1;
    _keys.clear();
    _ripples.clear();
    bool ok = _session.setKeyType(TypeSolid);
    if (usesZones()) {
        const auto entry = [](int effect, int speed) {
            QByteArray e(EffectsPerZone * EffectEntrySize, '\0');
            e[0] = char(effect);
            e[3] = char(speed);
            e[4] = char(5000 & 0xFF);
            e[5] = char(5000 >> 8);
            return e;
        };
        ok = _session.setZoneEffects(0, entry(EffectPerKey, 127)) && _session.setZoneEffects(1, entry(EffectReactiveSimple, 255)) && ok;
        ok = sendZones(QVector<bool>(leds, false)) && _session.setEffect(EffectMixed) && ok;
    } else if (_running == Animation::Ripple) {
        ok = sendRipple() && _session.setEffect(EffectPerKey) && ok;
    } else {
        ok = sendColors(QVector<KeyColor>(leds, KeyColor{0, 0, 0})) && _session.setEffect(EffectPerKey) && ok;
    }
    if (_running == Animation::Music)
        _audio.start();
    if (_running == Animation::Music)
        _animationTimer.setInterval(viaReceiver() ? ReceiverMusicFrameMs : MusicFrameMs);
    else
        _animationTimer.setInterval(viaReceiver() ? ReceiverKeyScanMs : KeyScanMs);
    _missedScans = 0;
    if (!ok) {
        stopAnimation();
        return false;
    }
    _sinceFrame.start();
    _animationTimer.start();
    return true;
}

void KeychronKeyboard::stopAnimation(bool restore)
{
    _animationTimer.stop();
    _audio.stop();
    if (_running == Animation::None)
        return;
    _running = Animation::None;
    if (!_dev.isOpen())
        return;
    bool ok = !restore || restoreLighting();
    ok = _session.setCanvas(_canvas) && ok;
    if (ok)
        QSettings().remove(settingsGroup() + QStringLiteral("-backup"));
    else
        qCWarning(lcPd) << "keychron: could not restore the lighting";
    if (_savePending)
        _saveTimer.start();
}

void KeychronKeyboard::suspendAnimation()
{
    _animationTimer.stop();
    _audio.stop();
    _running = Animation::None;
}

void KeychronKeyboard::tick()
{
    if (_running == Animation::Ripple) {
        scanKeys();
        if (_sinceFrame.elapsed() >= RippleFrameMs)
            drawRipple();
    } else if (_running == Animation::Music) {
        drawMusic();
    }
}

void KeychronKeyboard::scanKeys()
{
    const auto keys = _session.matrix();
    if (!keys) {
        if (++_missedScans >= MaxMissedScans) {
            suspendAnimation();
            _loaded = false;
        }
        return;
    }
    _missedScans = 0;
    if (_keys.size() == keys->size()) {
        for (int row = 0; row < MatrixRows; ++row) {
            for (int col = 0; col < MatrixColumns; ++col) {
                const int index = row * MatrixRowBytes + MatrixRowBytes - 1 - col / 8;
                const uint8_t mask = uint8_t(1u << (col % 8));
                if (!(uint8_t(keys->at(index)) & mask) || (uint8_t(_keys.at(index)) & mask))
                    continue;
                if (const int led = _matrixLeds[row][col]; led >= 0 && led < _positions.size())
                    _ripples.press(_positions[led], _rippleStyle);
            }
        }
    }
    _keys = *keys;
}

void KeychronKeyboard::drawRipple()
{
    const float seconds = std::min(0.1f, float(_sinceFrame.restart()) / 1000.0f);
    if (!_ripples.active())
        return;
    _ripples.advance(seconds, _rippleStyle);
    sendRipple();
}

bool KeychronKeyboard::sendRipple()
{
    const RippleField::Frame frame = _ripples.render(_positions, _rippleStyle);
    return sendColors(frame.colors) && (!usesZones() || sendZones(frame.lit));
}

void KeychronKeyboard::drawMusic()
{
    const float seconds = std::min(0.1f, float(_sinceFrame.restart()) / 1000.0f);
    const auto levels = _analyzer.process(_audio.bands(spectrum::Columns));
    MusicFrame frame;
    if (_musicStyle == StyleByEffect || _musicStyle == StylePulse) {
        spectrum::Palette palette;
        palette.rainbow = _musicStyle == StylePulse || !effectHasColor(_lighting.effect);
        const QColor c = QColor::fromHsvF(float(_lighting.hue) / 256.0f, float(_lighting.saturation) / 255.0f, 1.0f);
        palette.red = c.redF();
        palette.green = c.greenF();
        palette.blue = c.blueF();
        const spectrum::Scene scene = _musicStyle == StylePulse ? spectrum::Scene::Pulse : sceneForEffect(_lighting.effect);
        const spectrum::Reaction reaction{float(_musicDepth) / 100.0f, _musicTempo, _musicInvert};
        const QByteArray rgb = _scenes.render(levels, scene, palette, 1.0f, seconds, reaction);
        frame = _rippleStyle.shaded ? shadedFrame(rgb, _positions) : sceneFrame(rgb, _positions, scene, _musicInvert);
    } else {
        const float depth = float(_musicDepth) / 100.0f;
        QVector<float> scaled = levels;
        for (float &level : scaled)
            level *= depth;
        if (!_rippleStyle.shaded)
            scaled = sharpen(levels, depth);
        const auto style = _musicStyle == 1 ? spectrum::Style::Rainbow : spectrum::Style::Bars;
        const QByteArray rgb = spectrum::frame(scaled, style, 1.0f, _tick++, _rippleStyle.shaded ? IdleGlow : 0.0f, _musicInvert);
        frame = _rippleStyle.shaded ? shadedFrame(rgb, _positions) : barsFrame(rgb, _positions);
    }
    if (sendColors(frame.colors) && (!usesZones() || sendZones(frame.lit)))
        sendLevel(frame.level);
    else if (++_missedScans >= MaxMissedScans) {
        suspendAnimation();
        _loaded = false;
    }
}

bool KeychronKeyboard::sendColors(const QVector<KeyColor> &colors)
{
    constexpr int Chunk = 9;
    for (int first = 0; first < colors.size(); first += Chunk) {
        const auto part = colors.mid(first, Chunk);
        if (_sentColors.size() == colors.size() && _sentColors.mid(first, Chunk) == part)
            continue;
        QByteArray hsv;
        for (const KeyColor &c : part) {
            hsv.append(char(c.hue));
            hsv.append(char(c.saturation));
            hsv.append(char(c.value));
        }
        if (!_session.setKeyColors(first, hsv)) {
            _sentColors.clear();
            return false;
        }
    }
    _sentColors = colors;
    return true;
}

bool KeychronKeyboard::sendZones(const QVector<bool> &lit)
{
    constexpr int Chunk = 28;
    QByteArray zones;
    for (bool on : lit)
        zones.append(char(on ? 0 : 1));
    for (int first = 0; first < zones.size(); first += Chunk) {
        const QByteArray part = zones.mid(first, Chunk);
        if (_sentZones.size() == zones.size() && _sentZones.mid(first, Chunk) == part)
            continue;
        if (!_session.setKeyZones(first, part)) {
            _sentZones.clear();
            return false;
        }
    }
    _sentZones = zones;
    return true;
}

void KeychronKeyboard::sendLevel(float level)
{
    const int raw = std::clamp(qRound(level * float(_lighting.brightness)), 0, 255);
    if (_sentLevel >= 0 && std::abs(raw - _sentLevel) < 2)
        return;
    if (_session.setBrightness(raw))
        _sentLevel = raw;
}

QString KeychronKeyboard::applyAnimation(QJsonObject &change)
{
    bool touched = false;
    const auto take = [&change, &touched](const char *key) -> std::optional<QJsonValue> {
        const QString k = QLatin1String(key);
        if (!change.contains(k))
            return std::nullopt;
        touched = true;
        return change.take(k);
    };
    const auto takeColor = [&take](const char *key, QColor &target) {
        if (const auto v = take(key)) {
            if (const QColor c(v->toString()); c.isValid())
                target = c;
        }
    };
    takeColor("rippleBackground", _rippleStyle.background);
    takeColor("rippleColor", _rippleStyle.color);
    if (const auto v = take("rippleRainbow"))
        _rippleStyle.rainbow = v->toBool();
    const bool wasDark = _rippleStyle.dark;
    const bool wasShaded = _rippleStyle.shaded;
    if (const auto v = take("perKeyBrightness"))
        _rippleStyle.shaded = v->toBool();
    if (const auto v = take("rippleDark"))
        _rippleStyle.dark = v->toBool();
    if (const auto v = take("rippleSpeed"))
        _rippleStyle.speed = std::clamp(v->toInt(), 0, 100);
    if (const auto v = take("musicStyle"))
        _musicStyle = std::clamp(v->toInt(), 0, StyleByEffect);
    if (const auto v = take("musicDepth"))
        _musicDepth = std::clamp(v->toInt(), 10, 100);
    if (const auto v = take("musicTempo"))
        _musicTempo = v->toBool();
    if (const auto v = take("musicInvert"))
        _musicInvert = v->toBool();
    Animation next = _wanted;
    if (const auto v = take("ripple"))
        next = v->toBool() ? Animation::Ripple : _wanted == Animation::Ripple ? Animation::None : _wanted;
    if (const auto v = take("music"))
        next = v->toBool() ? Animation::Music : _wanted == Animation::Music ? Animation::None : _wanted;
    if (!touched)
        return {};
    QString error;
    const bool backgroundChanged = (_rippleStyle.dark != wasDark && _running == Animation::Ripple)
        || (_rippleStyle.shaded != wasShaded && _running != Animation::None);
    if (next != _wanted || backgroundChanged) {
        std::swap(_wanted, next);
        const bool dark = std::exchange(_rippleStyle.dark, wasDark);
        const bool shaded = std::exchange(_rippleStyle.shaded, wasShaded);
        stopAnimation();
        _rippleStyle.dark = dark;
        _rippleStyle.shaded = shaded;
        if (_wanted != Animation::None && !startAnimation()) {
            _wanted = Animation::None;
            error = QStringLiteral("Write failed");
        }
    } else if (_running == Animation::Ripple) {
        sendRipple();
    }
    saveAnimation();
    return error;
}

void KeychronKeyboard::renderAnimation(QJsonArray &controls) const
{
    const QString lightingTab = QStringLiteral("lighting");
    const QString musicTab = QStringLiteral("music");
    controls.append(toggle(QStringLiteral("ripple"), lightingTab, QStringLiteral("Ripple on key press"), _running == Animation::Ripple));
    if (_running == Animation::Ripple) {
        controls.append(toggle(QStringLiteral("rippleDark"), lightingTab, QStringLiteral("Dark background"), _rippleStyle.dark));
        if (!_rippleStyle.dark)
            controls.append(color(QStringLiteral("rippleBackground"), lightingTab, QStringLiteral("Background color"), _rippleStyle.background.name()));
        controls.append(toggle(QStringLiteral("rippleRainbow"), lightingTab, QStringLiteral("Rainbow colors"), _rippleStyle.rainbow));
        if (!_rippleStyle.rainbow)
            controls.append(color(QStringLiteral("rippleColor"), lightingTab, QStringLiteral("Ripple color"), _rippleStyle.color.name()));
        controls.append(slider(QStringLiteral("rippleSpeed"), lightingTab, QStringLiteral("Ripple speed"), _rippleStyle.speed, 0, 100, 1,
                               QStringLiteral("%")));
    }
    const auto brightnessControls = [&](const QString &tab) {
        QJsonObject c = toggle(QStringLiteral("perKeyBrightness"), tab, QStringLiteral("Firmware with per-key brightness"), _rippleStyle.shaded);
        controls.append(c);
        if (!_rippleStyle.shaded)
            controls.append(link(QStringLiteral("firmwareHelp"), tab,
                                 QStringLiteral("With modified firmware these effects fade smoothly instead of switching keys on and off."), FirmwareHelpUrl));
    };
    if (_running == Animation::Ripple)
        brightnessControls(lightingTab);
    const bool music = _running == Animation::Music;
    controls.append(toggle(QStringLiteral("music"), musicTab, QStringLiteral("Music visualization"), music));
    if (!music)
        return;
    controls.append(choice(QStringLiteral("musicStyle"), musicTab, QStringLiteral("Style"), _musicStyle,
                           {option(StyleByEffect, QStringLiteral("By effect")), option(0, QStringLiteral("Spectrum")),
                            option(1, QStringLiteral("Rainbow")), option(StylePulse, QStringLiteral("Pulse"))}));
    controls.append(slider(QStringLiteral("musicDepth"), musicTab, QStringLiteral("Reaction strength"), _musicDepth, 10, 100, 10,
                           QStringLiteral("%")));
    if (_musicStyle >= StylePulse)
        controls.append(toggle(QStringLiteral("musicTempo"), musicTab, QStringLiteral("Tempo follows the music"), _musicTempo));
    controls.append(toggle(QStringLiteral("musicInvert"), musicTab, QStringLiteral("Dim to the music"), _musicInvert));
    brightnessControls(musicTab);
}
