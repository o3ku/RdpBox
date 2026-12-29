#include <cassert>
#include <cstdint>
#include <limits>

#include <windows.h>
#include <shlobj.h>

#include "common/rdp/WindowsClipboardBehavior.h"

int main()
{
    assert(rdp::clipboard::shouldSyncClipboard(true, false, false));
    assert(!rdp::clipboard::shouldSyncClipboard(false, false, false));
    assert(!rdp::clipboard::shouldSyncClipboard(true, true, false));
    assert(!rdp::clipboard::shouldSyncClipboard(true, false, true));

    constexpr std::uint32_t htmlFormat = 49152;
    assert(rdp::clipboard::shouldAdvertiseClipboardFormat(CF_UNICODETEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_TEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_OEMTEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(htmlFormat, true, htmlFormat));
    assert(rdp::clipboard::shouldAdvertiseClipboardFormat(CF_TEXT, false, htmlFormat));
    assert(rdp::clipboard::shouldAdvertiseClipboardFormat(htmlFormat, false, htmlFormat));

    // Image formats cross as DIB/DIBV5; GDI-handle formats never do, with
    // or without unicode text alongside (the screenshot case has none).
    assert(rdp::clipboard::shouldAdvertiseClipboardFormat(CF_DIB, false, htmlFormat));
    assert(rdp::clipboard::shouldAdvertiseClipboardFormat(CF_DIBV5, false, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_BITMAP, false, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_BITMAP, true, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_PALETTE, false, htmlFormat));
    assert(!rdp::clipboard::shouldAdvertiseClipboardFormat(CF_ENHMETAFILE, false, htmlFormat));
    assert(rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_DIB, false, htmlFormat));
    assert(rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_DIBV5, false, htmlFormat));
    assert(!rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_BITMAP, false, htmlFormat));

    assert(rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_UNICODETEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_TEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_OEMTEXT, true, htmlFormat));
    assert(!rdp::clipboard::shouldAcceptRemoteClipboardFormat(htmlFormat, true, htmlFormat));
    assert(rdp::clipboard::shouldAcceptRemoteClipboardFormat(CF_TEXT, false, htmlFormat));

    assert(rdp::clipboard::fileContentsRequestBufferSize(true, 1234) == sizeof(std::uint64_t));
    assert(rdp::clipboard::fileContentsRequestBufferSize(false, 1234) == 1234);
    assert(rdp::clipboard::fileContentsRequestBufferSize(false, 0) == 0);

    assert(rdp::clipboard::boundedFileContentsResponseSize(false, 10, 20) == 0);
    assert(rdp::clipboard::boundedFileContentsResponseSize(true, 10, 20) == 10);
    assert(rdp::clipboard::boundedFileContentsResponseSize(true, 20, 10) == 10);
    assert(rdp::clipboard::boundedFileContentsResponseSize(true, 0, 10) == 0);

    assert(rdp::clipboard::canAddClipboardFile(0));
    assert(rdp::clipboard::canAddClipboardFile(rdp::clipboard::kMaxClipboardFileCount - 1));
    assert(!rdp::clipboard::canAddClipboardFile(rdp::clipboard::kMaxClipboardFileCount));

    assert(rdp::clipboard::canTraverseClipboardDirectoryDepth(0));
    assert(rdp::clipboard::canTraverseClipboardDirectoryDepth(rdp::clipboard::kMaxClipboardDirectoryDepth - 1));
    assert(!rdp::clipboard::canTraverseClipboardDirectoryDepth(rdp::clipboard::kMaxClipboardDirectoryDepth));

    assert(rdp::clipboard::nextClipboardFileArrayCapacity(0) == 16);
    assert(rdp::clipboard::nextClipboardFileArrayCapacity(16) == 32);

    assert(rdp::clipboard::shouldSkipClipboardDirectoryEntry(L".", true, false));
    assert(!rdp::clipboard::shouldSkipClipboardDirectoryEntry(L".", false, false));
    assert(rdp::clipboard::shouldSkipClipboardDirectoryEntry(L"..", true, false));
    assert(rdp::clipboard::shouldSkipClipboardDirectoryEntry(L"..", false, false));
    assert(rdp::clipboard::shouldSkipClipboardDirectoryEntry(L"link", false, true));
    assert(!rdp::clipboard::shouldSkipClipboardDirectoryEntry(L"file.txt", false, false));

    assert(rdp::clipboard::clipboardPathPrefixLength(L"C:\\Temp\\file.txt") == 8);
    assert(rdp::clipboard::clipboardPathPrefixLength(L"file.txt") == 1);
    assert(rdp::clipboard::clipboardPathPrefixLength(L"") == 1);

    constexpr std::size_t maxSize = std::numeric_limits<std::size_t>::max();

    assert(rdp::clipboard::fileGroupDescriptorByteSize(0, 16) == 4);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(3, 16) == 52);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(7, 1) == 11);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(3, 0) == 0);

    // Boundary of the clamp, for a descriptor size that divides the headroom evenly.
    constexpr std::size_t descriptorSize = 16;
    const std::size_t largestFitting = (maxSize - 4u) / descriptorSize;

    assert(rdp::clipboard::fileGroupDescriptorByteSize(largestFitting, descriptorSize)
           == 4ull + largestFitting * descriptorSize);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(largestFitting + 1, descriptorSize) == 0);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(maxSize, descriptorSize) == 0);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(maxSize, maxSize) == 0);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(maxSize, 1) == 0);

    // A descriptor size with a remainder: the largest fitting count still has to be computed from
    // the floor, and one more item must be rejected rather than wrap.
    constexpr std::size_t oddDescriptorSize = 3;
    const std::size_t oddLargestFitting = (maxSize - 4u) / oddDescriptorSize;
    assert(rdp::clipboard::fileGroupDescriptorByteSize(oddLargestFitting - 1, oddDescriptorSize)
           == 4ull + (oddLargestFitting - 1) * oddDescriptorSize);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(oddLargestFitting, oddDescriptorSize)
           == 4ull + oddLargestFitting * oddDescriptorSize);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(oddLargestFitting + 1, oddDescriptorSize) == 0);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(oddLargestFitting + 2, oddDescriptorSize) == 0);

    // Real world shapes: the clipboard caps the descriptor array at kMaxClipboardFileCount, and an
    // empty list still needs the 4 byte cItems header.
    assert(rdp::clipboard::fileGroupDescriptorByteSize(0, sizeof(FILEDESCRIPTORW)) == 4);
    assert(rdp::clipboard::fileGroupDescriptorByteSize(1, sizeof(FILEDESCRIPTORW))
           == 4 + sizeof(FILEDESCRIPTORW));
    assert(rdp::clipboard::fileGroupDescriptorByteSize(rdp::clipboard::kMaxClipboardFileCount,
                                                       sizeof(FILEDESCRIPTORW))
           == 4 + rdp::clipboard::kMaxClipboardFileCount * sizeof(FILEDESCRIPTORW));

    // Directory detection: FILE_ATTRIBUTE_DIRECTORY without the 0xFFFFFFFF
    // wildcard of a failed GetFileAttributes query.
    assert(!rdp::clipboard::isDirectoryDescriptorEntry(0));                       // plain file
    assert(!rdp::clipboard::isDirectoryDescriptorEntry(FILE_ATTRIBUTE_ARCHIVE));                    // archive file
    assert(rdp::clipboard::isDirectoryDescriptorEntry(FILE_ATTRIBUTE_DIRECTORY));                     // directory
    assert(rdp::clipboard::isDirectoryDescriptorEntry(FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY));                     // dir + readonly
    assert(!rdp::clipboard::isDirectoryDescriptorEntry(INVALID_FILE_ATTRIBUTES));             // attributes query failed

    return 0;
}
