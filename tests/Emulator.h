#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

class Emulator
{
public:
    using Handler = std::function<QByteArray(const QByteArray &)>;

    Emulator(int size, Handler handler)
        : _handler(std::move(handler))
    {
        _master = posix_openpt(O_RDWR | O_NOCTTY);
        grantpt(_master);
        unlockpt(_master);
        path = QString::fromLatin1(ptsname(_master));
        _slave = ::open(ptsname(_master), O_RDWR | O_NOCTTY);
        termios t{};
        tcgetattr(_slave, &t);
        cfmakeraw(&t);
        tcsetattr(_slave, TCSANOW, &t);
        _thread = std::thread([this, size] { run(size); });
    }

    ~Emulator()
    {
        _stop = true;
        _thread.join();
        ::close(_slave);
        ::close(_master);
    }

    bool sent(uint8_t command)
    {
        std::lock_guard lock(_mutex);
        return std::any_of(_requests.begin(), _requests.end(), [&](const QByteArray &r) { return uint8_t(r[1]) == command; });
    }

    QString path;

private:
    void run(int size)
    {
        QByteArray pending;
        while (!_stop) {
            pollfd p{_master, POLLIN, 0};
            if (::poll(&p, 1, 20) <= 0)
                continue;
            char buffer[256];
            const ssize_t n = ::read(_master, buffer, sizeof buffer);
            if (n <= 0)
                continue;
            pending.append(buffer, n);
            while (pending.size() >= size) {
                const QByteArray request = pending.left(size);
                pending.remove(0, size);
                {
                    std::lock_guard lock(_mutex);
                    _requests.append(request);
                }
                const QByteArray reply = _handler(request);
                if (!reply.isEmpty() && ::write(_master, reply.constData(), size_t(reply.size())) < 0)
                    return;
            }
        }
    }

    Handler _handler;
    int _master = -1;
    int _slave = -1;
    std::atomic<bool> _stop = false;
    std::mutex _mutex;
    QList<QByteArray> _requests;
    std::thread _thread;
};
