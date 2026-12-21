#pragma once

#include "common/profiles/Profile.h"

#include <string>
#include <vector>

enum class ProfileEditValidationResult
{
    Valid,
    MissingRequiredField,
    InvalidNameCharacter,
    DuplicateName,
};

// A profile needs a name and something to connect to: at least one address,
// a RustDesk id (tunnel-only), or both.
ProfileEditValidationResult validateProfileEditFields(const std::wstring &name,
                                                      bool hasAddress,
                                                      const std::wstring &rustdeskId);

// As above, plus a case-insensitive duplicate-name check against the other
// profiles, so the dialog can refuse before closing and losing the edits.
// originalName is the name being edited (empty for a new profile); keeping
// it, in any case, is not a duplicate.
ProfileEditValidationResult validateProfileEditFields(const std::wstring &name,
                                                      bool hasAddress,
                                                      const std::wstring &rustdeskId,
                                                      const std::vector<std::wstring> &existingNames,
                                                      const std::wstring &originalName);

// True when an edit changes anything a (re)connect would use, so the caller
// can offer to reconnect now. A rename alone does not count.
bool profileConnectionFieldsChanged(const Profile &before, const Profile &after);

// What Copy Address puts on the clipboard: the address lines, or the
// RustDesk ID for a tunnel-only profile.
std::wstring profileCopyText(const Profile &profile);

int normalizedProfilePort(int port);

// A RustDesk ID is whatever the relay knows the peer by: 9-10 digits on the
// public server, but self-hosted servers use shorter or custom alphanumeric
// IDs, so accept any non-empty ID without spaces.
bool isValidRustDeskId(const std::wstring &text);
