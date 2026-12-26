#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>

#include <algorithm>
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
    int battery = 0;
    int lastEffect = EffectMixed;
    int keyType = 2;
    int flashWrites = 0;
    QByteArray colors = QByteArray(97 * 3, '\x2B');
    QByteArray zones = QByteArray(97, '\0');
    QByteArray effects[2] = {QByteArray(40, '\x05'), QByteArray(40, '\x02')};
    QByteArray keys = QByteArray(18, '\0');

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
            if (u(2) == 1) {
                value(brightness, 3);
                if (set)
                    brightness = brightness * 255 / 256;
            }
            else if (u(2) == 2) {
                value(effect, 3);
                if (set)
                    effect = std::min(effect, lastEffect);
            }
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
        case 0x02:
            if (u(1) == 3)
                d.replace(3, keys.size(), keys);
            break;
        case 0xA8:
            rgb(d);
            break;
        case 0xA7:
            vendor(d);
            break;
        default:
            d[0] = char(0xFF);
        }
    }

    void rgb(QByteArray &d)
    {
        const auto u = [&d](int i) { return int(uint8_t(d[i])); };
        const int first = u(2), count = u(3);
        bool ok = true;
        switch (u(1)) {
        case 0x02:
            ++flashWrites;
            break;
        case 0x05:
            d[3] = 97;
            break;
        case 0x06: {
            const int row = u(2);
            for (int c = 0; c < 19; ++c)
                d[3 + c] = char(row * 19 + c < 97 ? row * 19 + c : 0xFF);
            break;
        }
        case 0x07:
            d[3] = char(keyType);
            break;
        case 0x08:
            keyType = first;
            break;
        case 0x09:
            ok = count <= 9;
            if (ok)
                d.replace(3, count * 3, colors.mid(first * 3, count * 3));
            break;
        case 0x0A:
            ok = count <= 9 && first + count <= 97;
            if (ok)
                colors.replace(first * 3, count * 3, d.mid(4, count * 3));
            break;
        case 0x0C:
            ok = count <= 29 && first + count <= 97;
            if (ok)
                d.replace(3, count, zones.mid(first, count));
            break;
        case 0x0D:
            ok = count <= 28 && first + count <= 97;
            if (ok)
                zones.replace(first, count, d.mid(4, count));
            break;
        case 0x0E:
            ok = u(4) <= 3 && count + u(4) <= 5;
            if (ok)
                d.replace(3, u(4) * 8, effects[first & 1].mid(count * 8, u(4) * 8));
            break;
        case 0x0F:
            ok = u(4) <= 3 && count + u(4) <= 5;
            if (ok)
                effects[first & 1].replace(count * 8, u(4) * 8, d.mid(5, u(4) * 8));
            break;
        }
        d[2] = ok ? 0 : 1;
    }

    void vendor(QByteArray &d)
    {
        const auto u = [&d](int i) { return int(uint8_t(d[i])); };
        switch (u(1)) {
        case 0x31:
            d[2] = char(battery);
            d[3] = battery ? 1 : 0;
            break;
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

static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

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
        check(!entry.contains(QStringLiteral("battery")), "cable: stock firmware reports no battery");

        k.apply({}, {{QStringLiteral("effect"), 1}, {QStringLiteral("brightness"), 100}, {QStringLiteral("color"), QStringLiteral("#00ff00")}});
        check(e.effect == 1 && e.brightness == 254 && e.hue == 85 && e.saturation == 255, "cable: lighting written");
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
    const std::set<int> allowed{0x02, 0x07, 0x08, 0x09, 0xA1, 0xA2, 0xA7, 0xA8};
    for (int c : e.commands)
        check(allowed.count(c) == 1, "cable: only known safe commands are sent");
}

static void testReceiver()
{
    Emulator e;
    QJsonArray state;
    KeychronKeyboard k(nodeInfo(e, ReceiverId));
    QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
    e.battery = 73;
    k.start();
    check(!state.isEmpty() && state[0].toObject().value(QStringLiteral("transport")) == QLatin1String("dongle"), "receiver: keyboard found");
    check(state[0].toObject().value(QStringLiteral("battery")).toInt() == 73, "receiver: battery shown when the firmware reports it");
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

static void testRippleField()
{
    QVector<LedPosition> leds;
    for (int i = 0; i < 18; ++i)
        leds.append({float(i), 0.0f});
    RippleStyle style;
    style.rainbow = false;
    style.color = QColor(255, 0, 0);
    RippleField field;
    const KeyColor white = toKeyColor(1, 1, 1);
    check(field.render(leds, style).colors == QVector<KeyColor>(18, white), "ripple: calm keyboard shows the background");
    field.press(leds[0], style);
    auto frame = field.render(leds, style).colors;
    check(frame[0].saturation == 255 && frame[12] == white, "ripple: flash starts on the key");
    for (int i = 0; i < 20; ++i)
        field.advance(0.025f, style);
    frame = field.render(leds, style).colors;
    check(frame[8].saturation > 200 && frame[15] == white && frame[4].saturation < 60, "ripple: the ring moved outwards");
    for (int i = 0; i < 40; ++i)
        field.advance(0.025f, style);
    check(!field.active() && field.render(leds, style).colors == QVector<KeyColor>(18, white), "ripple: fades out");
    style.shaded = true;
    const auto calm = field.render(leds, style).colors;
    check(calm[0].value > 20 && calm[0].value < 60, "ripple: shaded background is dim");
    field.press(leds[0], style);
    const auto flash = field.render(leds, style).colors;
    check(flash[0].value == 255 && flash[0].saturation < 40 && flash[12] == calm[12], "ripple: shaded flash is white");
    for (int i = 0; i < 20; ++i)
        field.advance(0.025f, style);
    const auto ring = field.render(leds, style).colors;
    check(ring[8].value > 200 && ring[15] == calm[15], "ripple: shaded ring is bright");
    style.dark = true;
    check(RippleField().render(leds, style).colors[3].value == 0, "ripple: shaded dark background is black");
    check(toKeyColor(1, 0, 0) == KeyColor{0, 255} && toKeyColor(0, 1, 0) == KeyColor{85, 255} && toKeyColor(0, 0, 1) == KeyColor{171, 255},
          "colors: primary hues");
}

static void testMusicFrames()
{
    const auto leds = ledPositions(0x0C50, {}, 97);
    QVector<float> levels(spectrum::Columns, 0.0f);
    auto lit = [&](float level) {
        levels[0] = level;
        const auto f = barsFrame(spectrum::frame(levels, spectrum::Style::Bars, 1.0f, 0), leds);
        return int(std::count(f.lit.begin(), f.lit.end(), true));
    };
    const int quiet = lit(0.0f);
    check(quiet == 0, "music: dark in silence");
    check(lit(1.0f) > 3 && lit(1.0f) < 12, "music: one loud band lights one column");
    spectrum::SceneRenderer scenes;
    const QByteArray rgb = scenes.render(QVector<float>(spectrum::Columns, 1.0f), spectrum::Scene::Pulse, {}, 1.0f, 0.04f);
    const auto pulse = sceneFrame(rgb, leds, spectrum::Scene::Pulse, false);
    check(!pulse.lit.contains(false) && pulse.level > 0.3f, "music: pulse lights everything");
}

static void testRipple()
{
    Emulator e;
    const QByteArray colors = e.colors, zones = e.zones;
    QJsonArray state;
    {
        KeychronKeyboard k(nodeInfo(e, 0x0C50));
        QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
        k.start();
        check(!control(state, "ripple").value(QStringLiteral("value")).toBool(true), "ripple: off by default");
        k.apply({}, {{QStringLiteral("ripple"), true}, {QStringLiteral("rippleRainbow"), false}});
        check(e.effect == EffectPerKey && e.keyType == 0, "ripple: per-key mode");
        check(control(state, "effect").isEmpty() && !control(state, "rippleColor").isEmpty(), "ripple: own controls");
        wait(60);
        const QByteArray calm = e.colors;
        {
            const std::lock_guard guard(e.lock);
            e.keys[2 * 3 + 2] = char(1 << 5);
        }
        wait(90);
        const int led = 2 * 19 + 5;
        check(e.colors != calm && uint8_t(e.colors[led * 3 + 1]) > 200, "ripple: pressed key flashes");
        k.apply({}, {{QStringLiteral("brightness"), 40}});
        check(e.brightness == 102, "ripple: brightness still works");
        wait(1500);
        check(e.colors == calm, "ripple: returns to the background while the key is held");
        check(!control(state, "firmwareHelp").isEmpty(), "ripple: firmware hint with stock firmware");
        k.apply({}, {{QStringLiteral("perKeyBrightness"), true}});
        check(uint8_t(e.colors[2]) < 60 && e.effect == EffectPerKey && control(state, "firmwareHelp").isEmpty(), "ripple: shaded with modified firmware");
        k.apply({}, {{QStringLiteral("perKeyBrightness"), false}});
        check(uint8_t(e.colors[2]) == 255, "ripple: back to stock drawing");
        k.apply({}, {{QStringLiteral("rippleDark"), true}});
        check(e.effect == EffectMixed && e.zones.count('\1') == 97, "ripple: dark background");
        wait(60);
        {
            const std::lock_guard guard(e.lock);
            e.keys[3 * 3 + 2] = char(1 << 4);
        }
        wait(90);
        check(e.zones[3 * 19 + 4] == 0 && e.zones.count('\1') > 60, "ripple: only the ring is lit on dark");
        k.apply({}, {{QStringLiteral("ripple"), false}});
        check(e.effect == 5 && e.keyType == 2 && e.colors == colors && e.zones == zones, "ripple: everything restored");
        for (int i = 0; i < 3; ++i) {
            k.apply({}, {{QStringLiteral("ripple"), true}});
            k.apply({}, {{QStringLiteral("ripple"), false}});
        }
        check(e.brightness == 102, "ripple: brightness does not drift");
        k.apply({}, {{QStringLiteral("ripple"), true}});
        e.effect = 7;
        wait(3400);
        check(e.effect == 7 && e.colors == colors && !control(state, "ripple").value(QStringLiteral("value")).toBool(true),
              "ripple: gives way to an effect chosen on the keyboard");
    }
    check(e.flashWrites == 0, "ripple: per-key colors are never written to flash");
}

static void testInterrupted()
{
    QSettings().remove(QStringLiteral("keychron-0c50/rippleDark"));
    Emulator e;
    const QByteArray colors = e.colors;
    {
        KeychronKeyboard k(nodeInfo(e, 0x0C50));
        k.start();
        k.apply({}, {{QStringLiteral("ripple"), true}});
        check(e.effect == EffectPerKey, "interrupted: running");
        e.silent = true;
    }
    e.silent = false;
    check(e.effect == EffectPerKey && e.colors != colors, "interrupted: left as is");
    QSettings().setValue(QStringLiteral("keychron-0c50/animation"), QStringLiteral("off"));
    KeychronKeyboard k(nodeInfo(e, 0x0C50));
    k.start();
    check(e.effect == 5 && e.colors == colors && e.keyType == 2, "interrupted: restored on the next start");
}

static void testCableToReceiver()
{
    QSettings().remove(QStringLiteral("keychron-0c50"));
    Emulator e;
    const QByteArray colors = e.colors;
    {
        KeychronKeyboard k(nodeInfo(e, 0x0C50));
        k.start();
        k.apply({}, {{QStringLiteral("ripple"), true}});
        e.silent = true;
    }
    e.silent = false;
    QJsonArray state;
    KeychronKeyboard k(nodeInfo(e, ReceiverId));
    QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
    k.start();
    check(e.effect == EffectPerKey && control(state, "ripple").value(QStringLiteral("value")).toBool(), "switch: ripple continues over the receiver");
    wait(80);
    {
        const std::lock_guard guard(e.lock);
        e.keys[2 * 3 + 2] = char(1 << 5);
    }
    wait(120);
    check(uint8_t(e.colors[(2 * 19 + 5) * 3 + 1]) > 100, "switch: keys are followed over the receiver");
    e.effect = EffectIndicator;
    wait(3200);
    check(control(state, "ripple").value(QStringLiteral("value")).toBool(), "switch: a status indicator does not end the ripple");
    e.effect = EffectPerKey;
    k.apply({}, {{QStringLiteral("ripple"), false}});
    check(e.effect == 5 && e.colors == colors && e.keyType == 2, "switch: original lighting restored over the receiver");
}

static void testBuiltInRipple()
{
    QSettings().remove(QStringLiteral("keychron-0c50"));
    Emulator e;
    QJsonArray state;
    KeychronKeyboard k(nodeInfo(e, 0x0C50));
    QObject::connect(&k, &Device::entriesChanged, [&state](const QJsonArray &s) { state = s; });
    k.start();
    k.apply({}, {{QStringLiteral("effect"), EffectRipple}});
    check(e.effect == 5, "built-in ripple: not offered for stock firmware");
    k.apply({}, {{QStringLiteral("perKeyBrightness"), true}});
    k.apply({}, {{QStringLiteral("effect"), EffectRipple}});
    check(e.effect == 5 && state[0].toObject().value(QStringLiteral("error")) == QLatin1String("This firmware does not have this effect"),
          "built-in ripple: missing effect is reported and undone");
    e.lastEffect = EffectRipple;
    k.apply({}, {{QStringLiteral("effect"), EffectRipple}, {QStringLiteral("color"), QStringLiteral("#0000ff")}});
    check(e.effect == EffectRipple && e.hue == 171 && !control(state, "speed").isEmpty() && !control(state, "color").isEmpty(),
          "built-in ripple: selected with color and speed");
    check(control(state, "ringsVaried").isEmpty(), "built-in ripple: no ring color for the plain ripple");
    k.apply({}, {{QStringLiteral("effect"), EffectKeyRipple}});
    check(e.effect == EffectRipple, "key ripple: older modified firmware keeps the previous effect");
    e.lastEffect = EffectKeyRipple;
    k.apply({}, {{QStringLiteral("effect"), EffectKeyRipple}});
    check(e.effect == EffectKeyRipple && !control(state, "ringsVaried").isEmpty(), "key ripple: selected");
    k.apply({}, {{QStringLiteral("ringsVaried"), true}});
    check(uint8_t(e.colors[0]) == 0 && uint8_t(e.colors[3]) == 97 && control(state, "ringsVaried").value(QStringLiteral("value")).toBool(), "key ripple: different colors");
    k.apply({}, {{QStringLiteral("ringColor"), QStringLiteral("#00ff00")}});
    check(uint8_t(e.colors[0]) == 85 && uint8_t(e.colors[96 * 3]) == 85 && !control(state, "ringColor").isEmpty(), "key ripple: one color");
    check(e.flashWrites == 0, "key ripple: not saved at once");
    wait(1700);
    check(e.flashWrites == 1 && e.saves >= 1, "key ripple: saved once");
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("test"));
    app.setApplicationName(QStringLiteral("keychron-test"));
    testTables();
    testCable();
    testReceiver();
    testReceiverAsleep();
    testOldProtocol();
    testRippleField();
    testMusicFrames();
    testRipple();
    testInterrupted();
    testCableToReceiver();
    testBuiltInRipple();
    if (failures == 0)
        std::printf("keychron: all tests passed\n");
    return failures ? 1 : 0;
}
