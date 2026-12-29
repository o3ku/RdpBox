#pragma once

#include "common/NativeTypes.h"
#include "common/rdp/RdpWinKeyCodes.h"

namespace ui
{
inline bool shouldFocusActiveSessionOnActivate(UINT state, bool minimized)
{
    if (minimized)
        return false;

    return state == WA_ACTIVE || state == WA_CLICKACTIVE;
}

// Deactivation, including minimization, is when WM_KILLFOCUS may not reach
// the session view before the user starts pressing keys elsewhere.
inline bool shouldReleaseSessionKeysOnDeactivate(UINT state)
{
    return state == WA_INACTIVE;
}
}
