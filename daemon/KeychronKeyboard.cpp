#include "KeychronKeyboard.h"

#include <QColor>
#include <QJsonDocument>

#include <algorithm>

#include "Log.h"

using namespace keychron;

namespace {

constexpr int PollIntervalMs = 3000;
constexpr int SaveDelayMs = 1500;
constexpr int MaxFailures = 5;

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
    if (!viaReceiver())
        _model = findModel(_node.product);
    _saveTimer.setSingleShot(true);
    _saveTimer.setInterval(SaveDelayMs);
    connect(&_saveTimer, &QTimer::timeout, this, &KeychronKeyboard::saveNow);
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
    if (known != _model)
        _loaded = false;
    _model = known;
    _online = connected;
    return true;
}

void KeychronKeyboard::poll()
{
    bool answered = false;
    if (viaReceiver()) {
        answered = findKeyboard();
        if (!_online)
            _loaded = false;
        else if (!_loaded)
            _loaded = readAll();
    } else if (!_loaded) {
        answered = _loaded = readAll();
        _online = answered;
    } else if (const auto lighting = _session.lighting()) {
        answered = _online = true;
        if (!_savePending)
            _lighting = *lighting;
    }
    if (answered) {
        _failures = 0;
    } else if (++_failures >= MaxFailures) {
        _failures = 0;
        _online = false;
        _loaded = false;
    }
    render();
}

bool KeychronKeyboard::readAll()
{
    const auto lighting = _session.lighting();
    if (!lighting)
        return false;
    _lighting = *lighting;
    _firmware = _session.firmware();
    _keychronRgb = _session.hasKeychronRgb();
    _rate = _session.reportRate();
    _debounce = _session.debounce();
    _sleep = _session.sleepTimes();
    return true;
}

void KeychronKeyboard::saveNow()
{
    if (!_savePending)
        return;
    _savePending = false;
    if (!_session.saveLighting()) {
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
    e[QStringLiteral("untested")] = true;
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
    }
    if (_lighting.effect >= effects.size())
        effects.append(option(_lighting.effect, QStringLiteral("Custom")));

    QJsonArray controls;
    controls.append(choice(QStringLiteral("effect"), QStringLiteral("lighting"), QStringLiteral("Effect"), _lighting.effect, effects));
    if (_lighting.effect != 0)
        controls.append(slider(QStringLiteral("brightness"), QStringLiteral("lighting"), QStringLiteral("Brightness"),
                               toPercent(_lighting.brightness), 0, 100, 1, QStringLiteral("%")));
    if (effectHasSpeed(_lighting.effect))
        controls.append(slider(QStringLiteral("speed"), QStringLiteral("lighting"), QStringLiteral("Speed"),
                               toPercent(_lighting.speed), 0, 100, 1, QStringLiteral("%")));
    if (effectHasColor(_lighting.effect))
        controls.append(color(QStringLiteral("color"), QStringLiteral("lighting"), QStringLiteral("Color"),
                              QColor::fromHsvF(float(_lighting.hue) / 256.0f, float(_lighting.saturation) / 255.0f, 1.0f).name()));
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

void KeychronKeyboard::apply(const QString &, const QJsonObject &change)
{
    if (!_online || !_loaded) {
        _error = QStringLiteral("Device is asleep");
        render();
        return;
    }
    _error = applyChange(change);
    if (!_error.isEmpty()) {
        qCWarning(lcPd) << "keychron apply:" << _error << QJsonDocument(change).toJson(QJsonDocument::Compact);
        if (const auto lighting = _session.lighting())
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
        _saveTimer.start();
    };

    if (const auto v = number("effect")) {
        if (*v < 0 || *v > (_keychronRgb ? EffectMixed : EffectCount - 1))
            return QStringLiteral("Invalid value");
        if (!_session.setEffect(*v))
            return failed;
        _lighting.effect = *v;
        lightingChanged();
    }
    if (const auto v = number("brightness")) {
        const int raw = fromPercent(*v);
        if (!_session.setBrightness(raw))
            return failed;
        _lighting.brightness = raw;
        lightingChanged();
    }
    if (const auto v = number("speed")) {
        const int raw = fromPercent(*v);
        if (!_session.setSpeed(raw))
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
        if (!_session.setColor(hue, saturation))
            return failed;
        _lighting.hue = hue;
        _lighting.saturation = saturation;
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
