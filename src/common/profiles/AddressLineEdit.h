#pragma once

#include <cstddef>
#include <string>

// Pure text operations behind the profile dialogs' Addresses editor:
// Ctrl+/ toggles the '#' disabled marker, Ctrl+Up/Down moves whole lines.
// Offsets are character positions in the editor text; the selection is
// [selectionStart, selectionEnd] with start <= end. The newline style of
// the input (LF or CRLF) is preserved.
struct AddressTextEdit
{
    std::wstring text;
    std::size_t selectionStart = 0;
    std::size_t selectionEnd = 0;
    bool changed = false;
};

// Toggles '#' on every non-blank line the selection touches. Mixed state
// comments all of them first (the usual editor rule: uncomment only when
// every touched line is already commented). Blank lines are left alone.
AddressTextEdit toggleAddressLineComments(const std::wstring &text,
                                          std::size_t selectionStart,
                                          std::size_t selectionEnd);

// Moves the touched lines one step up (delta < 0) or down (delta > 0),
// selection following. At the top/bottom edge nothing changes.
AddressTextEdit moveAddressLines(const std::wstring &text,
                                 std::size_t selectionStart,
                                 std::size_t selectionEnd,
                                 int delta);
