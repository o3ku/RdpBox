#include <cassert>
#include <cstdint>

#include "common/rdp/OleThreadInitialization.h"

int main()
{
    using rdp::oleInitOutcome;

    // S_OK / S_FALSE both took an initialization reference that exactly one
    // OleUninitialize must balance (S_FALSE = already initialized as STA).
    assert(oleInitOutcome(0).uninitialize);
    assert(oleInitOutcome(1).uninitialize);

    // RPC_E_CHANGED_MODE: the thread already belongs to another apartment;
    // our call took no reference and must not uninitialize theirs.
    assert(!oleInitOutcome(static_cast<std::int32_t>(0x80010106u)).uninitialize);
    // E_OUTOFMEMORY and other failures likewise took no reference.
    assert(!oleInitOutcome(static_cast<std::int32_t>(0x8007000Eu)).uninitialize);
    assert(!oleInitOutcome(-1).uninitialize);

    // The RAII guard itself is a no-op off Windows; on Windows this thread
    // pairs its OleInitialize with the destructor's OleUninitialize.
    {
        rdp::OleThreadInitialization oleInitialization;
    }
    return 0;
}
