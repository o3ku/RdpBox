#pragma once

#include <string>

enum class ProfileEditValidationResult
{
    Valid,
    MissingRequiredField,
    InvalidNameCharacter,
};

// A profile needs a name and something to connect to: at least one address,
// a RustDesk id (tunnel-only), or both.
ProfileEditValidationResult validateProfileEditFields(const std::wstring &name,
                                                      bool hasAddress,
                                                      const std::wstring &rustdeskId);

int normalizedProfilePort(int port);
