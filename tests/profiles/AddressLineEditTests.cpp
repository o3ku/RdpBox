#include <cassert>
#include <string>

#include "common/profiles/AddressLineEdit.h"

int main()
{
    // Toggle the cursor line on and off.
    {
        const AddressTextEdit on = toggleAddressLineComments(L"a\nb\nc", 2, 2);
        assert(on.changed && on.text == L"a\n#b\nc");
        assert(on.selectionStart == 3 && on.selectionEnd == 3);
        const AddressTextEdit off = toggleAddressLineComments(on.text, 3, 3);
        assert(off.changed && off.text == L"a\nb\nc");
        assert(off.selectionStart == 2 && off.selectionEnd == 2);
    }

    // Mixed multi-line selection comments everything first, then uncomments.
    {
        const AddressTextEdit on = toggleAddressLineComments(L"#a\nb\nc", 0, 6);
        assert(on.text == L"#a\n#b\n#c");
        const AddressTextEdit off = toggleAddressLineComments(on.text, 0, 8);
        assert(off.text == L"a\nb\nc");
    }

    // Blank lines are skipped; an all-blank touch changes nothing.
    {
        const AddressTextEdit edit = toggleAddressLineComments(L"a\n\nb", 0, 4);
        assert(edit.text == L"#a\n\n#b");
        const AddressTextEdit blank = toggleAddressLineComments(L"a\n\nb", 2, 2);
        assert(!blank.changed && blank.text == L"a\n\nb");
    }

    // Indented comment and "# host" both uncomment cleanly.
    {
        assert(toggleAddressLineComments(L"  #a", 4, 4).text == L"  a");
        assert(toggleAddressLineComments(L"# a", 3, 3).text == L"a");
    }

    // Selection ending at a line start does not touch that line.
    {
        const AddressTextEdit edit = toggleAddressLineComments(L"a\nb", 0, 2);
        assert(edit.text == L"#a\nb");
    }

    // CRLF style is preserved.
    {
        const AddressTextEdit edit = toggleAddressLineComments(L"a\r\nb", 3, 3);
        assert(edit.text == L"a\r\n#b");
        assert(edit.selectionStart == 4);
    }

    // Repeated markers: one toggle removes the whole run, and
    // commenting a mixed selection normalizes "##" to a single '#'
    // instead of stacking a third.
    {
        assert(toggleAddressLineComments(L"##a", 3, 3).text == L"a");
        assert(toggleAddressLineComments(L"# # a", 5, 5).text == L"a");
        assert(toggleAddressLineComments(L"  ##a", 5, 5).text == L"  a");
        const AddressTextEdit on = toggleAddressLineComments(L"##a\nb", 0, 5);
        assert(on.text == L"#a\n#b");
        const AddressTextEdit off = toggleAddressLineComments(on.text, 0, 6);
        assert(off.text == L"a\nb");
        // Round trip from a hand-typed double marker.
        const AddressTextEdit roundTrip = toggleAddressLineComments(
            toggleAddressLineComments(L"##a", 0, 0).text, 0, 0);
        assert(roundTrip.text == L"#a");
    }

    // Move single line down/up, cursor follows.
    {
        const AddressTextEdit down = moveAddressLines(L"a\nbb\nc", 0, 0, 1);
        assert(down.changed && down.text == L"bb\na\nc");
        assert(down.selectionStart == 3 && down.selectionEnd == 3);
        const AddressTextEdit up = moveAddressLines(down.text, 3, 3, -1);
        assert(up.text == L"a\nbb\nc");
        assert(up.selectionStart == 0);
    }

    // Move a multi-line selection as a block.
    {
        const AddressTextEdit down = moveAddressLines(L"a\nb\nc\nd", 0, 3, 1);
        assert(down.text == L"c\na\nb\nd");
        assert(down.selectionStart == 2 && down.selectionEnd == 5);
        const AddressTextEdit up = moveAddressLines(L"a\nb\nc\nd", 4, 7, -1);
        assert(up.text == L"a\nc\nd\nb");
    }

    // Edges: first line up / last line down change nothing.
    {
        assert(!moveAddressLines(L"a\nb", 0, 0, -1).changed);
        assert(!moveAddressLines(L"a\nb", 2, 2, 1).changed);
        assert(!moveAddressLines(L"only", 0, 0, 1).changed);
        assert(!moveAddressLines(L"only", 0, 0, -1).changed);
    }

    // Disabled lines move like any other; CRLF preserved.
    {
        const AddressTextEdit edit = moveAddressLines(L"#a\r\nb", 0, 0, 1);
        assert(edit.text == L"b\r\n#a");
        assert(edit.selectionStart == 3);
    }

    return 0;
}
