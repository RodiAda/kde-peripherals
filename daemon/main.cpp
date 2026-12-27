#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QSocketNotifier>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "PeripheralsService.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("peripheralsd"));
    app.setOrganizationName(QStringLiteral("io.github.rodiada"));

    static int stopPipe[2] = {-1, -1};
    if (::pipe2(stopPipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        qCritical("Cannot create a pipe: %s", std::strerror(errno));
        return 1;
    }
    for (int sig : {SIGTERM, SIGINT}) {
        std::signal(sig, [](int) {
            const char stop = 1;
            [[maybe_unused]] const ssize_t written = ::write(stopPipe[1], &stop, 1);
        });
    }
    QSocketNotifier stopRequested(stopPipe[0], QSocketNotifier::Read);
    QObject::connect(&stopRequested, &QSocketNotifier::activated, &app, &QCoreApplication::quit);

    auto bus = QDBusConnection::sessionBus();
    PeripheralsService service;
    if (!bus.registerObject(QString::fromLatin1(PeripheralsService::Path), &service,
                            QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSlots)) {
        qCritical("Cannot register D-Bus object: %s", qPrintable(bus.lastError().message()));
        return 1;
    }
    if (!bus.registerService(QString::fromLatin1(PeripheralsService::Service))) {
        qCritical("Cannot own %s (already running?): %s", PeripheralsService::Service, qPrintable(bus.lastError().message()));
        return 1;
    }

    return app.exec();
}
