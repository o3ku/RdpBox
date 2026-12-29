#pragma once

#include <cstddef>
#include <cstdint>

namespace rdp::clipboard
{
// Predefined clipboard format ids (winuser.h values), duplicated here so the
// image rules stay testable without Windows headers.
constexpr std::uint32_t kClipboardFormatBitmap = 2;       // CF_BITMAP
constexpr std::uint32_t kClipboardFormatMetafilePict = 3; // CF_METAFILEPICT
constexpr std::uint32_t kClipboardFormatDib = 8;          // CF_DIB
constexpr std::uint32_t kClipboardFormatPalette = 9;      // CF_PALETTE
constexpr std::uint32_t kClipboardFormatEnhMetafile = 14; // CF_ENHMETAFILE
constexpr std::uint32_t kClipboardFormatDibV5 = 17;       // CF_DIBV5

// A 4K screenshot is ~33 MiB as a 32bpp DIB; 64 MiB covers that with room
// while keeping a single cliprdr format-data response bounded. Images over
// the limit are not advertised (local -> remote) and not placed on the local
// clipboard (remote -> local) instead of being truncated.
constexpr std::size_t kMaxClipboardImageBytes = 64u * 1024u * 1024u;

// CF_DIB / CF_DIBV5: HGLOBAL-carried packed DIBs, the image formats that can
// cross the cliprdr channel as-is.
bool isImageClipboardFormat(std::uint32_t formatId);

// Formats whose clipboard handle is a GDI object (HBITMAP, HPALETTE,
// HENHMETAFILE, ...) rather than an HGLOBAL. Their bytes cannot be read with
// GlobalLock nor reconstructed from bytes received over cliprdr, so they must
// never be advertised to or accepted from the remote side. Windows
// synthesizes CF_DIB/CF_DIBV5 from CF_BITMAP, so excluding CF_BITMAP loses
// nothing.
bool isHandleOnlyClipboardFormat(std::uint32_t formatId);

bool fitsClipboardImageLimit(std::size_t byteSize);

// Structural validation of a packed DIB (BITMAPINFOHEADER, V4 or V5 header,
// optional color table / bitfield masks, then pixel rows). Rejects truncated
// or overflow-crafted headers before the bytes are sent to the remote side
// or handed to local applications.
bool isValidDibImage(const std::uint8_t *data, std::size_t byteSize);

// Content fingerprint of an image we placed on the local clipboard on behalf
// of the remote side. Zero means "nothing recorded" (also returned for empty
// input). FNV-1a over the bytes with the size mixed in; collision risk is
// acceptable for echo suppression, it is not a security boundary.
std::uint64_t clipboardImageFingerprint(const std::uint8_t *data, std::size_t byteSize);

// True when the image currently on the local clipboard is byte-identical to
// the one we last placed there for the remote side AND the clipboard has not
// changed since that placement (sequence number unchanged): re-advertising
// it would echo the remote clipboard back to itself. The sequence condition
// keeps a deliberate local copy of the same picture (which bumps the
// sequence) from being suppressed by the fingerprint match alone.
bool shouldSuppressImageEcho(std::uint64_t recordedFingerprint, std::uint64_t currentFingerprint,
                             std::uint32_t recordedSequence, std::uint32_t currentSequence);

// True when a clipboard-update notification belongs to our own placement of
// remote formats (sequence number unchanged since we placed them).
bool shouldSuppressClipboardEchoSequence(std::uint32_t recordedSequence, std::uint32_t currentSequence);
}
