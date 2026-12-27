#pragma once

#include <cstdint>

namespace compx
{

struct ModelName {
    uint8_t cid;
    uint8_t mid;
    const char *vendor;
    const char *name;
};

const ModelName *findModelName(uint8_t cid, uint8_t mid);

}
