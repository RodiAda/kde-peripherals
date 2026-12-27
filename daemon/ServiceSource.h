#pragma once

#include <QDBusConnection>
#include <QTimer>

#include <optional>

#include "Device.h"

namespace bridge {

bool needsRazer(const HidrawInfo &info);
bool needsRatbag(const HidrawInfo &info);
bool needsCorsair(const HidrawInfo &info);
std::optional<QJsonObject> parseHttp(const QByteArray &response);
QJsonArray corsairEntries(const QJsonObject &devices, const QJsonObject &charge);
QString kindOf(const HidrawInfo &info);
QJsonObject setupEntry(const HidrawInfo &info, const QString &vendor, const QString &service, const QString &url);
int nearest(int wanted, const QList<int> &allowed);

}

class ServiceSource : public Device
{
    Q_OBJECT

public:
    using Device::Device;

public Q_SLOTS:
    void start() override;

protected:
    virtual void refresh() = 0;
    std::optional<QVariantList> call(const QDBusConnection &bus, const QString &service, const QString &path,
                                     const QString &interface, const QString &method, const QVariantList &args = {});
    virtual QJsonArray missing(bool (*needs)(const HidrawInfo &), const QString &vendor, const QString &service, const QString &url);

    QTimer _timer{this};
    QHash<QString, QString> _errors;
};

class RazerSource : public ServiceSource
{
    Q_OBJECT

public:
    using ServiceSource::ServiceSource;

public Q_SLOTS:
    void apply(const QString &id, const QJsonObject &change) override;

protected:
    void refresh() override;

private:
    std::optional<QVariant> get(const QString &path, const char *interface, const char *method);
    bool set(const QString &path, const char *interface, const char *method, const QVariantList &args);
};

class CorsairSource : public ServiceSource
{
    Q_OBJECT

public:
    using ServiceSource::ServiceSource;

public Q_SLOTS:
    void apply(const QString &id, const QJsonObject &change) override;

protected:
    void refresh() override;
    std::optional<QJsonObject> http(const QByteArray &method, const QByteArray &path, const QJsonObject &body = {});

    quint16 _port = 27003;
};

class RatbagSource : public ServiceSource
{
    Q_OBJECT

public:
    using ServiceSource::ServiceSource;

public Q_SLOTS:
    void apply(const QString &id, const QJsonObject &change) override;

protected:
    void refresh() override;

private:
    struct Stage {
        QString path;
        QList<int> allowed;
        bool pair = false;
        int dpi = 0;
        bool active = false;
    };

    QVariantMap properties(const QString &path, const char *interface);
    QString activeProfile(const QVariantMap &device, QVariantMap *properties);
    QList<Stage> stagesOf(const QVariantMap &profile);
    bool setProperty(const QString &path, const char *interface, const char *name, const QVariant &value);
};
