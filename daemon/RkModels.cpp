#include "RkProtocol.h"

namespace rk {

static constexpr Model models[] = {
    {0x0049, "RK-G68"},
    {0x004a, "RK61RGB Wired"},
    {0x004b, "RK100RGB Wireless"},
    {0x004c, "RK87RGB"},
    {0x004d, "RK71RGB Wired"},
    {0x004f, "G87RGB Wired"},
    {0x0055, "RK-61"},
    {0x0056, "RK100RGB"},
    {0x0059, "RK84RGB"},
    {0x005a, "RK71RGB"},
    {0x005b, "RK987RGB"},
    {0x005c, "RK-G68RGB-UK"},
    {0x005d, "RK857"},
    {0x005e, "RK68RGB Bluetooth Dual Mode"},
    {0x0064, "RK68RGB Wired"},
    {0x0065, "RK61RGB ISO Return"},
    {0x0067, "RK100PRO"},
    {0x0068, "RK987RGB Wired"},
    {0x0069, "RK71RGB Wireless"},
    {0x006f, "RK68Plus"},
    {0x0070, "RK98 RGB"},
    {0x0075, "G68RGB ISO Return"},
    {0x0078, "RK87"},
    {0x0079, "RK68Pro"},
    {0x007a, "RK61 RGB Bluetooth Dual Mode"},
    {0x007b, "RK896"},
    {0x007c, "RK87T RGBWired"},
    {0x007d, "G87RGB Wired"},
    {0x0089, "RK96 RGB"},
    {0x008c, "RK61RGB ISO ReturnWired"},
    {0x008f, "RK920RGB"},
    {0x009c, "RK89RGB"},
    {0x009e, "RK92RGB N"},
    {0x00a2, "68RGB Wired"},
    {0x00a5, "RK71RGB N"},
    {0x00a9, "RK68ISO Return"},
    {0x00aa, "RK750-100RGB"},
    {0x00b3, "RK98Wired-100KRGB"},
    {0x00b5, "RK71RGB N BT"},
    {0x00c1, "RK98-100KRGB N"},
    {0x00c3, "K87RGB N"},
    {0x00c4, "RK87RGB N Wired"},
    {0x00c6, "RK858 (61)"},
    {0x00c8, "RK84N RGB"},
    {0x00c9, "RK61 N RGB Bluetooth Dual Mode"},
    {0x00d6, "RK838 RGB"},
    {0x00d8, "RK98Wired-100K N RGB"},
    {0x00da, "RK61plus RGB N"},
    {0x00de, "RK883RGB N Wired"},
    {0x00e0, "RK100RGB N"},
    {0x00e1, "RK61RGB N"},
    {0x00e7, "RKG68RGB N"},
    {0x00ea, "RK71RGB N Wired"},
    {0x00ec, "RK61RGB N ISO Return"},
    {0x00ed, "RK61 N RGB Bluetooth Dual Mode"},
    {0x00ef, "RK-H87RGB"},
    {0x00f3, "RK84Pro N RGB"},
    {0x00f4, "RK84 RGB ISO Return"},
    {0x00f8, "RK61plus RGB"},
    {0x00f9, "RK987RGB N"},
    {0x00ff, "RK68RGB N Bluetooth Dual Mode"},
    {0x0103, "RK68 N ISO Return Bluetooth"},
    {0x010a, "RK68RGB N Wired"},
    {0x010d, "RK84RGB N Wired"},
    {0x01ff, "RK987RGB 2.4G N"},
};

const Model *findModel(uint16_t product)
{
    for (const Model &m : models) {
        if (m.product == product)
            return &m;
    }
    return nullptr;
}

}
