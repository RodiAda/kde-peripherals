#include "ServiceSource.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QTcpSocket>

#include <algorithm>
#include <cstdlib>

#include "Log.h"

namespace {

constexpr int RefreshIntervalMs = 10000;
constexpr int CallTimeoutMs = 3000;
constexpr qsizetype MaxResponse = 8 * 1024 * 1024;

const QString RazerService = QStringLiteral("org.razer");
const QString RatbagService = QStringLiteral("org.freedesktop.ratbag1");

struct DpiPair {
    uint x = 0;
    uint y = 0;
};

QDBusArgument &operator<<(QDBusArgument &a, const DpiPair &p)
{
    a.beginStructure();
    a << p.x << p.y;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, DpiPair &p)
{
    a.beginStructure();
    a >> p.x >> p.y;
    a.endStructure();
    return a;
}

template<typename T>
QList<int> toInts(const QVariant &v)
{
    QList<int> out;
    const auto list = qdbus_cast<QList<T>>(v);
    for (T i : list)
        out.append(int(i));
    return out;
}

QStringList toPaths(const QVariant &v)
{
    QStringList out;
    const auto list = qdbus_cast<QList<QDBusObjectPath>>(v);
    for (const QDBusObjectPath &p : list)
        out.append(p.path());
    return out;
}

QJsonArray numbers(const QList<int> &values)
{
    QJsonArray out;
    for (int v : values)
        out.append(option(v));
    return out;
}

QJsonObject dpiControl(const QJsonArray &stages, int active, int min, int max, int step)
{
    return {{QStringLiteral("type"), QStringLiteral("dpi")},
            {QStringLiteral("key"), QStringLiteral("dpi")},
            {QStringLiteral("section"), QStringLiteral("performance")},
            {QStringLiteral("label"), QStringLiteral("DPI")},
            {QStringLiteral("stages"), stages},
            {QStringLiteral("active"), active},
            {QStringLiteral("min"), min},
            {QStringLiteral("max"), max},
            {QStringLiteral("step"), step},
            {QStringLiteral("fixedStages"), true},
            {QStringLiteral("maxStages"), stages.size()}};
}

bool activatable(const QDBusConnection &bus, const QString &service)
{
    if (!bus.interface())
        return false;
    if (bus.interface()->isServiceRegistered(service))
        return true;
    const QDBusReply<QStringList> names = bus.interface()->activatableServiceNames();
    return names.isValid() && names.value().contains(service);
}

}

Q_DECLARE_METATYPE(DpiPair)

namespace bridge {

struct Id {
    uint16_t vendor;
    uint16_t product;
};

static constexpr Id ratbagIds[] = {
    {0x04d9, 0xfa58}, {0x0b05, 0x1816}, {0x0b05, 0x1845}, {0x0b05, 0x1846}, {0x0b05, 0x1847}, {0x0b05, 0x1877},
    {0x0b05, 0x18b4}, {0x0b05, 0x18cd}, {0x0b05, 0x18e1}, {0x0b05, 0x18e3}, {0x0b05, 0x18e5}, {0x0b05, 0x1947},
    {0x0b05, 0x1949}, {0x0b05, 0x1958}, {0x0b05, 0x195c}, {0x0b05, 0x195e}, {0x0b05, 0x1960}, {0x0b05, 0x1977},
    {0x0b05, 0x1979}, {0x0b05, 0x1a03}, {0x0b05, 0x1a18}, {0x0b05, 0x1a1a}, {0x0b05, 0x1a66}, {0x0b05, 0x1a68},
    {0x0b05, 0x1a88}, {0x0b05, 0x1a92}, {0x0b05, 0x1a9b}, {0x0b05, 0x1ace}, {0x0b05, 0x1ad7}, {0x0b05, 0x1c56},
    {0x0b05, 0x1c57}, {0x1038, 0x1366}, {0x1038, 0x1369}, {0x1038, 0x1378}, {0x1038, 0x1384}, {0x1038, 0x1388},
    {0x1038, 0x1392}, {0x1038, 0x1394}, {0x1038, 0x1702}, {0x1038, 0x170a}, {0x1038, 0x170b}, {0x1038, 0x170c},
    {0x1038, 0x1710}, {0x1038, 0x1712}, {0x1038, 0x1714}, {0x1038, 0x1716}, {0x1038, 0x1718}, {0x1038, 0x171a},
    {0x1038, 0x171c}, {0x1038, 0x1720}, {0x1038, 0x1722}, {0x1038, 0x1724}, {0x1038, 0x1726}, {0x1038, 0x172b},
    {0x1038, 0x1814}, {0x1e7d, 0x2dbe}, {0x1e7d, 0x2dc2}, {0x1e7d, 0x2dcb}, {0x1e7d, 0x2e22}, {0x1e7d, 0x2e24},
    {0x1ea7, 0x4011}, {0x258a, 0x0012}, {0x258a, 0x0027}, {0x258a, 0x0029}, {0x258a, 0x0033}, {0x258a, 0x0036},
    {0x258a, 0x0051}, {0x258a, 0x1007}, {0x28da, 0x3101}, {0x3794, 0xa000},
};

bool needsRatbag(const HidrawInfo &info)
{
    return info.bus == 0x03 && std::any_of(std::begin(ratbagIds), std::end(ratbagIds), [&](const Id &id) {
        return id.vendor == info.vendor && id.product == info.product;
    });
}

QString kindOf(const HidrawInfo &info)
{
    if (info.descriptor.startsWith(QByteArray::fromHex("05010902")))
        return QStringLiteral("mouse");
    if (info.descriptor.startsWith(QByteArray::fromHex("05010906")))
        return QStringLiteral("keyboard");
    return {};
}

bool needsRazer(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.vendor == 0x1532 && info.interface == 0 && !kindOf(info).isEmpty();
}

bool needsCorsair(const HidrawInfo &info)
{
    return info.bus == 0x03 && info.vendor == 0x1B1C && info.interface == 0 && !kindOf(info).isEmpty();
}

std::optional<QJsonObject> parseHttp(const QByteArray &response)
{
    const qsizetype body = response.indexOf("\r\n\r\n");
    if (body < 0 || !response.startsWith("HTTP/1.") || response.mid(9, 3) != "200")
        return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(response.mid(body + 4));
    return doc.isObject() ? std::optional(doc.object()) : std::nullopt;
}

static constexpr int CorsairRates[] = {0, 125, 250, 500, 1000, 2000, 4000, 8000};

QJsonArray corsairEntries(const QJsonObject &devices, const QJsonObject &charge)
{
    QJsonArray entries;
    for (auto it = devices.begin(); it != devices.end(); ++it) {
        const QJsonObject d = it->toObject().value(QStringLiteral("GetDevice")).toObject();
        const QJsonObject profile = d.value(QStringLiteral("DeviceProfile")).toObject();
        const bool mouse = d.value(QStringLiteral("MaxDPI")).toInt() > 0;
        if (!mouse && !profile.contains(QStringLiteral("Keyboards")))
            continue;
        QJsonObject e;
        e[QStringLiteral("id")] = QStringLiteral("corsair:") + it.key();
        e[QStringLiteral("kind")] = mouse ? QStringLiteral("mouse") : QStringLiteral("keyboard");
        e[QStringLiteral("vendor")] = QStringLiteral("Corsair");
        e[QStringLiteral("name")] = d.value(QStringLiteral("product")).toString();
        e[QStringLiteral("untested")] = true;
        const QString firmware = d.value(QStringLiteral("firmware")).toString();
        if (!firmware.isEmpty())
            e[QStringLiteral("firmware")] = firmware;
        if (d.contains(QStringLiteral("Connected")))
            e[QStringLiteral("online")] = d.value(QStringLiteral("Connected")).toBool();
        const QJsonObject battery = charge.value(it.key()).toObject();
        const int level = battery.value(QStringLiteral("Level")).toInt();
        if (level > 0 && level <= 100) {
            e[QStringLiteral("battery")] = level;
            e[QStringLiteral("charging")] = battery.value(QStringLiteral("Charging")).toInt() == 1;
            e[QStringLiteral("bridgeBattery")] = true;
        }
        QJsonArray controls;
        const QJsonObject profiles = profile.value(QStringLiteral("Profiles")).toObject();
        QMap<int, int> stages;
        for (auto p = profiles.begin(); p != profiles.end(); ++p) {
            const QJsonObject stage = p->toObject();
            if (stage.contains(QStringLiteral("Value")) && !stage.value(QStringLiteral("Sniper")).toBool())
                stages.insert(p.key().toInt(), stage.value(QStringLiteral("Value")).toInt());
        }
        if (mouse) {
            for (auto s = stages.cbegin(); s != stages.cend(); ++s) {
                QJsonObject c = slider(QStringLiteral("dpi.%1").arg(s.key()), QStringLiteral("performance"),
                                       QStringLiteral("DPI %1").arg(s.key()), s.value(), std::max(100, d.value(QStringLiteral("MinDPI")).toInt()),
                                       d.value(QStringLiteral("MaxDPI")).toInt(), 50);
                controls.append(c);
            }
        }
        const QJsonObject rates = d.value(QStringLiteral("PollingRates")).toObject();
        QJsonArray options;
        for (int code = 1; code < int(std::size(CorsairRates)); ++code) {
            if (rates.contains(QString::number(code)))
                options.append(option(CorsairRates[code]));
        }
        const int rate = profile.value(QStringLiteral("PollingRate")).toInt();
        if (!options.isEmpty() && rate > 0 && rate < int(std::size(CorsairRates)))
            controls.append(choice(QStringLiteral("pollingRate"), QStringLiteral("performance"), QStringLiteral("Polling rate"),
                                   CorsairRates[rate], options, QStringLiteral("Hz")));
        if (profile.value(QStringLiteral("BrightnessSlider")).isDouble())
            controls.append(slider(QStringLiteral("brightness"), QStringLiteral("lighting"), QStringLiteral("Brightness"),
                                   profile.value(QStringLiteral("BrightnessSlider")).toInt(), 0, 100, 5, QStringLiteral("%")));
        e[QStringLiteral("controls")] = controls;
        entries.append(e);
    }
    return entries;
}

QJsonObject setupEntry(const HidrawInfo &info, const QString &vendor, const QString &service, const QString &url)
{
    const QString kind = kindOf(info);
    return {{QStringLiteral("id"), QStringLiteral("setup:") + info.physicalKey()},
            {QStringLiteral("kind"), kind.isEmpty() ? QStringLiteral("mouse") : kind},
            {QStringLiteral("vendor"), vendor},
            {QStringLiteral("name"), info.name},
            {QStringLiteral("transport"), QStringLiteral("usb")},
            {QStringLiteral("setupService"), service},
            {QStringLiteral("setupUrl"), url}};
}

}

void ServiceSource::start()
{
    connect(&_timer, &QTimer::timeout, this, [this] { refresh(); });
    _timer.start(RefreshIntervalMs);
    refresh();
}

std::optional<QVariantList> ServiceSource::call(const QDBusConnection &bus, const QString &service, const QString &path,
                                                const QString &interface, const QString &method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(service, path, interface, method);
    msg.setArguments(args);
    const QDBusMessage reply = bus.call(msg, QDBus::Block, CallTimeoutMs);
    if (reply.type() != QDBusMessage::ReplyMessage)
        return std::nullopt;
    return reply.arguments();
}

QJsonArray ServiceSource::missing(bool (*needs)(const HidrawInfo &), const QString &vendor, const QString &service,
                                  const QString &url)
{
    QHash<QString, HidrawInfo> found;
    for (const HidrawInfo &info : enumerateHidraw()) {
        if (!needs(info))
            continue;
        const auto it = found.constFind(info.physicalKey());
        if (it == found.cend() || info.interface < it->interface)
            found.insert(info.physicalKey(), info);
    }
    QJsonArray out;
    for (const HidrawInfo &info : std::as_const(found))
        out.append(bridge::setupEntry(info, vendor, service, url));
    return out;
}

std::optional<QVariant> RazerSource::get(const QString &path, const char *interface, const char *method)
{
    const auto r = call(QDBusConnection::sessionBus(), RazerService, path, QString::fromLatin1(interface),
                        QString::fromLatin1(method));
    if (!r || r->isEmpty())
        return std::nullopt;
    return r->first();
}

bool RazerSource::set(const QString &path, const char *interface, const char *method, const QVariantList &args)
{
    return call(QDBusConnection::sessionBus(), RazerService, path, QString::fromLatin1(interface),
                QString::fromLatin1(method), args).has_value();
}

void RazerSource::refresh()
{
    const QJsonArray connected = missing(&bridge::needsRazer, QStringLiteral("Razer"), QStringLiteral("OpenRazer"),
                                         QStringLiteral("https://openrazer.github.io/#download"));
    if (connected.isEmpty()) {
        publish({});
        return;
    }
    const auto serials = activatable(QDBusConnection::sessionBus(), RazerService)
        ? get(QStringLiteral("/org/razer"), "razer.devices", "getDevices")
        : std::nullopt;
    if (!serials) {
        publish(connected);
        return;
    }
    QJsonArray entries;
    for (const QString &serial : serials->toStringList()) {
        const QString path = QStringLiteral("/org/razer/device/") + serial;
        const QString type = get(path, "razer.device.misc", "getDeviceType").value_or(QVariant()).toString();
        const bool mouse = type == QLatin1String("mouse");
        if (!mouse && type != QLatin1String("keyboard") && type != QLatin1String("keypad"))
            continue;
        const QString id = QStringLiteral("razer:") + serial;
        QJsonObject e;
        e[QStringLiteral("id")] = id;
        e[QStringLiteral("kind")] = mouse ? QStringLiteral("mouse") : QStringLiteral("keyboard");
        e[QStringLiteral("vendor")] = QStringLiteral("Razer");
        e[QStringLiteral("name")] = get(path, "razer.device.misc", "getDeviceName").value_or(QVariant()).toString();
        e[QStringLiteral("untested")] = true;
        if (const auto firmware = get(path, "razer.device.misc", "getFirmware"))
            e[QStringLiteral("firmware")] = firmware->toString();
        if (const auto battery = get(path, "razer.device.power", "getBattery"); battery && battery->toDouble() >= 0) {
            e[QStringLiteral("battery")] = std::clamp(int(battery->toDouble() + 0.5), 0, 100);
            e[QStringLiteral("charging")] = get(path, "razer.device.power", "isCharging").value_or(false).toBool();
            e[QStringLiteral("bridgeBattery")] = true;
        }
        if (_errors.contains(id))
            e[QStringLiteral("error")] = _errors.value(id);
        QJsonArray controls;
        if (mouse) {
            const auto dpi = get(path, "razer.device.dpi", "getDPI");
            const QList<int> xy = dpi ? toInts<int>(*dpi) : QList<int>();
            const auto listed = get(path, "razer.device.dpi", "availableDPI");
            const QList<int> allowed = listed ? toInts<int>(*listed) : QList<int>();
            const int max = get(path, "razer.device.dpi", "maxDPI").value_or(0).toInt();
            if (!xy.isEmpty() && xy.first() > 0 && !allowed.isEmpty())
                controls.append(choice(QStringLiteral("dpiValue"), QStringLiteral("performance"), QStringLiteral("DPI"),
                                       xy.first(), numbers(allowed)));
            else if (!xy.isEmpty() && xy.first() > 0 && max > 0)
                controls.append(dpiControl({xy.first()}, 0, 100, max, 50));
            const int rate = get(path, "razer.device.misc", "getPollRate").value_or(0).toInt();
            const auto rates = get(path, "razer.device.misc", "getSupportedPollRates");
            QList<int> supported = rates ? toInts<ushort>(*rates) : QList<int>();
            if (supported.isEmpty())
                supported = {125, 500, 1000};
            if (rate > 0)
                controls.append(choice(QStringLiteral("pollingRate"), QStringLiteral("performance"),
                                       QStringLiteral("Polling rate"), rate, numbers(supported), QStringLiteral("Hz")));
        }
        if (const auto b = get(path, "razer.device.lighting.brightness", "getBrightness"))
            controls.append(slider(QStringLiteral("brightness"), QStringLiteral("lighting"), QStringLiteral("Brightness"),
                                   std::clamp(int(b->toDouble() + 0.5), 0, 100), 0, 100, 5, QStringLiteral("%")));
        e[QStringLiteral("controls")] = controls;
        entries.append(e);
    }
    publish(entries);
}

void RazerSource::apply(const QString &id, const QJsonObject &change)
{
    if (!id.startsWith(QLatin1String("razer:")))
        return;
    const QString path = QStringLiteral("/org/razer/device/") + id.mid(6);
    bool ok = true;
    if (change.contains(QStringLiteral("dpi"))) {
        const QJsonArray stages = change.value(QStringLiteral("dpi")).toObject().value(QStringLiteral("stages")).toArray();
        const int max = get(path, "razer.device.dpi", "maxDPI").value_or(0).toInt();
        if (stages.size() == 1 && max > 0) {
            const auto v = QVariant::fromValue(ushort(std::clamp(stages.first().toInt(), 100, max)));
            ok = set(path, "razer.device.dpi", "setDPI", {v, v}) && ok;
        }
    }
    if (change.contains(QStringLiteral("dpiValue")))
        ok = set(path, "razer.device.dpi", "setDPI",
                 {QVariant::fromValue(ushort(change.value(QStringLiteral("dpiValue")).toInt())), QVariant::fromValue(ushort(0))})
            && ok;
    if (change.contains(QStringLiteral("pollingRate")))
        ok = set(path, "razer.device.misc", "setPollRate",
                 {QVariant::fromValue(ushort(change.value(QStringLiteral("pollingRate")).toInt()))})
            && ok;
    if (change.contains(QStringLiteral("brightness")))
        ok = set(path, "razer.device.lighting.brightness", "setBrightness",
                 {double(std::clamp(change.value(QStringLiteral("brightness")).toInt(), 0, 100))})
            && ok;
    if (ok)
        _errors.remove(id);
    else
        _errors.insert(id, QStringLiteral("Write failed"));
    refresh();
}

std::optional<QJsonObject> CorsairSource::http(const QByteArray &method, const QByteArray &path, const QJsonObject &body)
{
    QTcpSocket socket;
    socket.connectToHost(QStringLiteral("127.0.0.1"), _port);
    if (!socket.waitForConnected(500))
        return std::nullopt;
    const QByteArray data = body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
    socket.write(method + ' ' + path + " HTTP/1.0\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: "
                 + QByteArray::number(data.size()) + "\r\n\r\n" + data);
    QByteArray response;
    const QDeadlineTimer deadline(CallTimeoutMs);
    while (response.size() < MaxResponse && socket.waitForReadyRead(int(deadline.remainingTime())))
        response += socket.readAll();
    response += socket.readAll();
    return bridge::parseHttp(response);
}

void CorsairSource::refresh()
{
    const QJsonArray connected = missing(&bridge::needsCorsair, QStringLiteral("Corsair"), QStringLiteral("OpenLinkHub"),
                                         QStringLiteral("https://github.com/jurkovic-nikola/OpenLinkHub#installation"));
    if (connected.isEmpty()) {
        publish({});
        return;
    }
    const auto devices = http("GET", "/api/devices/");
    if (!devices) {
        publish(connected);
        return;
    }
    const auto charge = http("GET", "/api/batteryStats");
    QJsonArray entries = bridge::corsairEntries(devices->value(QStringLiteral("devices")).toObject(),
                                                charge ? charge->value(QStringLiteral("data")).toObject() : QJsonObject());
    for (qsizetype i = 0; i < entries.size(); ++i) {
        QJsonObject e = entries[i].toObject();
        const QString id = e.value(QStringLiteral("id")).toString();
        if (_errors.contains(id)) {
            e[QStringLiteral("error")] = _errors.value(id);
            entries[i] = e;
        }
    }
    publish(entries);
}

void CorsairSource::apply(const QString &id, const QJsonObject &change)
{
    if (!id.startsWith(QLatin1String("corsair:")))
        return;
    const QString serial = id.mid(8);
    bool ok = true;
    auto post = [&](const QByteArray &path, QJsonObject body) {
        body[QStringLiteral("deviceId")] = serial;
        const auto reply = http("POST", path, body);
        ok = ok && reply && reply->value(QStringLiteral("status")).toInt() == 1;
    };
    QJsonObject stages;
    for (auto it = change.begin(); it != change.end(); ++it) {
        if (it.key().startsWith(QLatin1String("dpi.")))
            stages[it.key().mid(4)] = std::clamp(it->toInt(), 100, 50000);
    }
    if (!stages.isEmpty())
        post("/api/mouse/dpi", {{QStringLiteral("stages"), stages}});
    if (change.contains(QStringLiteral("pollingRate"))) {
        const auto *found = std::find(std::begin(bridge::CorsairRates) + 1, std::end(bridge::CorsairRates),
                                      change.value(QStringLiteral("pollingRate")).toInt());
        if (found != std::end(bridge::CorsairRates))
            post("/api/mouse/pollingRate", {{QStringLiteral("pollingRate"), int(found - std::begin(bridge::CorsairRates))}});
    }
    if (change.contains(QStringLiteral("brightness")))
        post("/api/brightness/gradual",
             {{QStringLiteral("brightness"), std::clamp(change.value(QStringLiteral("brightness")).toInt(), 0, 100)}});
    if (ok)
        _errors.remove(id);
    else
        _errors.insert(id, QStringLiteral("Write failed"));
    refresh();
}

QVariantMap RatbagSource::properties(const QString &path, const char *interface)
{
    const auto r = call(QDBusConnection::systemBus(), RatbagService, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                        QStringLiteral("GetAll"), {QString::fromLatin1(interface)});
    if (!r || r->isEmpty())
        return {};
    return qdbus_cast<QVariantMap>(r->first());
}

bool RatbagSource::setProperty(const QString &path, const char *interface, const char *name, const QVariant &value)
{
    return call(QDBusConnection::systemBus(), RatbagService, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("Set"),
                {QString::fromLatin1(interface), QString::fromLatin1(name), QVariant::fromValue(QDBusVariant(value))})
        .has_value();
}

QString RatbagSource::activeProfile(const QVariantMap &device, QVariantMap *out)
{
    for (const QString &path : toPaths(device.value(QStringLiteral("Profiles")))) {
        const QVariantMap p = properties(path, "org.freedesktop.ratbag1.Profile");
        if (p.value(QStringLiteral("IsActive")).toBool()) {
            *out = p;
            return path;
        }
    }
    return {};
}

QList<RatbagSource::Stage> RatbagSource::stagesOf(const QVariantMap &profile)
{
    QList<Stage> out;
    for (const QString &path : toPaths(profile.value(QStringLiteral("Resolutions")))) {
        const QVariantMap r = properties(path, "org.freedesktop.ratbag1.Resolution");
        Stage s;
        s.path = path;
        s.allowed = toInts<uint>(r.value(QStringLiteral("Resolutions")));
        s.active = r.value(QStringLiteral("IsActive")).toBool();
        QVariant value = r.value(QStringLiteral("Resolution"));
        while (value.metaType() == QMetaType::fromType<QDBusVariant>())
            value = value.value<QDBusVariant>().variant();
        if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
            s.pair = true;
            s.dpi = int(qdbus_cast<DpiPair>(value).x);
        } else {
            s.dpi = value.toInt();
        }
        if (s.dpi > 0 && !r.value(QStringLiteral("IsDisabled")).toBool())
            out.append(s);
    }
    return out;
}

void RatbagSource::refresh()
{
    static const bool registered = [] {
        qDBusRegisterMetaType<DpiPair>();
        return true;
    }();
    Q_UNUSED(registered)

    const QJsonArray connected = missing(&bridge::needsRatbag, QString(), QStringLiteral("ratbagd"),
                                         QStringLiteral("https://github.com/libratbag/libratbag/wiki/Installation"));
    if (connected.isEmpty()) {
        publish({});
        return;
    }
    if (!activatable(QDBusConnection::systemBus(), RatbagService)) {
        publish(connected);
        return;
    }
    QJsonArray entries;
    const QVariantMap manager = properties(QStringLiteral("/org/freedesktop/ratbag1"), "org.freedesktop.ratbag1.Manager");
    for (const QString &path : toPaths(manager.value(QStringLiteral("Devices")))) {
        const QVariantMap device = properties(path, "org.freedesktop.ratbag1.Device");
        if (device.isEmpty() || device.value(QStringLiteral("Model")).toString().contains(QLatin1String(":046d:")))
            continue;
        const QString id = QStringLiteral("ratbag:") + path;
        QJsonObject e;
        e[QStringLiteral("id")] = id;
        e[QStringLiteral("kind")] = QStringLiteral("mouse");
        e[QStringLiteral("name")] = device.value(QStringLiteral("Name")).toString();
        e[QStringLiteral("untested")] = true;
        const QString firmware = device.value(QStringLiteral("FirmwareVersion")).toString();
        if (!firmware.isEmpty())
            e[QStringLiteral("firmware")] = firmware;
        if (_errors.contains(id))
            e[QStringLiteral("error")] = _errors.value(id);
        QJsonArray controls;
        QVariantMap profile;
        if (!activeProfile(device, &profile).isEmpty()) {
            const QList<Stage> stages = stagesOf(profile);
            QJsonArray values;
            int active = 0;
            int min = 50;
            int max = 0;
            for (int i = 0; i < stages.size(); ++i) {
                values.append(stages[i].dpi);
                if (stages[i].active)
                    active = i;
                if (!stages[i].allowed.isEmpty()) {
                    min = *std::min_element(stages[i].allowed.begin(), stages[i].allowed.end());
                    max = std::max(max, *std::max_element(stages[i].allowed.begin(), stages[i].allowed.end()));
                }
            }
            if (!stages.isEmpty() && max > 0)
                controls.append(dpiControl(values, active, min, max, 50));
            const QList<int> rates = toInts<uint>(profile.value(QStringLiteral("ReportRates")));
            const int rate = profile.value(QStringLiteral("ReportRate")).toInt();
            if (!rates.isEmpty() && rate > 0)
                controls.append(choice(QStringLiteral("pollingRate"), QStringLiteral("performance"),
                                       QStringLiteral("Polling rate"), rate, numbers(rates), QStringLiteral("Hz")));
        }
        e[QStringLiteral("controls")] = controls;
        entries.append(e);
    }
    publish(entries);
}

void RatbagSource::apply(const QString &id, const QJsonObject &change)
{
    if (!id.startsWith(QLatin1String("ratbag:")))
        return;
    const QString path = id.mid(7);
    QVariantMap profile;
    const QString profilePath = activeProfile(properties(path, "org.freedesktop.ratbag1.Device"), &profile);
    if (profilePath.isEmpty())
        return;
    const QList<Stage> stages = stagesOf(profile);
    bool ok = true;
    int active = change.value(QStringLiteral("dpiActive")).toInt(-1);
    if (change.contains(QStringLiteral("dpi"))) {
        const QJsonObject dpi = change.value(QStringLiteral("dpi")).toObject();
        const QJsonArray wanted = dpi.value(QStringLiteral("stages")).toArray();
        active = dpi.value(QStringLiteral("active")).toInt(-1);
        ok = wanted.size() == stages.size();
        for (int i = 0; ok && i < stages.size(); ++i) {
            const uint v = uint(nearest(wanted[i].toInt(), stages[i].allowed));
            if (int(v) == stages[i].dpi)
                continue;
            const QVariant value = stages[i].pair ? QVariant::fromValue(DpiPair{v, v}) : QVariant(v);
            ok = setProperty(stages[i].path, "org.freedesktop.ratbag1.Resolution", "Resolution",
                             QVariant::fromValue(QDBusVariant(value)));
        }
    }
    if (ok && active >= 0 && active < stages.size() && !stages[active].active)
        ok = call(QDBusConnection::systemBus(), RatbagService, stages[active].path,
                  QStringLiteral("org.freedesktop.ratbag1.Resolution"), QStringLiteral("SetActive")).has_value();
    if (ok && change.contains(QStringLiteral("pollingRate")))
        ok = setProperty(profilePath, "org.freedesktop.ratbag1.Profile", "ReportRate",
                         uint(change.value(QStringLiteral("pollingRate")).toInt()));
    if (ok)
        ok = call(QDBusConnection::systemBus(), RatbagService, path, QStringLiteral("org.freedesktop.ratbag1.Device"),
                  QStringLiteral("Commit")).has_value();
    if (ok)
        _errors.remove(id);
    else
        _errors.insert(id, QStringLiteral("Write failed"));
    refresh();
}
