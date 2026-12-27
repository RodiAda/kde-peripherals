#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QTimer>

class BatteryBridge : public QObject
{
    Q_OBJECT

public:
    BatteryBridge();

    void update(const QJsonArray &devices);

private:
    struct State {
        QString name;
        QString kind;
        int percent = -1;
        bool charging = false;
    };

    void call(const QString &method, const QVariantList &args);

    QHash<QString, State> _sent;
    QJsonArray _devices;
    QTimer _resend;
    QDBusServiceWatcher _helper{QStringLiteral("io.github.rodiada.PeripheralsBattery"), QDBusConnection::systemBus(),
                                QDBusServiceWatcher::WatchForUnregistration};
};
