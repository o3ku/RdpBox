#pragma once

#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#include <ole2.h>
#endif

namespace rdp
{
// What an OleInitialize result on the FreeRDP worker thread obliges us to do.
//
// The cliprdr callbacks run on that thread and call OleGetClipboard, which
// needs OLE initialized on the calling thread; neither libfreerdp nor the
// cliprdr channel initializes COM for the embedding application (the
// CoInitializeEx in FreeRDP's own Windows client is main-thread, progress-bar
// only). S_OK and S_FALSE are both successful initializations and each must
// be balanced by one OleUninitialize. RPC_E_CHANGED_MODE means the thread
// already belongs to another apartment (someone initialized it as MTA): our
// call took no reference, so uninitializing would tear down their apartment -
// proceed without OLE and let the clipboard file paths fail as they did
// before. Any other failure likewise took no reference.
struct OleInitOutcome
{
    bool uninitialize = false;
};

constexpr OleInitOutcome oleInitOutcome(std::int32_t hresult)
{
    constexpr std::int32_t kSOk = 0;
    constexpr std::int32_t kSFalse = 1;
    return OleInitOutcome{hresult == kSOk || hresult == kSFalse};
}

static_assert(oleInitOutcome(0).uninitialize);
static_assert(oleInitOutcome(1).uninitialize);
// RPC_E_CHANGED_MODE (0x80010106) and generic failures: no reference taken.
static_assert(!oleInitOutcome(static_cast<std::int32_t>(0x80010106u)).uninitialize);
static_assert(!oleInitOutcome(static_cast<std::int32_t>(0x8007000Eu)).uninitialize);

// RAII OLE initialization for one thread. Declare it before anything whose
// teardown may still touch OLE/COM on this thread, so it uninitializes last.
class OleThreadInitialization
{
public:
    OleThreadInitialization()
    {
#ifdef _WIN32
        m_outcome = oleInitOutcome(static_cast<std::int32_t>(OleInitialize(nullptr)));
#endif
    }

    ~OleThreadInitialization()
    {
#ifdef _WIN32
        if (m_outcome.uninitialize)
            OleUninitialize();
#endif
    }

    OleThreadInitialization(const OleThreadInitialization &) = delete;
    OleThreadInitialization &operator=(const OleThreadInitialization &) = delete;

private:
    OleInitOutcome m_outcome;
};
}
