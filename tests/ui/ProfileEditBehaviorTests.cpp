#include <cassert>

#include "common/ui/ProfileEditBehavior.h"

int main()
{
    assert(validateProfileEditFields(L"name", true, L"") == ProfileEditValidationResult::Valid);
    // Tunnel-only: no address, but a RustDesk id.
    assert(validateProfileEditFields(L"name", false, L"123456789")
           == ProfileEditValidationResult::Valid);
    assert(validateProfileEditFields(L"", true, L"")
           == ProfileEditValidationResult::MissingRequiredField);
    // Nothing to connect to.
    assert(validateProfileEditFields(L"name", false, L"")
           == ProfileEditValidationResult::MissingRequiredField);
    assert(validateProfileEditFields(L"bad,name", true, L"")
           == ProfileEditValidationResult::InvalidNameCharacter);
    assert(validateProfileEditFields(L"bad\"name", false, L"123456789")
           == ProfileEditValidationResult::InvalidNameCharacter);

    // Duplicate names are refused in the dialog, case-insensitively, but
    // keeping the edited profile's own name (any case) is fine.
    const std::vector<std::wstring> existing = {L"Alpha", L"beta"};
    assert(validateProfileEditFields(L"alpha", true, L"", existing, L"")
           == ProfileEditValidationResult::DuplicateName);
    assert(validateProfileEditFields(L"ALPHA", true, L"", existing, L"Alpha")
           == ProfileEditValidationResult::Valid);
    assert(validateProfileEditFields(L"gamma", true, L"", existing, L"Alpha")
           == ProfileEditValidationResult::Valid);
    // A more specific error still wins over the duplicate check.
    assert(validateProfileEditFields(L"Alpha", false, L"", existing, L"")
           == ProfileEditValidationResult::MissingRequiredField);

    Profile before;
    before.name = L"alpha";
    before.host = L"host1";
    before.password = L"secret";
    Profile renamed = before;
    renamed.name = L"alpha2";
    assert(!profileConnectionFieldsChanged(before, renamed));
    Profile passwordChanged = before;
    passwordChanged.password = L"other";
    assert(profileConnectionFieldsChanged(before, passwordChanged));
    Profile addressChanged = before;
    addressChanged.extraAddresses = {L"host2"};
    assert(profileConnectionFieldsChanged(before, addressChanged));

    Profile copy = before;
    copy.extraAddresses = {L"host2:3390"};
    assert(profileCopyText(copy) == L"host1\r\nhost2:3390");
    Profile tunnelOnly;
    tunnelOnly.name = L"tunnel";
    tunnelOnly.rustdeskId = L"123456789";
    assert(profileCopyText(tunnelOnly) == L"123456789");

    // Self-hosted RustDesk IDs are shorter or custom: no 9-digit rule.
    assert(isValidRustDeskId(L"123456789"));
    assert(isValidRustDeskId(L"12345"));
    assert(isValidRustDeskId(L"my-pc_1"));
    assert(isValidRustDeskId(L" 12345 "));
    assert(!isValidRustDeskId(L""));
    assert(!isValidRustDeskId(L"   "));
    assert(!isValidRustDeskId(L"12 345"));

    assert(normalizedProfilePort(1) == 1);
    assert(normalizedProfilePort(3389) == 3389);
    assert(normalizedProfilePort(65535) == 65535);
    assert(normalizedProfilePort(0) == 3389);
    assert(normalizedProfilePort(65536) == 3389);
    assert(normalizedProfilePort(-1) == 3389);

    return 0;
}
