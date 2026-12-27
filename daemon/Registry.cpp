#include "Registry.h"

#include "CompxMouse.h"
#include "FeatureDevices.h"
#include "KeychronKeyboard.h"
#include "LogitechDevice.h"
#include "RkKeyboard.h"
#include "SteelSeriesMouse.h"
#include "ViaKeyboard.h"

const QList<Driver> &drivers()
{
    static const QList<Driver> list{
        {"compx", &CompxMouse::matches, [](const HidrawInfo &i) -> Device * { return new CompxMouse(i); }},
        {"rk", &RkKeyboard::matches, [](const HidrawInfo &i) -> Device * { return new RkKeyboard(i); }},
        {"keychron", &KeychronKeyboard::matches, [](const HidrawInfo &i) -> Device * { return new KeychronKeyboard(i); }},
        {"logitech", &LogitechDevice::matches, [](const HidrawInfo &i) -> Device * { return new LogitechDevice(i); }},
        {"steelseries", &SteelSeriesMouse::matches, [](const HidrawInfo &i) -> Device * { return new SteelSeriesMouse(i); }},
        {"royuan", &RoyuanKeyboard::matches, [](const HidrawInfo &i) -> Device * { return new RoyuanKeyboard(i); }},
        {"lamzu", &LamzuMouse::matches, [](const HidrawInfo &i) -> Device * { return new LamzuMouse(i); }},
        {"via", &ViaKeyboard::matches, [](const HidrawInfo &i) -> Device * { return new ViaKeyboard(i); }},
    };
    return list;
}
