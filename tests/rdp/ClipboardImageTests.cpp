#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

#include "common/rdp/ClipboardImage.h"

namespace
{
void writeU16(std::vector<std::uint8_t> &data, std::size_t offset, std::uint16_t value)
{
    std::memcpy(data.data() + offset, &value, sizeof(value));
}

void writeU32(std::vector<std::uint8_t> &data, std::size_t offset, std::uint32_t value)
{
    std::memcpy(data.data() + offset, &value, sizeof(value));
}

void writeI32(std::vector<std::uint8_t> &data, std::size_t offset, std::int32_t value)
{
    std::memcpy(data.data() + offset, &value, sizeof(value));
}

// Packed DIB with the given geometry; pixel area sized exactly, optionally
// truncated by `dropBytes`.
std::vector<std::uint8_t> makeDib(std::int32_t width, std::int32_t height, std::uint16_t bitCount,
                                  std::uint32_t headerSize = 40, std::uint32_t compression = 0,
                                  std::uint32_t colorsUsed = 0, std::size_t dropBytes = 0)
{
    std::size_t colorEntries = colorsUsed;
    if (bitCount <= 8 && colorEntries == 0)
        colorEntries = std::size_t{1} << bitCount;
    const std::size_t masks = (compression == 3 && headerSize == 40) ? 12 : 0;
    const std::size_t stride = ((static_cast<std::size_t>(width) * bitCount + 31) / 32) * 4;
    const std::size_t rows = height < 0 ? static_cast<std::size_t>(-height)
                                        : static_cast<std::size_t>(height);
    std::vector<std::uint8_t> data(headerSize + masks + colorEntries * 4 + stride * rows, 0x5a);
    writeU32(data, 0, headerSize);
    writeI32(data, 4, width);
    writeI32(data, 8, height);
    writeU16(data, 12, 1);
    writeU16(data, 14, bitCount);
    writeU32(data, 16, compression);
    writeU32(data, 32, colorsUsed);
    if (dropBytes > 0)
        data.resize(data.size() - dropBytes);
    return data;
}

bool valid(const std::vector<std::uint8_t> &data)
{
    return rdp::clipboard::isValidDibImage(data.data(), data.size());
}
}

int main()
{
    using namespace rdp::clipboard;

    assert(isImageClipboardFormat(kClipboardFormatDib));
    assert(isImageClipboardFormat(kClipboardFormatDibV5));
    assert(!isImageClipboardFormat(kClipboardFormatBitmap));
    assert(!isImageClipboardFormat(13)); // CF_UNICODETEXT

    assert(isHandleOnlyClipboardFormat(kClipboardFormatBitmap));
    assert(isHandleOnlyClipboardFormat(kClipboardFormatPalette));
    assert(isHandleOnlyClipboardFormat(kClipboardFormatMetafilePict));
    assert(isHandleOnlyClipboardFormat(kClipboardFormatEnhMetafile));
    assert(!isHandleOnlyClipboardFormat(kClipboardFormatDib));
    assert(!isHandleOnlyClipboardFormat(kClipboardFormatDibV5));

    assert(!fitsClipboardImageLimit(0));
    assert(fitsClipboardImageLimit(1));
    assert(fitsClipboardImageLimit(kMaxClipboardImageBytes));
    assert(!fitsClipboardImageLimit(kMaxClipboardImageBytes + 1));

    // Valid shapes: 32bpp screenshot, top-down, 24bpp odd width (row
    // padding), 8bpp with full color table, V5 header, bitfields masks.
    assert(valid(makeDib(1920, 1080, 32)));
    assert(valid(makeDib(640, -480, 32)));
    assert(valid(makeDib(333, 10, 24)));
    assert(valid(makeDib(16, 16, 8)));
    assert(valid(makeDib(16, 16, 8, 40, 0, 16)));
    assert(valid(makeDib(64, 64, 32, 124)));
    assert(valid(makeDib(64, 64, 32, 40, 3)));
    assert(valid(makeDib(64, 64, 32, 108, 3)));
    assert(valid(makeDib(1, 1, 1)));

    // Trailing slack (GlobalSize rounding) is fine.
    {
        auto data = makeDib(4, 4, 32);
        data.resize(data.size() + 64, 0);
        assert(valid(data));
    }

    // Invalid: truncated pixels, truncated header, core header, bad
    // geometry, bad bit count, RLE compression, oversize color table.
    assert(!valid(makeDib(64, 64, 32, 40, 0, 0, 1)));
    assert(!valid(makeDib(16, 16, 8, 40, 0, 0, 100)));
    assert(!isValidDibImage(nullptr, 0));
    {
        auto data = makeDib(4, 4, 32);
        data.resize(39);
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeU32(data, 0, 12); // BITMAPCOREHEADER
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeI32(data, 4, 0);
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeI32(data, 8, 0);
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeU16(data, 12, 2); // planes
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeU16(data, 14, 7);
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeU32(data, 16, 1); // BI_RLE8
        assert(!valid(data));
    }
    {
        auto data = makeDib(4, 4, 32);
        writeU32(data, 32, 1000); // colorsUsed beyond a palette
        assert(!valid(data));
    }
    {
        // Header claims a huge image the buffer cannot hold.
        auto data = makeDib(4, 4, 32);
        writeI32(data, 4, 100000);
        writeI32(data, 8, 100000);
        assert(!valid(data));
    }

    // Fingerprints: stable, content- and size-sensitive, zero for empty.
    const auto dib = makeDib(8, 8, 32);
    const std::uint64_t fingerprint = clipboardImageFingerprint(dib.data(), dib.size());
    assert(fingerprint != 0);
    assert(fingerprint == clipboardImageFingerprint(dib.data(), dib.size()));
    {
        auto changed = dib;
        changed.back() ^= 0xff;
        assert(fingerprint != clipboardImageFingerprint(changed.data(), changed.size()));
    }
    assert(clipboardImageFingerprint(nullptr, 0) == 0);
    assert(clipboardImageFingerprint(dib.data(), 0) == 0);

    // Echo suppression needs both the fingerprint and an unchanged
    // clipboard sequence: a deliberate copy of the same picture bumps the
    // sequence and must not be suppressed.
    assert(shouldSuppressImageEcho(fingerprint, fingerprint, 42, 42));
    assert(!shouldSuppressImageEcho(fingerprint, fingerprint, 42, 43));
    assert(!shouldSuppressImageEcho(fingerprint, fingerprint, 0, 42));
    assert(!shouldSuppressImageEcho(0, fingerprint, 42, 42));
    assert(!shouldSuppressImageEcho(fingerprint, 0, 42, 42));
    assert(!shouldSuppressImageEcho(fingerprint, fingerprint + 1, 42, 42));

    assert(shouldSuppressClipboardEchoSequence(42, 42));
    assert(!shouldSuppressClipboardEchoSequence(0, 42));
    assert(!shouldSuppressClipboardEchoSequence(42, 43));

    return 0;
}
