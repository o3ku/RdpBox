#include <cassert>

#include "common/ui/MainWindowActivation.h"

int main()
{
    using ui::shouldFocusActiveSessionOnActivate;

    assert(!shouldFocusActiveSessionOnActivate(WA_INACTIVE, false));
    assert(!shouldFocusActiveSessionOnActivate(WA_ACTIVE, true));
    assert(shouldFocusActiveSessionOnActivate(WA_ACTIVE, false));
    assert(shouldFocusActiveSessionOnActivate(WA_CLICKACTIVE, false));
    assert(!shouldFocusActiveSessionOnActivate(42, false));
    assert(!shouldFocusActiveSessionOnActivate(WA_CLICKACTIVE, true));

    using ui::shouldReleaseSessionKeysOnDeactivate;
    assert(shouldReleaseSessionKeysOnDeactivate(WA_INACTIVE));
    assert(!shouldReleaseSessionKeysOnDeactivate(WA_ACTIVE));
    assert(!shouldReleaseSessionKeysOnDeactivate(WA_CLICKACTIVE));
    assert(!shouldReleaseSessionKeysOnDeactivate(42));

    return 0;
}
