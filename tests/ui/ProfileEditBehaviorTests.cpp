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

    assert(normalizedProfilePort(1) == 1);
    assert(normalizedProfilePort(3389) == 3389);
    assert(normalizedProfilePort(65535) == 65535);
    assert(normalizedProfilePort(0) == 3389);
    assert(normalizedProfilePort(65536) == 3389);
    assert(normalizedProfilePort(-1) == 3389);

    return 0;
}
