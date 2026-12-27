#include "CompxModelNames.h"

namespace compx
{

static constexpr ModelName pulsar[] = {
    {0x3554, 6, 1, "Pulsar", "Xlite Wireless"},
    {0x3554, 6, 2, "Pulsar", "Xlite Mini Wireless"},
    {0x3554, 6, 3, "Pulsar", "X2 Mini Wireless"},
    {0x3554, 6, 4, "Pulsar", "X2 Wireless"},
    {0x3554, 6, 5, "Pulsar", "X2 Mini Bruce Lee"},
    {0x3554, 6, 6, "Pulsar", "X2 Bruce Lee"},
    {0x3554, 6, 7, "Pulsar", "Xlite V3"},
    {0x3554, 6, 8, "Pulsar", "X2A Wireless"},
    {0x3554, 6, 9, "Pulsar", "X2A Mini Wireless"},
    {0x3554, 6, 10, "Pulsar", "X2V2 Wireless"},
    {0x3554, 6, 11, "Pulsar", "X2V2 Mini Wireless"},
    {0x3554, 6, 12, "Pulsar", "X2H Wireless"},
    {0x3554, 6, 13, "Pulsar", "X2H Mini Wireless"},
    {0x3554, 6, 14, "Pulsar", "Xlite V3 Mini"},
    {0x3554, 6, 15, "Pulsar", "Xlite V3 Large"},
    {0x3554, 6, 16, "Pulsar", "Xlite V3 Custom Optical"},
    {0x3554, 6, 17, "Pulsar", "Xlite V3 Custom Mech"},
    {0x3554, 6, 18, "Pulsar", "X2 Custom Optical"},
    {0x3554, 6, 19, "Pulsar", "X2 Custom Mech"},
    {0x3554, 6, 20, "Pulsar", "X2 Custom Optical"},
    {0x3554, 6, 21, "Pulsar", "X2 Custom Mech"},
};

static constexpr ModelName crazyLight{0x3710, 0, 0, "Pulsar", "X2 CrazyLight"};

struct Product {
    uint16_t product;
    ModelName name;
};

static constexpr Product vgn[] = {
    {0xf511, {0x3554, 0, 0, "VGN", "F1 SE", Codec::Paw3311}},
    {0xfb50, {0x3554, 0, 0, "VGN", "F1 SE", Codec::Paw3311}},
    {0xfb51, {0x3554, 0, 0, "VGN", "F1 SE", Codec::Paw3311}},
    {0xf502, {0x3554, 0, 0, "VGN", "Dragonfly F1"}},
    {0xf503, {0x3554, 0, 0, "VGN", "Dragonfly F1"}},
    {0xf505, {0x3554, 0, 0, "VGN", "Dragonfly F1"}},
    {0xf50a, {0x3554, 0, 0, "VGN", "Dragonfly F1"}},
    {0xf50b, {0x3554, 0, 0, "VGN", "Dragonfly F1"}},
    {0xf506, {0x3554, 0, 0, "VGN", "F1 Moba"}},
    {0xfb3d, {0x3554, 0, 0, "VGN", "Y2 Ultra"}},
    {0xfb3e, {0x3554, 0, 0, "VGN", "Y2 Ultra"}},
    {0xfb4a, {0x3554, 0, 0, "VGN", "UFO Pro"}},
    {0xfb4b, {0x3554, 0, 0, "VGN", "UFO Ultra"}},
    {0xfb52, {0x3554, 0, 0, "VGN", "Y2 Master"}},
    {0xfb53, {0x3554, 0, 0, "VGN", "Y2 Master"}},
    {0xfb54, {0x3554, 0, 0, "VGN", "Y2 Pro Max"}},
    {0xfb55, {0x3554, 0, 0, "VGN", "Y2 Pro Max"}},
    {0xfb56, {0x3554, 0, 0, "VGN", "F2 Master"}},
    {0xfb57, {0x3554, 0, 0, "VGN", "F2 Master"}},
    {0xfb59, {0x3554, 0, 0, "VGN", "Dragonfly 3 Master"}},
    {0x1005, {0x391d, 0, 0, "VGN", "Dragonfly 3 Master"}},
    {0x101d, {0x391d, 0, 0, "VGN", "Dragonfly 3 Master GT", Codec::Paw3955}},
    {0x1a1a, {0x391d, 0, 0, "VGN", "Dragonfly 3 Master GT", Codec::Paw3955}},
    {0x1034, {0x391d, 0, 0, "VGN", "Dragonfly Y2 V2 Master GT", Codec::Paw3955}},
    {0x1a2f, {0x391d, 0, 0, "VGN", "Dragonfly Y2 V2 Master GT", Codec::Paw3955}},
    {0x1032, {0x391d, 0, 0, "VGN", "Dragonfly F2 Master GT", Codec::Paw3955}},
    {0x102d, {0x391d, 0, 0, "VGN", "Dragonfly F2 Master GT", Codec::Paw3955}},
    {0x1038, {0x391d, 0, 0, "VGN", "Dragonfly F1 V2 SE+", Codec::Paw3311}},
    {0x1a32, {0x391d, 0, 0, "VGN", "Dragonfly F1 V2 SE+", Codec::Paw3311}},
    {0x1036, {0x391d, 0, 0, "VGN", "Dragonfly F2 Turbo+", Codec::Paw3955}},
    {0x1a31, {0x391d, 0, 0, "VGN", "Dragonfly F2 Turbo+", Codec::Paw3955}},
    {0x1035, {0x391d, 0, 0, "VGN", "Dragonfly F2 Turbo"}},
    {0x1a30, {0x391d, 0, 0, "VGN", "Dragonfly F2 Turbo"}},
    {0x1039, {0x391d, 0, 0, "VGN", "Dragonfly 3 Mini SE+", Codec::Paw3311}},
    {0x1a33, {0x391d, 0, 0, "VGN", "Dragonfly 3 Mini SE+", Codec::Paw3311}},
};

const ModelName *findBrandName(uint16_t usbVendor, uint16_t product, uint8_t cid, uint8_t mid)
{
    if (const ModelName *n = findModelName(usbVendor, cid, mid))
        return n;
    if (usbVendor == crazyLight.usbVendor)
        return &crazyLight;
    for (const ModelName &n : pulsar) {
        if (n.usbVendor == usbVendor && n.cid == cid && n.mid == mid)
            return &n;
    }
    for (const Product &p : vgn) {
        if (p.name.usbVendor == usbVendor && p.product == product)
            return &p.name;
    }
    return nullptr;
}

}
