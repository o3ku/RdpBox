#include "MainWindow.h"
#include "mfcui/FlatMessageDialog.h"

#include "common/AppPaths.h"
#include "common/UpdateClient.h"
#include "mfcui/session/SessionManager.h"
#include "mfcui/MainWindowLayoutBehavior.h"
#include "common/ui/MainWindowUpdateBehavior.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <memory>
#include <thread>

namespace
{
struct UpdateCheckResult
{
    std::uint64_t generation = 0;
    bool success = false;
    std::wstring errorMessage;
    updater::ReleaseAsset release;
    bool hasUpdate = false;
};

struct UpdateDownloadResult
{
    std::uint64_t generation = 0;
    bool success = false;
    std::wstring errorMessage;
};

}

ui::UpdateUiState MainWindow::updateUiState() const
{
    switch (m_updateButtonState) {
    case UpdateButtonState::Available:
        return ui::UpdateUiState::Available;
    case UpdateButtonState::Downloading:
        return ui::UpdateUiState::Downloading;
    case UpdateButtonState::Downloaded:
        return ui::UpdateUiState::Downloaded;
    case UpdateButtonState::Hidden:
    default:
        return ui::UpdateUiState::Hidden;
    }
}

bool MainWindow::shouldShowUpdateButton() const
{
    return ui::shouldShowUpdateButton(updateUiState());
}

CRect MainWindow::updateButtonRect() const
{
    CRect clientRect;
    const_cast<MainWindow *>(this)->GetClientRect(&clientRect);
    const ui::LayoutRect rect = ui::mainWindowUpdateButtonRect(clientRect.right);
    return CRect(rect.left, rect.top, rect.right, rect.bottom);
}

int MainWindow::captionButtonReserveWidth() const
{
    return ui::mainWindowCaptionButtonReserveWidth(shouldShowUpdateButton());
}

void MainWindow::invalidateUpdateButton()
{
    if (GetSafeHwnd())
        InvalidateRect(updateButtonRect(), FALSE);
}

CString MainWindow::updateTooltipText() const
{
    return ui::updateTooltipText(updateUiState(),
                                 m_updateRelease.tagName,
                                 m_updateDownloadProgress).c_str();
}

CString MainWindow::updateButtonText() const
{
    return ui::updateButtonText(updateUiState(),
                                m_updateDownloadProgress).c_str();
}

void MainWindow::updateCaptionTooltip()
{
    if (!m_captionTooltip.GetSafeHwnd())
        return;

    m_captionTooltipText = updateTooltipText();
    m_captionTooltip.UpdateTipText(m_captionTooltipText, this);
}

std::wstring MainWindow::downloadedUpdatePath() const
{
    const std::wstring updateDir = AppPaths::updatesDirectoryPath();
    if (updateDir.empty())
        return {};
    return updateDir + L"\\" + ui::updateReleaseFileName(m_updateRelease.tagName);
}

bool MainWindow::launchDownloadedUpdate() const
{
    const std::wstring downloadedPath = downloadedUpdatePath();
    const std::wstring currentExePath = AppPaths::executablePath();
    if (downloadedPath.empty() || currentExePath.empty())
        return false;

    const std::vector<launch::RestorableSession> sessions = m_sessionManager
        ? m_sessionManager->restorableSessions()
        : std::vector<launch::RestorableSession>{};

    return updater::applyDownloadedUpdate(downloadedPath, currentExePath, sessions);
}

bool MainWindow::confirmLaunchDownloadedUpdate()
{
    const CString prompt = ui::downloadedUpdatePrompt(m_updateRelease.tagName).c_str();

    if (flatMessageBox(this,
                           prompt,
                           L"Update Downloaded",
                           MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND) != IDYES)
        return false;

    // Confirm closing with active sessions BEFORE spawning the apply
    // script: cancelling at the WM_CLOSE stage used to leave the script
    // waiting on this process, ready to replace the exe on a later,
    // unrelated exit (issue #34 item 9).
    if (!confirmCloseWithActiveSessions())
        return false;
    m_skipCloseConfirmationOnce = true;
    if (launchDownloadedUpdate()) {
        PostMessage(WM_CLOSE);
        return true;
    }
    m_skipCloseConfirmationOnce = false;

    flatMessageBox(this, L"Failed to launch downloaded update.", L"Update Launch Failed", MB_OK | MB_ICONERROR);
    return false;
}

void MainWindow::startBackgroundUpdateCheck()
{
    if (m_updateCheckInFlight || m_updateDownloadInFlight)
        return;

    m_updateCheckInFlight = true;
    const std::uint64_t generation = ++m_updateCheckGeneration;
    const HWND hwnd = GetSafeHwnd();
    if (m_updateCheckThread.joinable())
        m_updateCheckThread.join(); // previous check already completed
    m_updateCheckCancel = std::make_shared<updater::DownloadCancellation>();
    const std::shared_ptr<updater::DownloadCancellation> cancellation = m_updateCheckCancel;
    m_updateCheckThread = std::thread([hwnd, generation, cancellation]() {
        auto result = std::make_unique<UpdateCheckResult>();
        result->generation = generation;
        std::wstring error;
        updater::ReleaseAsset release;
        if (updater::fetchLatestRelease(L"o3ku", L"RdpBox", L"RdpBox.exe", release, error,
                                        cancellation.get())) {
            result->success = true;
            result->release = std::move(release);
            result->hasUpdate = updater::isNewerReleaseTag(RDPBOX_VERSION, result->release.tagName);
        } else {
            result->success = false;
            result->errorMessage = std::move(error);
        }

        // Ownership passes with the posted message; if the post fails (queue
        // full, window gone between IsWindow and the post) the unique_ptr
        // frees the result instead of leaking it.
        if (::IsWindow(hwnd)) {
            UpdateCheckResult *raw = result.get();
            if (::PostMessageW(hwnd, WM_APP_UPDATE_CHECK_COMPLETED, 0, reinterpret_cast<LPARAM>(raw)))
                result.release();
        }
    });
}

void MainWindow::startBackgroundUpdateDownload()
{
    if (m_updateDownloadInFlight || m_updateRelease.downloadUrl.empty())
        return;

    m_updateDownloadInFlight = true;
    m_updateButtonState = UpdateButtonState::Downloading;
    m_updateDownloadProgress = 0;
    updateCaptionTooltip();
    layoutChildren();
    invalidateCaptionButtons();
    const std::uint64_t generation = ++m_updateDownloadGeneration;
    const HWND hwnd = GetSafeHwnd();
    const updater::ReleaseAsset release = m_updateRelease;
    if (m_updateDownloadThread.joinable())
        m_updateDownloadThread.join(); // previous download already completed
    m_updateDownloadCancel = std::make_shared<updater::DownloadCancellation>();
    const std::shared_ptr<updater::DownloadCancellation> cancellation = m_updateDownloadCancel;
    m_updateDownloadThread = std::thread([hwnd, generation, release, cancellation]() {
        auto result = std::make_unique<UpdateDownloadResult>();
        result->generation = generation;
        std::wstring error;
        const std::wstring updateFileName = ui::updateReleaseFileName(release.tagName);
        const std::wstring targetPath = (AppPaths::updatesDirectoryPath().empty() || updateFileName.empty())
            ? std::wstring()
            : (AppPaths::updatesDirectoryPath() + L"\\" + updateFileName);
        auto progressCallback = [hwnd, generation](std::uint64_t bytesReceived, std::uint64_t totalBytes) {
            if (!::IsWindow(hwnd))
                return;

            const int progress = ui::updateDownloadProgressPercent(bytesReceived, totalBytes);
            ::PostMessageW(hwnd, WM_APP_UPDATE_DOWNLOAD_PROGRESS,
                           static_cast<WPARAM>(progress),
                           static_cast<LPARAM>(generation));
        };
        // Download + SHA-256 gate in one call: a corrupt mirror copy falls
        // through to the next source instead of failing the whole update.
        if (!targetPath.empty()
            && updater::downloadAndVerifyReleaseAsset(L"o3ku", L"RdpBox", release, targetPath,
                                                      error, progressCallback,
                                                      cancellation.get())) {
            result->success = true;
        } else {
            result->success = false;
            result->errorMessage = std::move(error);
        }

        // Same rule as the check result: leak nothing when the post fails.
        if (::IsWindow(hwnd)) {
            UpdateDownloadResult *raw = result.get();
            if (::PostMessageW(hwnd, WM_APP_UPDATE_DOWNLOAD_COMPLETED, 0, reinterpret_cast<LPARAM>(raw)))
                result.release();
        }
    });
}

LRESULT MainWindow::OnUpdateDownloadProgress(WPARAM wParam, LPARAM lParam)
{
    if (static_cast<std::uint64_t>(lParam) != m_updateDownloadGeneration)
        return 0;

    m_updateDownloadProgress = static_cast<int>(wParam);
    updateCaptionTooltip();
    invalidateUpdateButton();
    return 0;
}

LRESULT MainWindow::OnUpdateCheckCompleted(WPARAM, LPARAM lParam)
{
    std::unique_ptr<UpdateCheckResult> result(reinterpret_cast<UpdateCheckResult *>(lParam));
    m_updateCheckInFlight = false;
    if (!result || result->generation != m_updateCheckGeneration)
        return 0;

    // The Logo-menu command wants the outcome reported, not only the button.
    const bool manualCheck = m_manualUpdateCheckPending;
    m_manualUpdateCheckPending = false;

    if (!result->success) {
        if (manualCheck)
            flatMessageBox(this,
                               result->errorMessage.c_str(),
                               L"Update Check Failed",
                               MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
        return 0;
    }

    if (!result->hasUpdate) {
        m_updateButtonState = UpdateButtonState::Hidden;
        m_updateRelease = {};
        m_updateDownloadProgress = -1;
        updateCaptionTooltip();
        layoutChildren();
        invalidateCaptionButtons();
        if (manualCheck) {
            CString upToDate;
            upToDate.Format(L"You are running the latest version (%s).", RDPBOX_VERSION);
            flatMessageBox(this,
                               upToDate,
                               L"Up to Date",
                               MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND);
        }
        return 0;
    }

    m_updateRelease = result->release;
    const std::wstring path = downloadedUpdatePath();
    std::error_code existsEc;
    m_updateButtonState = (!path.empty() && std::filesystem::exists(path, existsEc))
        ? UpdateButtonState::Downloaded
        : UpdateButtonState::Available;
    m_updateDownloadProgress = (m_updateButtonState == UpdateButtonState::Downloaded) ? 100 : -1;
    updateCaptionTooltip();
    layoutChildren();
    invalidateCaptionButtons();
    if (manualCheck) {
        if (m_updateButtonState == UpdateButtonState::Downloaded) {
            confirmLaunchDownloadedUpdate();
        } else {
            CString available;
            available.Format(L"A new version (%s) is available. Download it now?",
                             m_updateRelease.tagName.c_str());
            if (flatMessageBox(this,
                                   available,
                                   L"Update Available",
                                   MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND) == IDYES)
                startBackgroundUpdateDownload();
        }
    }
    return 0;
}

LRESULT MainWindow::OnUpdateDownloadCompleted(WPARAM, LPARAM lParam)
{
    std::unique_ptr<UpdateDownloadResult> result(reinterpret_cast<UpdateDownloadResult *>(lParam));
    m_updateDownloadInFlight = false;
    if (!result || result->generation != m_updateDownloadGeneration)
        return 0;

    if (!result->success) {
        flatMessageBox(this, result->errorMessage.c_str(), L"Update Download Failed", MB_OK | MB_ICONERROR);
        m_updateButtonState = UpdateButtonState::Available;
        m_updateDownloadProgress = -1;
        updateCaptionTooltip();
        layoutChildren();
        invalidateCaptionButtons();
        return 0;
    }

    m_updateButtonState = UpdateButtonState::Downloaded;
    m_updateDownloadProgress = 100;
    updateCaptionTooltip();
    layoutChildren();
    invalidateCaptionButtons();

    confirmLaunchDownloadedUpdate();
    return 0;
}

