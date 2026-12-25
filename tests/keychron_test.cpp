#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <set>
#include <termios.h>
#include <thread>
#include <unistd.h>

#include "KeychronKeyboard.h"

using namespace keychron;

static int failures = 0;

static void check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Emulator {
    int fd = -1;
    QString node;
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<bool> silent{false};
    std::atomic<bool> connected{true};
    std::mutex lock;
    std::set<int> commands;
    int brightness = 128, effect = 5, speed = 127, hue = 0, saturation = 255;
    int saves = 0;
    int usbDivider = 3, receiverDivider = 0;
    int press = 5, release = 5;
    int idle = 600, sleep = 7200;
    int protocol = 3;

    Emulator()
    {
        fd = ::posix_openpt(O_RDWR | O_NOCTTY);
        ::grantpt(fd);
        ::unlockpt(fd);
        node = QString::fromLocal8Bit(::ptsname(fd));
        termios t{};
        ::tcgetattr(fd, &t);
        ::cfmakeraw(&t);
        ::tcsetattr(fd, TCSANOW, &t);
        thread = std::thread([this] { run(); });
    }

    ~Emulator()
    {
        stop = true;
        thread.join();
        ::close(fd);
    }

    void run()
    {
        QByteArray buffer;
        while (!stop) {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, 20) <= 0 || !(p.revents & POLLIN)) {
                if (p.revents & POLLHUP)
                    ::usleep(2000);
                continue;
            }
            char chunk[256];
            const ssize_t n = ::read(fd, chunk, sizeof(chunk));
            if (n <= 0)
                continue;
            buffer.append(chunk, n);
            while (buffer.size() >= PayloadSize + 1) {
                QByteArray d = buffer.mid(1, PayloadSize);
                const bool numbered = buffer[0] != 0;
                buffer.remove(0, PayloadSize + 1);
                if (numbered || silent)
                    continue;
                handle(d);
                [[maybe_unused]] const ssize_t w = ::write(fd, d.constData(), size_t(d.size()));
            }
        }
    }

    void handle(QByteArray &d)
    {
        const std::lock_guard guard(lock);
        const auto u = [&d](int i) { return int(uint8_t(d[i])); };
        commands.insert(u(0));
        switch (u(0)) {
        case 0xB2: {
            const QByteArray slot = QByteArray::fromHex("3434500c");
            d[1] = 3;
            d.replace(7, 4, slot);
            d[11] = char(connected ? 1 : 0);
            break;
        }
        case 0xA1:
            d.replace(1, 16, QByteArray("v1.0.4-ZK Feb 10", 16));
            break;
        case 0xA2:
            d[1] = char(0xC1);
            break;
        case 0x07:
        case 0x08: {
            const bool set = u(0) == 0x07;
            const auto value = [&](int &field, int offset) {
                if (set)
                    field = u(offset);
                else
                    d[offset] = char(field);
            };
            if (u(1) != 3) {
                d[0] = char(0xFF);
                break;
            }
            if (u(2) == 1)
                value(brightness, 3);
            else if (u(2) == 2)
                value(effect, 3);
            else if (u(2) == 3)
                value(speed, 3);
            else if (u(2) == 4) {
                value(hue, 3);
                value(saturation, 4);
            }
            break;
        }
        case 0x09:
            ++saves;
            break;
        case 0xA7:
            vendor(d);
            break;
        default:
            d[0] = char(0xFF);
        }
    }

    void vendor(QByteArray &d)
    {
        const auto u = [&d](int i) { return int(uint8_t(d[i])); };
        switch (u(1)) {
        case 0x01:
            d[2] = 0;
            d[3] = char(protocol);
            break;
        case 0x05:
            d[2] = 0;
            d[3] = 1;
            d[4] = char(press);
            d[5] = char(release);
            break;
        case 0x06:
            if (u(2) > 50 || u(3) > 50 || u(3) == 0) {
                d[2] = 1;
            } else {
                press = u(2);
                release = u(3);
                d[2] = 0;
            }
            break;
        case 0x0B:
            d[2] = 0;
            d[3] = char(idle & 0xFF);
            d[4] = char(idle >> 8);
            d[5] = char(sleep & 0xFF);
            d[6] = char(sleep >> 8);
            break;
        case 0x0C:
            idle = u(2) | (u(3) << 8);
            sleep = u(4) | (u(5) << 8);
            d[2] = 0;
            break;
        case 0x0D:
            d[2] = 0;
            if (protocol < 3) {
                d[3] = char(usbDivider);
                d[4] = 0x7F;
            } else {
                d.replace(3, 15, QByteArray::fromHex("401f7f0000401f7f00007d00404001"));
                d[6] = char(usbDivider);
                d[11] = char(receiverDivider);
            }
            break;
        case 0x0E:
            if (u(2) > 6 || u(3) > 6 || u(4) > 6) {
                d[2] = 1;
            } else {
                usbDivider = u(2);
                receiverDivider = u(3);
                d[2] = 0;
            }
            break;
        }
    }
};

static QByteArray descriptor()
{
    return QByteArray::fromHex("0660ff0961a1010962150026ff00952075088102");
}

static HidrawInfo nodeInfo(const Emulator &e, uint16_t product)
{
    HidrawInfo info;
    info.node = e.node;
    info.phys = QStringLiteral("usb-test/input1");
    info.bus = 0x03;
    info.vendor = VendorId;
    info.product = product;
    info.descriptor = descriptor();
    return info;
}

static QJsonObject control(const QJsonArray &entries, const char *key)
{
    if (entries.isEmpty())
        return {};
    for (const QJsonValue &c : entries[0].toObject().value(QStringLiteral("controls")).toArray()) {
        if (c.toObject().value(QStringLiteral("key")).toString() == QLatin1String(key))
            return c.toObject();
    }
    return {};
}

static void testTables()
{
    check(rateFromDivider(0) == 8000 && rateFromDivider(3) == 1000 && rateFromDivider(6) == 125, "rates");
    check(rateFromDivider(7) == 0 && dividerFromRate(4000) == 1 && dividerFromRate(3000) == -1, "invalid rates");
    check(!effectHasSpeed(0) && !effectHasSpeed(1) && effectHasSpeed(2) && !effectHasSpeed(EffectPerKey), "speed visibility");
    check(effectHasColor(1) && effectHasColor(3) && !effectHasColor(4) && effectHasColor(18) && !effectHasColor(21)
              && effectHasColor(22) && !effectHasColor(EffectMixed),
          "color visibility");
    HidrawInfo info;
    info.bus = 0x03;
    info.vendor = VendorId;
    info.product = 0x0C50;
    check(!KeychronKeyboard::matches(info), "keystroke interface ignored");
    info.descriptor = descriptor();
    check(KeychronKeyboard::matches(info), "raw interface matched");
    info.product = 0x1260;
    check(!KeychronKeyboard::matches(info), "other models ignored");
    info.product = ReceiverId;
    check(KeychronKeyboard::matches(info), "receiver matched");
}

static void testCable()
{
    Emulator e;
    QJsonArray state;
    {
        KeychronKeyboard k(nodeInfo(e, 0x0C50));
        QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
        k.start();
        const QJsonObject entry = state.isEmpty() ? QJsonObject() : state[0].toObject();
        check(entry.value(QStringLiteral("online")).toBool() && entry.value(QStringLiteral("name")) == QLatin1String("V5 Ultra 8K"), "cable: online");
        check(entry.value(QStringLiteral("firmware")) == QLatin1String("v1.0.4-ZK"), "cable: firmware");
        check(control(state, "effect").value(QStringLiteral("value")).toInt() == 5
                  && control(state, "effect").value(QStringLiteral("options")).toArray().size() == 25,
              "cable: effect list");
        check(control(state, "brightness").value(QStringLiteral("value")).toInt() == 50, "cable: brightness in percent");
        check(control(state, "color").isEmpty(), "cable: no color for a rainbow effect");
        check(control(state, "pollingRate").value(QStringLiteral("value")).toInt() == 1000, "cable: usb rate shown");
        check(control(state, "sleep").value(QStringLiteral("value")).toInt() == 7200, "cable: sleep time");

        k.apply({}, {{QStringLiteral("effect"), 1}, {QStringLiteral("brightness"), 100}, {QStringLiteral("color"), QStringLiteral("#00ff00")}});
        check(e.effect == 1 && e.brightness == 255 && e.hue == 85 && e.saturation == 255, "cable: lighting written");
        check(control(state, "color").value(QStringLiteral("value")).toString() == QLatin1String("#00ff00")
                  || control(state, "color").value(QStringLiteral("value")).toString() == QLatin1String("#01ff00")
                  || control(state, "color").value(QStringLiteral("value")).toString() == QLatin1String("#02ff00"),
              "cable: color read back");
        check(e.saves == 0, "cable: lighting is not saved at once");
        k.apply({}, {{QStringLiteral("pollingRate"), 8000}});
        check(e.usbDivider == 0 && e.receiverDivider == 0, "cable: usb rate written");
        k.apply({}, {{QStringLiteral("pollingRate"), 3000}});
        check(e.usbDivider == 0 && state[0].toObject().value(QStringLiteral("error")) == QLatin1String("Unsupported polling rate"), "cable: bad rate refused");
        k.apply({}, {{QStringLiteral("debounceRelease"), 12}});
        check(e.press == 5 && e.release == 12, "cable: release debounce only");
        k.apply({}, {{QStringLiteral("debounceRelease"), 0}});
        check(e.release == 12, "cable: zero release debounce refused");
        k.apply({}, {{QStringLiteral("sleep"), 300}});
        check(e.sleep == 300 && e.idle == 300, "cable: lighting timeout never exceeds sleep");
        k.apply({}, {{QStringLiteral("effect"), 99}});
        check(e.effect == 1, "cable: unknown effect refused");
    }
    check(e.saves == 1, "cable: lighting saved once");
    const std::set<int> allowed{0x07, 0x08, 0x09, 0xA1, 0xA2, 0xA7};
    for (int c : e.commands)
        check(allowed.count(c) == 1, "cable: only known safe commands are sent");
}

static void testReceiver()
{
    Emulator e;
    QJsonArray state;
    KeychronKeyboard k(nodeInfo(e, ReceiverId));
    QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
    k.start();
    check(!state.isEmpty() && state[0].toObject().value(QStringLiteral("transport")) == QLatin1String("dongle"), "receiver: keyboard found");
    check(control(state, "pollingRate").value(QStringLiteral("value")).toInt() == 8000, "receiver: receiver rate shown");
    k.apply({}, {{QStringLiteral("pollingRate"), 2000}});
    check(e.usbDivider == 3 && e.receiverDivider == 2, "receiver: only the receiver rate changes");
}

static void testReceiverAsleep()
{
    Emulator e;
    e.connected = false;
    QJsonArray state;
    KeychronKeyboard k(nodeInfo(e, ReceiverId));
    QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
    k.start();
    check(!state.isEmpty() && !state[0].toObject().value(QStringLiteral("online")).toBool(true)
              && !state[0].toObject().contains(QStringLiteral("controls")),
          "asleep: shown without controls");
    k.apply({}, {{QStringLiteral("effect"), 1}});
    check(e.effect == 5, "asleep: nothing written");
}

static void testOldProtocol()
{
    Emulator e;
    e.protocol = 1;
    Hidraw dev;
    check(dev.open(e.node), "old: open");
    Session s(dev);
    const auto rate = s.reportRate();
    check(rate && !rate->separate && rate->usb == 3 && rate->receiver == 3, "old: single rate");
    e.protocol = 0;
    check(!s.reportRate(), "old: echoed request is not a rate");
    e.silent = true;
    check(!s.lighting(), "silent: no data");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testTables();
    testCable();
    testReceiver();
    testReceiverAsleep();
    testOldProtocol();
    if (failures == 0)
        std::printf("keychron: all tests passed\n");
    return failures ? 1 : 0;
}
