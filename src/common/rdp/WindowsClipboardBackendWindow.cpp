#include "WindowsClipboardBackendInternal.h"
#include "ClipboardImage.h"
#include "WindowsClipboardBehavior.h"
#include "OleThreadInitialization.h"

#include <atomic>

namespace
{
constexpr UINT WM_CLIPRDR_MESSAGE = WM_USER + 156;
constexpr WPARAM OLE_SETCLIPBOARD = 1;

void clearResponseData(ClipboardContext *clipboard)
{
    if (!clipboard || !clipboard->responseData)
        return;

    GlobalFree(clipboard->responseData);
    clipboard->responseData = nullptr;
}

bool shouldSyncClipboard(const ClipboardContext *clipboard)
{
    if (!clipboard)
        return false;
    // Our own placement of remote formats: do not echo it back.
    if (rdp::clipboard::shouldSuppressClipboardEchoSequence(
            clipboard->placedClipboardSequence.load(std::memory_order_acquire),
            GetClipboardSequenceNumber())) {
        return false;
    }
    return rdp::clipboard::shouldSyncClipboard(clipboard->sync,
                                               GetClipboardOwner() == clipboard->hwnd,
                                               OleIsCurrentClipboard(clipboard->dataObject) == S_OK);
}

LRESULT handleRenderFormat(ClipboardContext *clipboard, WPARAM format)
{
    if (!clipboard || clipboardSendDataRequest(clipboard, static_cast<UINT32>(format)) != CHANNEL_RC_OK)
        return 0;

    // Remote image data is size-capped and (for DIB) structurally validated
    // before local applications see it; the fingerprint is recorded so the
    // same picture is not echoed back to the remote side.
    const bool isDib = rdp::clipboard::isImageClipboardFormat(static_cast<std::uint32_t>(format));
    const bool isPng = static_cast<UINT32>(format) == clipboardPngFormatId();
    if ((isDib || isPng) && clipboard->responseData) {
        const SIZE_T size = GlobalSize(clipboard->responseData);
        const auto *memory = static_cast<const BYTE*>(GlobalLock(clipboard->responseData));
        const bool usable = memory
            && rdp::clipboard::fitsClipboardImageLimit(size)
            && (!isDib || rdp::clipboard::isValidDibImage(memory, size));
        if (usable) {
            const std::uint64_t fingerprint =
                rdp::clipboard::clipboardImageFingerprint(memory, size);
            if (isDib)
                clipboard->lastPlacedDibFingerprint.store(fingerprint, std::memory_order_release);
            else
                clipboard->lastPlacedPngFingerprint.store(fingerprint, std::memory_order_release);
        }
        if (memory)
            GlobalUnlock(clipboard->responseData);
        if (!usable) {
            clearResponseData(clipboard);
            return 0;
        }
    }

    if (SetClipboardData(static_cast<UINT>(format), clipboard->responseData)) {
        clipboard->responseData = nullptr;
        clipboard->placedClipboardSequence.store(GetClipboardSequenceNumber(),
                                                 std::memory_order_release);
    } else if (clipboard->responseData) {
        clearResponseData(clipboard);
    }
    return 0;
}

LRESULT CALLBACK clipboardWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto *clipboard = reinterpret_cast<ClipboardContext*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));

    switch (message) {
    case WM_CREATE: {
        auto *create = reinterpret_cast<CREATESTRUCT*>(lParam);
        clipboard = static_cast<ClipboardContext*>(create->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(clipboard));
        clipboard->hwnd = hwnd;
        if (!clipboard->legacyApi)
            clipboard->addClipboardFormatListener(hwnd);
        else
            clipboard->nextViewer = SetClipboardViewer(hwnd);
        return 0;
    }
    case WM_CLOSE:
        if (clipboard && !clipboard->legacyApi)
            clipboard->removeClipboardFormatListener(hwnd);
        return 0;
    case WM_DESTROY:
        if (clipboard && clipboard->legacyApi)
            ChangeClipboardChain(hwnd, clipboard->nextViewer);
        return 0;
    case WM_CLIPBOARDUPDATE:
        if (shouldSyncClipboard(clipboard)) {
            clearResponseData(clipboard);
            clipboardSendFormatList(clipboard);
        }
        return 0;
    case WM_RENDERALLFORMATS:
        if (clipboard && clipboardTryOpenClipboard(clipboard->hwnd)) {
            EmptyClipboard();
            CloseClipboard();
        }
        return 0;
    case WM_RENDERFORMAT:
        return handleRenderFormat(clipboard, wParam);
    case WM_DRAWCLIPBOARD:
        if (clipboard && clipboard->legacyApi) {
            if (shouldSyncClipboard(clipboard))
                clipboardSendFormatList(clipboard);
            SendMessage(clipboard->nextViewer, message, wParam, lParam);
        }
        return 0;
    case WM_CHANGECBCHAIN:
        if (clipboard && clipboard->legacyApi) {
            if (reinterpret_cast<HWND>(wParam) == clipboard->nextViewer)
                clipboard->nextViewer = reinterpret_cast<HWND>(lParam);
            else if (clipboard->nextViewer)
                SendMessage(clipboard->nextViewer, message, wParam, lParam);
        }
        return 0;
    case WM_CLIPRDR_MESSAGE:
        if (clipboard && wParam == OLE_SETCLIPBOARD) {
            destroyFileDataObject(clipboard->dataObject);
            clipboard->dataObject = nullptr;
            if (createFileDataObject(clipboard, &clipboard->dataObject)
                && OleSetClipboard(clipboard->dataObject) == S_OK) {
                clipboard->placedClipboardSequence.store(GetClipboardSequenceNumber(),
                                                         std::memory_order_release);
            }
        }
        return 0;
    default:
        return DefWindowProc(hwnd, message, wParam, lParam);
    }
}

int createClipboardWindow(ClipboardContext *clipboard)
{
    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(WNDCLASSEXW);
    windowClass.style = CS_OWNDC;
    windowClass.lpfnWndProc = clipboardWindowProc;
    windowClass.hInstance = GetModuleHandle(nullptr);
    windowClass.lpszClassName = L"RdpBoxClipboardHiddenWindow";
    RegisterClassExW(&windowClass);

    clipboard->hwnd = CreateWindowExW(WS_EX_LEFT, windowClass.lpszClassName, L"rdpclip", 0, 0, 0, 0, 0,
                                      HWND_MESSAGE, nullptr, GetModuleHandle(nullptr), clipboard);
    return clipboard->hwnd ? 0 : -1;
}

}

DWORD WINAPI clipboardThreadProc(LPVOID argument)
{
    auto *clipboard = static_cast<ClipboardContext*>(argument);
    // Balanced only when OleInitialize actually took a reference (S_OK /
    // S_FALSE); the old unconditional OleUninitialize tore down an apartment
    // this thread may not have owned.
    rdp::OleThreadInitialization oleInitialization;

    if (createClipboardWindow(clipboard) != 0) {
        if (clipboard && clipboard->readyEvent)
            SetEvent(clipboard->readyEvent);
        return 0;
    }

    clipboard->windowReady.store(true, std::memory_order_release);
    if (clipboard->readyEvent)
        SetEvent(clipboard->readyEvent);

    MSG message = {};
    while (GetMessage(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    return 0;
}
