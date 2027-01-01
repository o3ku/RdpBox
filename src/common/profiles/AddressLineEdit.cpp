#include "common/profiles/AddressLineEdit.h"

#include <algorithm>
#include <vector>

namespace
{
struct Lines
{
    std::vector<std::wstring> lines;
    std::wstring newline = L"\n";
};

Lines splitLines(const std::wstring &text)
{
    Lines out;
    if (text.find(L"\r\n") != std::wstring::npos)
        out.newline = L"\r\n";
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = text.find(L'\n', start);
        if (pos == std::wstring::npos) {
            out.lines.push_back(text.substr(start));
            break;
        }
        std::wstring line = text.substr(start, pos - start);
        if (!line.empty() && line.back() == L'\r')
            line.pop_back();
        out.lines.push_back(std::move(line));
        start = pos + 1;
    }
    return out;
}

std::wstring joinLines(const Lines &lines)
{
    std::wstring out;
    for (std::size_t i = 0; i < lines.lines.size(); ++i) {
        if (i != 0)
            out += lines.newline;
        out += lines.lines[i];
    }
    return out;
}

// Character offset of each line start in the joined text.
std::vector<std::size_t> lineStarts(const Lines &lines)
{
    std::vector<std::size_t> starts;
    starts.reserve(lines.lines.size());
    std::size_t offset = 0;
    for (const std::wstring &line : lines.lines) {
        starts.push_back(offset);
        offset += line.size() + lines.newline.size();
    }
    return starts;
}

std::size_t lineAt(const std::vector<std::size_t> &starts, std::size_t offset)
{
    std::size_t line = 0;
    while (line + 1 < starts.size() && starts[line + 1] <= offset)
        ++line;
    return line;
}

// Lines the selection touches. A selection ending exactly at a line start
// does not touch that line (editor convention).
void touchedLines(const Lines &lines, std::size_t selectionStart,
                  std::size_t selectionEnd, std::size_t &first, std::size_t &last)
{
    const std::vector<std::size_t> starts = lineStarts(lines);
    first = lineAt(starts, selectionStart);
    last = lineAt(starts, selectionEnd);
    if (last > first && selectionEnd == starts[last])
        --last;
}

bool isBlank(const std::wstring &line)
{
    return line.find_first_not_of(L" \t\r") == std::wstring::npos;
}

bool isCommented(const std::wstring &line)
{
    const std::size_t first = line.find_first_not_of(L" \t");
    return first != std::wstring::npos && line[first] == L'#';
}

// Removes every leading '#' marker (with whitespace between/after them,
// "##host" / "# # host"), keeping the indent before the first marker.
// Returns the number of characters removed.
std::size_t stripCommentMarkers(std::wstring &line)
{
    const std::size_t indent = line.find_first_not_of(L" \t");
    if (indent == std::wstring::npos || line[indent] != L'#')
        return 0;
    std::size_t pos = indent;
    while (pos < line.size() && line[pos] == L'#') {
        const std::size_t rest = line.find_first_not_of(L" \t", pos + 1);
        pos = rest == std::wstring::npos ? line.size() : rest;
    }
    line.erase(indent, pos - indent);
    return pos - indent;
}
}

AddressTextEdit toggleAddressLineComments(const std::wstring &text,
                                          std::size_t selectionStart,
                                          std::size_t selectionEnd)
{
    AddressTextEdit result{ text, selectionStart, selectionEnd, false };
    if (selectionStart > selectionEnd)
        std::swap(selectionStart, selectionEnd);
    selectionStart = std::min(selectionStart, text.size());
    selectionEnd = std::min(selectionEnd, text.size());

    Lines lines = splitLines(text);
    std::size_t first = 0;
    std::size_t last = 0;
    touchedLines(lines, selectionStart, selectionEnd, first, last);

    bool anyContent = false;
    bool anyUncommented = false;
    for (std::size_t i = first; i <= last; ++i) {
        if (isBlank(lines.lines[i]))
            continue;
        anyContent = true;
        if (!isCommented(lines.lines[i]))
            anyUncommented = true;
    }
    if (!anyContent)
        return result;

    const bool comment = anyUncommented;
    // Selection shifts by the markers added/removed at or before it.
    const std::vector<std::size_t> starts = lineStarts(lines);
    long long startShift = 0;
    long long endShift = 0;
    for (std::size_t i = first; i <= last; ++i) {
        std::wstring &line = lines.lines[i];
        if (isBlank(line))
            continue;
        long long delta = 0;
        if (comment) {
            if (isCommented(line)) {
                // Already disabled: normalize a stray "##" run to the
                // single stored marker instead of stacking another.
                const std::size_t removed = stripCommentMarkers(line);
                line.insert(line.begin(), L'#');
                delta = 1 - static_cast<long long>(removed);
                if (delta == 0)
                    continue;
            } else {
                line.insert(line.begin(), L'#');
                delta = 1;
            }
        } else {
            // One toggle removes the whole marker run, however the
            // line was typed ("##host", "# # host").
            delta = -static_cast<long long>(stripCommentMarkers(line));
        }
        if (starts[i] <= selectionStart)
            startShift += delta;
        if (starts[i] <= selectionEnd)
            endShift += delta;
    }

    result.text = joinLines(lines);
    result.selectionStart = static_cast<std::size_t>(
        std::max<long long>(0, static_cast<long long>(selectionStart) + startShift));
    result.selectionEnd = static_cast<std::size_t>(
        std::max<long long>(0, static_cast<long long>(selectionEnd) + endShift));
    result.changed = result.text != text;
    return result;
}

AddressTextEdit moveAddressLines(const std::wstring &text,
                                 std::size_t selectionStart,
                                 std::size_t selectionEnd,
                                 int delta)
{
    AddressTextEdit result{ text, selectionStart, selectionEnd, false };
    if (delta == 0)
        return result;
    if (selectionStart > selectionEnd)
        std::swap(selectionStart, selectionEnd);
    selectionStart = std::min(selectionStart, text.size());
    selectionEnd = std::min(selectionEnd, text.size());

    Lines lines = splitLines(text);
    std::size_t first = 0;
    std::size_t last = 0;
    touchedLines(lines, selectionStart, selectionEnd, first, last);

    std::size_t swapWith = 0;
    if (delta < 0) {
        if (first == 0)
            return result;
        swapWith = first - 1;
    } else {
        if (last + 1 >= lines.lines.size())
            return result;
        swapWith = last + 1;
    }

    const std::size_t swappedLength = lines.lines[swapWith].size() + lines.newline.size();
    const std::wstring moved = lines.lines[swapWith];
    lines.lines.erase(lines.lines.begin() + static_cast<std::ptrdiff_t>(swapWith));
    const std::size_t insertAt = delta < 0 ? last : first;
    lines.lines.insert(lines.lines.begin() + static_cast<std::ptrdiff_t>(insertAt), moved);

    const long long shift = delta < 0
        ? -static_cast<long long>(swappedLength)
        : static_cast<long long>(swappedLength);
    result.text = joinLines(lines);
    result.selectionStart = static_cast<std::size_t>(
        std::max<long long>(0, static_cast<long long>(selectionStart) + shift));
    result.selectionEnd = static_cast<std::size_t>(
        std::max<long long>(0, static_cast<long long>(selectionEnd) + shift));
    result.changed = result.text != text;
    return result;
}
