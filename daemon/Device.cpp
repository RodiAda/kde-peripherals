#include "Device.h"

#include <QSettings>

#include <algorithm>
#include <cstdlib>

Device::Device(const HidrawInfo &node, QObject *parent)
    : QObject(parent)
    , _node(node)
    , _key(node.physicalKey() + QLatin1Char('|') + node.node)
{
}

static QString allowKey(const QString &id)
{
    return QStringLiteral("allowChanges/") + QString::fromLatin1(id.toUtf8().toHex());
}

bool Device::changesAllowed(const QString &id)
{
    return QSettings().value(allowKey(id), false).toBool();
}

void Device::allowChanges(const QString &id, bool allowed)
{
    QSettings().setValue(allowKey(id), allowed);
}

void Device::publish(const QJsonArray &entries)
{
    _entries = entries;
    QJsonArray shown;
    for (const QJsonValue &v : entries) {
        QJsonObject e = v.toObject();
        if (e.value(QStringLiteral("lockable")).toBool())
            e[QStringLiteral("locked")] = !changesAllowed(e.value(QStringLiteral("id")).toString());
        shown.append(e);
    }
    if (shown == _last)
        return;
    _last = shown;
    Q_EMIT entriesChanged(shown);
}

void Device::submit(const QString &id, const QJsonObject &change)
{
    if (change.contains(QStringLiteral("allowChanges"))) {
        allowChanges(id, change.value(QStringLiteral("allowChanges")).toBool());
        publish(_entries);
        return;
    }
    for (const QJsonValue &e : std::as_const(_last)) {
        if (e[QStringLiteral("id")].toString() == id && e[QStringLiteral("locked")].toBool())
            return;
    }
    apply(id, change);
}

int nearest(int wanted, const QList<int> &allowed)
{
    if (allowed.isEmpty())
        return wanted;
    return *std::min_element(allowed.begin(), allowed.end(), [wanted](int a, int b) {
        return std::abs(a - wanted) < std::abs(b - wanted);
    });
}

QJsonObject option(const QJsonValue &value, const QString &label)
{
    QJsonObject o{{QStringLiteral("value"), value}};
    if (!label.isEmpty())
        o[QStringLiteral("label")] = label;
    return o;
}

static QJsonObject control(const QString &type, const QString &key, const QString &section, const QString &label)
{
    return {{QStringLiteral("type"), type},
            {QStringLiteral("key"), key},
            {QStringLiteral("section"), section},
            {QStringLiteral("label"), label}};
}

QJsonObject choice(const QString &key, const QString &section, const QString &label, const QJsonValue &value,
                   const QJsonArray &options, const QString &unit)
{
    QJsonObject c = control(QStringLiteral("choice"), key, section, label);
    c[QStringLiteral("value")] = value;
    c[QStringLiteral("options")] = options;
    if (!unit.isEmpty())
        c[QStringLiteral("unit")] = unit;
    return c;
}

QJsonObject toggle(const QString &key, const QString &section, const QString &label, bool value)
{
    QJsonObject c = control(QStringLiteral("toggle"), key, section, label);
    c[QStringLiteral("value")] = value;
    return c;
}

QJsonObject slider(const QString &key, const QString &section, const QString &label, int value, int min, int max,
                   int step, const QString &unit)
{
    QJsonObject c = control(QStringLiteral("slider"), key, section, label);
    c[QStringLiteral("value")] = value;
    c[QStringLiteral("min")] = min;
    c[QStringLiteral("max")] = max;
    c[QStringLiteral("step")] = step;
    if (!unit.isEmpty())
        c[QStringLiteral("unit")] = unit;
    return c;
}

QJsonObject color(const QString &key, const QString &section, const QString &label, const QString &value)
{
    QJsonObject c = control(QStringLiteral("color"), key, section, label);
    c[QStringLiteral("value")] = value;
    return c;
}

QJsonObject actionButton(const QString &key, const QString &section, const QString &label)
{
    return control(QStringLiteral("action"), key, section, label);
}

QJsonObject link(const QString &key, const QString &section, const QString &label, const QString &url)
{
    QJsonObject c = control(QStringLiteral("link"), key, section, label);
    c[QStringLiteral("url")] = url;
    return c;
}
