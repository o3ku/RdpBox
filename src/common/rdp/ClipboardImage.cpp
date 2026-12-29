#include "ClipboardImage.h"

#include <cstring>
#include <limits>

namespace rdp::clipboard
{
namespace
{
std::uint16_t readU16(const std::uint8_t *data, std::size_t offset)
{
    std::uint16_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

std::uint32_t readU32(const std::uint8_t *data, std::size_t offset)
{
    std::uint32_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

std::int32_t readI32(const std::uint8_t *data, std::size_t offset)
{
    std::int32_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}
}

bool isImageClipboardFormat(std::uint32_t formatId)
{
    return formatId == kClipboardFormatDib || formatId == kClipboardFormatDibV5;
}

bool isHandleOnlyClipboardFormat(std::uint32_t formatId)
{
    return formatId == kClipboardFormatBitmap
        || formatId == kClipboardFormatMetafilePict
        || formatId == kClipboardFormatPalette
        || formatId == kClipboardFormatEnhMetafile;
}

bool fitsClipboardImageLimit(std::size_t byteSize)
{
    return byteSize > 0 && byteSize <= kMaxClipboardImageBytes;
}

bool isValidDibImage(const std::uint8_t *data, std::size_t byteSize)
{
    // BITMAPINFOHEADER is 40 bytes; V4 is 108, V5 is 124. The old
    // BITMAPCOREHEADER (12 bytes) is not produced by modern Windows
    // clipboard synthesis and is rejected.
    constexpr std::uint32_t kBitmapInfoHeaderSize = 40;
    constexpr std::uint32_t kBitmapV5HeaderSize = 124;
    if (!data || byteSize < kBitmapInfoHeaderSize || !fitsClipboardImageLimit(byteSize))
        return false;

    const std::uint32_t headerSize = readU32(data, 0);
    if (headerSize < kBitmapInfoHeaderSize || headerSize > kBitmapV5HeaderSize
        || headerSize > byteSize) {
        return false;
    }

    const std::int32_t width = readI32(data, 4);
    const std::int32_t height = readI32(data, 8);
    const std::uint16_t planes = readU16(data, 12);
    const std::uint16_t bitCount = readU16(data, 14);
    const std::uint32_t compression = readU32(data, 16);
    const std::uint32_t colorsUsed = readU32(data, 32);

    if (width <= 0 || height == 0 || planes != 1)
        return false;
    if (bitCount != 1 && bitCount != 4 && bitCount != 8 && bitCount != 16
        && bitCount != 24 && bitCount != 32) {
        return false;
    }
    // BI_RGB (0) or BI_BITFIELDS (3); RLE/JPEG/PNG-compressed DIBs are not
    // valid clipboard images.
    if (compression != 0 && compression != 3)
        return false;

    std::uint64_t offset = headerSize;
    // With a 40-byte header, BI_BITFIELDS masks follow the header; V4/V5
    // headers carry the masks inside.
    if (compression == 3 && headerSize == kBitmapInfoHeaderSize)
        offset += 3u * sizeof(std::uint32_t);

    std::uint64_t colorTableEntries = colorsUsed;
    if (bitCount <= 8 && colorTableEntries == 0)
        colorTableEntries = 1ull << bitCount;
    if (colorTableEntries > 256)
        return false;
    offset += colorTableEntries * sizeof(std::uint32_t);

    const std::uint64_t rowBits = static_cast<std::uint64_t>(width) * bitCount;
    const std::uint64_t stride = ((rowBits + 31) / 32) * 4;
    const std::uint64_t rows = height < 0
        ? static_cast<std::uint64_t>(-static_cast<std::int64_t>(height))
        : static_cast<std::uint64_t>(height);
    if (stride != 0 && rows > std::numeric_limits<std::uint64_t>::max() / stride)
        return false;
    offset += stride * rows;

    return offset <= byteSize;
}

std::uint64_t clipboardImageFingerprint(const std::uint8_t *data, std::size_t byteSize)
{
    if (!data || byteSize == 0)
        return 0;

    std::uint64_t hash = 1469598103934665603ull; // FNV-1a 64 offset basis
    for (std::size_t i = 0; i < byteSize; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ull; // FNV prime
    }
    hash ^= static_cast<std::uint64_t>(byteSize) + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash == 0 ? 1 : hash;
}

bool shouldSuppressImageEcho(std::uint64_t recordedFingerprint, std::uint64_t currentFingerprint,
                             std::uint32_t recordedSequence, std::uint32_t currentSequence)
{
    return recordedFingerprint != 0 && recordedFingerprint == currentFingerprint
        && shouldSuppressClipboardEchoSequence(recordedSequence, currentSequence);
}

bool shouldSuppressClipboardEchoSequence(std::uint32_t recordedSequence, std::uint32_t currentSequence)
{
    return recordedSequence != 0 && recordedSequence == currentSequence;
}
}
