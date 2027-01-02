#include "common/SingleInstance.h"

#include <iterator>
#include <string>

namespace single_instance
{
namespace
{
const wchar_t *windowPropertyName()
{
    return L"RdpBox_FrontEnd_v1";
}

HANDLE windowPropertyValue(FrontEnd frontEnd)
{
    // "RDB1" plus the front end, so a stray property of the same name on an
    // unrelated window does not match.
    return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(0x52444231)
                                    + (frontEnd == FrontEnd::Qt ? 1 : 0));
}

struct FindContext
{
    FrontEnd frontEnd;
    HWND found = nullptr;
};

BOOL CALLBACK findWindowProc(HWND window, LPARAM param)
{
    auto *context = reinterpret_cast<FindContext *>(param);
    if (::GetAncestor(window, GA_ROOT) != window)
        return TRUE;
    if (::GetPropW(window, windowPropertyName()) != windowPropertyValue(context->frontEnd))
        return TRUE;
    wchar_t title[16] = {};
    if (::GetWindowTextW(window, title, static_cast<int>(std::size(title))) <= 0
        || std::wstring(title) != L"RdpBox")
        return TRUE;
    context->found = window;
    return FALSE;
}
}

void markMainWindow(HWND window, FrontEnd frontEnd)
{
    if (!window)
        return;
    ::SetPropW(window, windowPropertyName(), windowPropertyValue(frontEnd));
    ::ChangeWindowMessageFilterEx(window, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
}

HWND waitForExistingMainWindow(FrontEnd frontEnd, unsigned int timeoutMs)
{
    const unsigned int stepMs = 100;
    for (unsigned int waited = 0;; waited += stepMs) {
        FindContext context{frontEnd, nullptr};
        ::EnumWindows(&findWindowProc, reinterpret_cast<LPARAM>(&context));
        if (context.found || waited >= timeoutMs)
            return context.found;
        ::Sleep(stepMs);
    }
}

void bringToForeground(HWND window)
{
    if (!window || !::IsWindow(window))
        return;
    DWORD processId = 0;
    ::GetWindowThreadProcessId(window, &processId);
    if (processId != 0)
        ::AllowSetForegroundWindow(processId);
    if (::IsIconic(window))
        ::ShowWindow(window, SW_RESTORE);
    ::SetForegroundWindow(window);
}

bool forwardLaunchArguments(HWND window, const launch::LaunchArguments &arguments)
{
    if (!window || !::IsWindow(window))
        return false;
    const std::wstring payload = launch::buildForwardedLaunchPayload(arguments);
    COPYDATASTRUCT copyData = {};
    copyData.dwData = kCopyDataMagic;
    copyData.cbData = static_cast<DWORD>((payload.size() + 1) * sizeof(wchar_t));
    copyData.lpData = const_cast<wchar_t *>(payload.c_str());
    DWORD processId = 0;
    ::GetWindowThreadProcessId(window, &processId);
    if (processId != 0)
        ::AllowSetForegroundWindow(processId);
    DWORD_PTR result = 0;
    const LRESULT sent = ::SendMessageTimeoutW(window, WM_COPYDATA, 0,
                                               reinterpret_cast<LPARAM>(&copyData),
                                               SMTO_ABORTIFHUNG, 5000, &result);
    return sent != 0 && result != 0;
}

bool tryParseCopyData(const COPYDATASTRUCT *copyData, launch::LaunchArguments &arguments)
{
    if (!copyData || copyData->dwData != kCopyDataMagic || !copyData->lpData)
        return false;
    if (copyData->cbData == 0 || copyData->cbData % sizeof(wchar_t) != 0
        || copyData->cbData > (65536 + 1) * sizeof(wchar_t))
        return false;
    std::wstring payload(static_cast<const wchar_t *>(copyData->lpData),
                         copyData->cbData / sizeof(wchar_t));
    if (!payload.empty() && payload.back() == L'\0')
        payload.pop_back();
    return launch::tryParseForwardedLaunchPayload(payload, arguments);
}
}
