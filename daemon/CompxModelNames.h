#pragma once

#include <cstdint>

#include "CompxProtocol.h"

namespace compx
{

struct ModelName {
    uint16_t usbVendor;
    uint8_t cid;
    uint8_t mid;
    const char *vendor;
    const char *name;
    Codec codec = Codec::Unknown;
};

const ModelName *findModelName(uint16_t usbVendor, uint8_t cid, uint8_t mid);
const ModelName *findBrandName(uint16_t usbVendor, uint16_t product, uint8_t cid, uint8_t mid);

}
