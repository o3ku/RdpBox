#include <cassert>

#include "common/ui/ProfileEditBehavior.h"

int main()
{
    assert(validateProfileEditFields(L"name", true) == ProfileEditValidationResult::Valid);
    assert(validateProfileEditFields(L"", true)
           == ProfileEditValidationResult::MissingRequiredField);
    // Nothing to connect to: an address is required.
    assert(validateProfileEditFields(L"name", false)
           == ProfileEditValidationResult::MissingRequiredField);
    assert(validateProfileEditFields(L"bad,name", true)
           == ProfileEditValidationResult::InvalidNameCharacter);
    assert(validateProfileEditFields(L"bad\"name", true)
           == ProfileEditValidationResult::InvalidNameCharacter);

    // Duplicate names are refused in the dialog, case-insensitively, but
    // keeping the edited profile's own name (any case) is fine.
    const std::vector<std::wstring> existing = {L"Alpha", L"beta"};
    assert(validateProfileEditFields(L"alpha", true, existing, L"")
           == ProfileEditValidationResult::DuplicateName);
    assert(validateProfileEditFields(L"ALPHA", true, existing, L"Alpha")
           == ProfileEditValidationResult::Valid);
    assert(validateProfileEditFields(L"gamma", true, existing, L"Alpha")
           == ProfileEditValidationResult::Valid);
    // A more specific error still wins over the duplicate check.
    assert(validateProfileEditFields(L"Alpha", false, existing, L"")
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
    Profile noAddress;
    noAddress.name = L"legacy";
    assert(profileCopyText(noAddress).empty());

    assert(normalizedProfilePort(1) == 1);
    assert(normalizedProfilePort(3389) == 3389);
    assert(normalizedProfilePort(65535) == 65535);
    assert(normalizedProfilePort(0) == 3389);
    assert(normalizedProfilePort(65536) == 3389);
    assert(normalizedProfilePort(-1) == 3389);

    return 0;
}
