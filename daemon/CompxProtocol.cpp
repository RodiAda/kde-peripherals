#include "CompxProtocol.h"

#include <algorithm>

namespace compx {

QByteArray request(uint8_t command, uint16_t address, uint8_t length, const QByteArray &data)
{
    QByteArray r(PayloadSize + 1, '\0');
    r[0] = char(ReportId);
    r[1] = char(command);
    r[3] = char(address >> 8);
    r[4] = char(address & 0xFF);
    r[5] = char(length);
    for (int i = 0; i < data.size() && i < MaxData; ++i)
        r[6 + i] = data[i];
    uint8_t sum = ReportId;
    for (int i = 1; i < PayloadSize; ++i)
        sum = uint8_t(sum + uint8_t(r[i]));
    r[PayloadSize] = char(uint8_t(0x55 - sum));
    return r;
}

bool checksumValid(const QByteArray &report)
{
    if (report.size() < PayloadSize + 1)
        return false;
    uint8_t sum = 0;
    for (int i = 0; i <= PayloadSize; ++i)
        sum = uint8_t(sum + uint8_t(report[i]));
    return sum == 0x55;
}

QByteArray pair(uint8_t v)
{
    QByteArray b(2, '\0');
    b[0] = char(v);
    b[1] = char(pairCrc(v));
    return b;
}

std::optional<uint8_t> unpair(const QByteArray &block, int offset)
{
    if (offset + 1 >= block.size())
        return std::nullopt;
    const uint8_t v = uint8_t(block[offset]);
    if (uint8_t(block[offset + 1]) != pairCrc(v))
        return std::nullopt;
    return v;
}

static void encodeAxis(int dpi, Codec codec, uint8_t &lo, uint8_t &hi, uint8_t &flags, int axisShift)
{
    int idx = 0;
    flags = 0;
    if (codec == Codec::Paw3950Ultra) {
        if (dpi <= 10000) {
            idx = dpi / 10 - 1;
        } else {
            const int base = dpi <= 30000 ? dpi : dpi / 2;
            idx = (base - 10050) / 50;
            flags |= uint8_t(0x02 << axisShift);
            if (dpi > 30000)
                flags |= uint8_t(0x01 << axisShift);
        }
    } else {
        if (dpi > 30000) {
            idx = dpi / 100 - 1;
            flags |= uint8_t(0x01 << axisShift);
        } else {
            idx = dpi / 50 - 1;
        }
    }
    lo = uint8_t(idx & 0xFF);
    hi = uint8_t((idx >> 8) & 3);
}

std::array<uint8_t, 4> encodeDpi(int x, int y, Codec codec)
{
    uint8_t xl, xh, xf, yl, yh, yf;
    encodeAxis(x, codec, xl, xh, xf, 0);
    encodeAxis(y, codec, yl, yh, yf, 4);
    const uint8_t ex = uint8_t((yh << 6) | (xh << 2) | xf | yf);
    return {xl, yl, ex, uint8_t(0x55 - (xl + yl + ex))};
}

int decodeDpiX(const uint8_t *stage, Codec codec)
{
    const uint8_t ex = stage[2];
    const int v = stage[0] | (((ex & 0x0C) >> 2) << 8);
    int dpi;
    if (codec == Codec::Paw3950Ultra)
        dpi = (ex & 0x02) ? v * 50 + 10050 : (v + 1) * 10;
    else
        dpi = (v + 1) * 50;
    if (ex & 0x01)
        dpi *= 2;
    return dpi;
}

bool usesUltraDpi(const QByteArray &stages, int count)
{
    for (int i = 0; i < count && (i + 1) * 4 <= stages.size(); ++i) {
        if (uint8_t(stages[i * 4 + 2]) & 0x22)
            return true;
    }
    return false;
}

static constexpr uint8_t registers3315[200] = {
    1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 14, 15, 16, 17, 19, 20, 21, 22, 23,
    25, 26, 27, 28, 29, 30, 32, 33, 34, 35, 36, 38, 39, 40, 41, 42, 44, 45, 46, 47,
    48, 50, 51, 52, 53, 54, 55, 57, 58, 59, 60, 61, 63, 64, 65, 66, 67, 69, 70, 71,
    72, 73, 75, 76, 77, 78, 79, 80, 82, 83, 84, 85, 86, 88, 89, 90, 91, 92, 94, 95,
    96, 97, 98, 100, 101, 102, 103, 104, 105, 107, 108, 109, 110, 111, 113, 114, 115, 116, 117, 119,
    120, 121, 122, 123, 125, 126, 127, 128, 129, 131, 132, 133, 134, 135, 136, 138, 139, 140, 141, 142,
    144, 145, 146, 147, 148, 150, 151, 152, 153, 154, 156, 157, 158, 159, 160, 161, 163, 164, 165, 166,
    167, 169, 170, 171, 172, 173, 175, 176, 177, 178, 179, 181, 182, 183, 184, 185, 186, 188, 189, 190,
    191, 192, 194, 195, 196, 197, 198, 200, 201, 202, 203, 204, 206, 207, 208, 209, 210, 211, 213, 214,
    215, 216, 217, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 231, 232, 233, 234, 235, 237, 238,
};

static constexpr uint8_t registers3311[200] = {
    1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 19, 21, 22, 23,
    24, 25, 27, 28, 29, 30, 31, 32, 34, 35, 36, 37, 38, 39, 41, 42, 43, 44, 45, 47,
    48, 49, 50, 51, 52, 54, 55, 56, 57, 58, 59, 61, 62, 63, 64, 65, 67, 68, 69, 70,
    71, 72, 74, 75, 76, 77, 78, 79, 81, 82, 83, 84, 85, 87, 88, 89, 90, 91, 92, 94,
    95, 96, 97, 98, 99, 101, 102, 103, 104, 105, 107, 108, 109, 110, 111, 112, 114, 115, 116, 117,
    118, 119, 121, 122, 123, 124, 125, 127, 128, 129, 130, 131, 132, 134, 135, 136, 137, 138, 139, 141,
    142, 143, 144, 145, 147, 148, 149, 150, 151, 152, 154, 155, 156, 157, 158, 159, 161, 162, 163, 164,
    165, 167, 168, 169, 170, 171, 172, 174, 175, 176, 177, 178, 179, 181, 182, 183, 184, 185, 187, 188,
    189, 190, 191, 192, 194, 195, 196, 197, 198, 199, 201, 202, 203, 204, 205, 207, 208, 209, 210, 211,
    212, 214, 215, 216, 217, 218, 219, 221, 222, 223, 224, 225, 227, 228, 229, 230, 231, 232, 234, 235,
};

static const uint8_t *registersOf(Codec codec)
{
    if (codec == Codec::Paw3315)
        return registers3315;
    return codec == Codec::Paw3311 || codec == Codec::Paw3395se ? registers3311 : nullptr;
}

int stageSize(Codec codec)
{
    return codec == Codec::Paw3955 ? 6 : 4;
}

static QByteArray sealed(QByteArray stage)
{
    uint8_t sum = 0;
    for (char c : std::as_const(stage))
        sum = uint8_t(sum + uint8_t(c));
    stage.append(char(uint8_t(0x55 - sum)));
    return stage;
}

QByteArray encodeStage(int dpi, Codec codec)
{
    if (codec == Codec::Paw3955) {
        const bool twice = dpi >= 40000;
        const int base = (twice ? dpi / 2 : dpi) - 1;
        QByteArray s(5, '\0');
        s[0] = s[2] = char(base & 0xFF);
        s[1] = s[3] = char(base >> 8);
        s[4] = char(twice ? 0x11 : 0);
        return sealed(s);
    }
    if (const uint8_t *registers = registersOf(codec)) {
        const bool twice = dpi > 10000;
        const int index = std::clamp((twice ? dpi / 2 : dpi) / 50 - 1, 0, 199);
        QByteArray s(3, '\0');
        s[0] = s[1] = char(registers[index]);
        s[2] = char(twice ? 0x22 : 0);
        return sealed(s);
    }
    const auto raw = encodeDpi(dpi, dpi, codec);
    return QByteArray(reinterpret_cast<const char *>(raw.data()), 4);
}

int decodeStage(const QByteArray &stages, int index, Codec codec)
{
    const int size = stageSize(codec);
    const QByteArray s = stages.mid(index * size, size);
    if (s.size() < size || sealed(s.left(size - 1)) != s)
        return 0;
    const auto *b = reinterpret_cast<const uint8_t *>(s.constData());
    if (codec == Codec::Paw3955)
        return ((b[0] | (b[1] << 8)) + 1) * (b[4] & 0x01 ? 2 : 1);
    if (const uint8_t *registers = registersOf(codec)) {
        const auto *found = std::find(registers, registers + 200, b[0]);
        return found == registers + 200 ? 0 : (int(found - registers) + 1) * 50 * (b[2] & 0x02 ? 2 : 1);
    }
    if (codec == Codec::Core26k)
        return ((b[0] | ((b[2] & 0x0C) << 6)) + 1) * (b[2] & 0x02 ? 100 : 50) * (b[2] & 0x01 ? 2 : 1);
    return decodeDpiX(b, codec);
}

int dpiMin(Codec codec)
{
    switch (codec) {
    case Codec::Paw3395: return 100;
    case Codec::Paw3395se:
    case Codec::Paw3311:
    case Codec::Paw3315: return 200;
    default: return 50;
    }
}

int dpiMax(Codec codec)
{
    switch (codec) {
    case Codec::Paw3395: return 30000;
    case Codec::Paw3955: return 50000;
    case Codec::Core26k: return 26000;
    case Codec::Paw3395se: return 18000;
    case Codec::Paw3315: return 16000;
    case Codec::Paw3311: return 10000;
    default: return 36000;
    }
}

int dpiStep(Codec codec, int dpi)
{
    if (codec == Codec::Paw3955)
        return dpi >= 40000 ? 2 : 1;
    if (registersOf(codec))
        return dpi > 10000 ? 100 : 50;
    if (codec == Codec::Paw3950Ultra && dpi <= 10000)
        return 10;
    return dpi > 30000 ? 100 : 50;
}

int roundDpi(int dpi, Codec codec)
{
    const int v = std::clamp(dpi, dpiMin(codec), dpiMax(codec));
    const int step = dpiStep(codec, v);
    return std::min((v + step / 2) / step * step, dpiMax(codec));
}

int pollingRateFromCode(uint8_t code)
{
    switch (code) {
    case 0x01: return 1000;
    case 0x02: return 500;
    case 0x04: return 250;
    case 0x08: return 125;
    case 0x10: return 2000;
    case 0x20: return 4000;
    case 0x40: return 8000;
    }
    return 0;
}

uint8_t pollingRateCode(int hz)
{
    switch (hz) {
    case 1000: return 0x01;
    case 500: return 0x02;
    case 250: return 0x04;
    case 125: return 0x08;
    case 2000: return 0x10;
    case 4000: return 0x20;
    case 8000: return 0x40;
    }
    return 0;
}

}
