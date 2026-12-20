#include "common/ui/ProfileEditBehavior.h"

ProfileEditValidationResult validateProfileEditFields(const std::wstring &name,
                                                      bool hasAddress,
                                                      const std::wstring &rustdeskId)
{
    if (name.empty() || (!hasAddress && rustdeskId.empty()))
        return ProfileEditValidationResult::MissingRequiredField;

    if (name.find(L',') != std::wstring::npos || name.find(L'"') != std::wstring::npos)
        return ProfileEditValidationResult::InvalidNameCharacter;

    return ProfileEditValidationResult::Valid;
}

int normalizedProfilePort(int port)
{
    if (port < 1 || port > 65535)
        return 3389;
    return port;
}
