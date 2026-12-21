#include "common/ui/ProfileEditBehavior.h"

#include <algorithm>
#include <cwctype>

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

ProfileEditValidationResult validateProfileEditFields(const std::wstring &name,
                                                      bool hasAddress,
                                                      const std::wstring &rustdeskId,
                                                      const std::vector<std::wstring> &existingNames,
                                                      const std::wstring &originalName)
{
    const ProfileEditValidationResult base =
        validateProfileEditFields(name, hasAddress, rustdeskId);
    if (base != ProfileEditValidationResult::Valid)
        return base;

    for (const std::wstring &existing : existingNames) {
        if (profileNamesEqual(existing, name) && !profileNamesEqual(existing, originalName))
            return ProfileEditValidationResult::DuplicateName;
    }
    return ProfileEditValidationResult::Valid;
}

bool profileConnectionFieldsChanged(const Profile &before, const Profile &after)
{
    return before.host != after.host || before.port != after.port
        || before.extraAddresses != after.extraAddresses
        || before.username != after.username || before.password != after.password
        || before.domain != after.domain
        || before.clipboardEnabled != after.clipboardEnabled
        || before.ignoreCertificate != after.ignoreCertificate
        || before.fullScreenOnConnect != after.fullScreenOnConnect
        || before.rustdeskId != after.rustdeskId
        || before.rustdeskPassword != after.rustdeskPassword;
}

std::wstring profileCopyText(const Profile &profile)
{
    std::wstring text;
    for (const std::wstring &line : profileAddressLines(profile)) {
        if (!text.empty())
            text += L"\r\n";
        text += line;
    }
    if (text.empty())
        text = profile.rustdeskId;
    return text;
}

bool isValidRustDeskId(const std::wstring &text)
{
    const auto notSpace = [](wchar_t c) { return std::iswspace(c) == 0; };
    const auto first = std::find_if(text.begin(), text.end(), notSpace);
    const auto last = std::find_if(text.rbegin(), text.rend(), notSpace).base();
    if (first >= last)
        return false;
    return std::all_of(first, last, [](wchar_t c) {
        return std::iswalnum(c) != 0 || c == L'-' || c == L'_';
    });
}
