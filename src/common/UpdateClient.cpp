#include "common/UpdateClient.h"

#include "common/AppPaths.h"
#include "common/ConnectionLaunchArgs.h"
#include "common/Win32String.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <bcrypt.h>
#endif

#ifdef _WIN32
#include <winhttp.h>
#endif

#ifdef _WIN32
#pragma comment(lib, "winhttp.lib")
#endif

// Portable version-tag parsing (shared by every platform).
namespace
{
std::wstring stripVersionPrefix(const std::wstring &tag)
{
    if (!tag.empty() && (tag.front() == L'v' || tag.front() == L'V'))
        return tag.substr(1);
    return tag;
}

int wideToInt(const std::wstring &digits)
{
    int value = 0;
    for (wchar_t ch : digits)
        value = value * 10 + (ch - L'0');
    return value;
}

std::vector<int> parseVersionComponents(const std::wstring &tag)
{
    std::vector<int> components;
    std::wstring current;
    for (wchar_t ch : stripVersionPrefix(tag)) {
        if (ch >= L'0' && ch <= L'9') {
            current.push_back(ch);
            continue;
        }
        if (ch == L'.') {
            if (!current.empty()) {
                components.push_back(wideToInt(current));
                current.clear();
            }
            continue;
        }
        break;
    }

    if (!current.empty())
        components.push_back(wideToInt(current));
    return components;
}
}  // anonymous namespace


namespace updater::detail
{
std::wstring versionedReleaseAssetName(const std::wstring &assetName,
                                       const std::wstring &tagName)
{
    if (assetName.empty() || tagName.empty())
        return assetName;
    // Release assets are named with the full tag ("RdpBox-v2.6.9.exe");
    // normalize a bare version so the constructed name still matches.
    const std::wstring tag = (tagName.front() == L'v' || tagName.front() == L'V')
        ? tagName
        : L"v" + tagName;
    const std::size_t dot = assetName.rfind(L'.');
    if (dot == std::wstring::npos || dot == 0)
        return assetName + L"-" + tag;
    return assetName.substr(0, dot) + L"-" + tag + assetName.substr(dot);
}

std::vector<std::wstring> releaseAssetNameCandidates(const std::wstring &assetName,
                                                     const std::wstring &tagName)
{
    std::vector<std::wstring> candidates;
    const std::wstring versioned = versionedReleaseAssetName(assetName, tagName);
    if (versioned != assetName)
        candidates.push_back(versioned);
    candidates.push_back(assetName);
    return candidates;
}

std::string expectedSha256FromSums(const std::string &sumsText, const std::string &assetName)
{
    // Line format: "<hex>  <name>" (sha256sum output, optional '*' marker,
    // possibly CRLF endings from PowerShell-generated sums files).
    std::istringstream stream(sumsText);
    std::string line;
    while (std::getline(stream, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'
                                 || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        const auto sep = line.find_first_of(" \t*");
        if (sep == std::string::npos)
            continue;
        const auto nameStart = line.find_first_not_of(" \t*", sep);
        if (nameStart == std::string::npos)
            continue;
        if (line.substr(nameStart) == assetName)
            return line.substr(0, sep);
    }
    return {};
}

std::wstring sha256MismatchMessage(const std::wstring &sourceLabel,
                                   std::uint64_t byteCount,
                                   const std::string &expectedHex,
                                   const std::string &actualHex)
{
    const auto prefix = [](const std::string &hex) {
        return std::wstring(hex.begin(), hex.begin() + std::min<std::size_t>(hex.size(), 12));
    };
    return L"SHA-256 mismatch from " + sourceLabel + L" (" + std::to_wstring(byteCount)
        + L" bytes, expected " + prefix(expectedHex) + L"..., got " + prefix(actualHex) + L"...).";
}

bool sha256SidecarMatches(const std::string &sidecarText, const std::string &actualHex)
{
    const auto isHex = [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')
            || (ch >= 'A' && ch <= 'F');
    };
    if (actualHex.size() != 64)
        return false;
    const std::size_t begin = sidecarText.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return false;
    const std::size_t end = sidecarText.find_first_of(" \t\r\n", begin);
    const std::string expected = sidecarText.substr(
        begin, end == std::string::npos ? std::string::npos : end - begin);
    if (expected.size() != 64)
        return false;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (!isHex(expected[i]) || !isHex(actualHex[i]))
            return false;
        const auto lower = [](char ch) {
            return ch >= 'A' && ch <= 'F' ? static_cast<char>(ch - 'A' + 'a') : ch;
        };
        if (lower(expected[i]) != lower(actualHex[i]))
            return false;
    }
    return true;
}
}  // namespace updater::detail

#ifdef _WIN32
namespace winhttp_detail
{
struct WinHttpHandleCloser
{
    void operator()(void *handle) const
    {
        if (handle)
            ::WinHttpCloseHandle(static_cast<HINTERNET>(handle));
    }
};

using UniqueWinHttpHandle = std::unique_ptr<void, WinHttpHandleCloser>;

// Owns a request handle through the cancellation slot: the closed.exchange()
// makes the close exactly-once between this destructor and a cancel() from
// another thread, so a handle is never closed twice (or reused-then-closed).
class CancelableRequestHandle
{
public:
    explicit CancelableRequestHandle(HINTERNET handle)
        : m_slot(std::make_shared<updater::DownloadCancellation::RequestSlot>())
    {
        m_slot->handle = handle;
    }

    ~CancelableRequestHandle() { close(); }

    CancelableRequestHandle(const CancelableRequestHandle &) = delete;
    CancelableRequestHandle &operator=(const CancelableRequestHandle &) = delete;

    void close()
    {
        if (m_slot && !m_slot->closed.exchange(true))
            ::WinHttpCloseHandle(static_cast<HINTERNET>(m_slot->handle));
    }

    HINTERNET get() const { return m_slot ? static_cast<HINTERNET>(m_slot->handle) : nullptr; }

    const std::shared_ptr<updater::DownloadCancellation::RequestSlot> &slot() const { return m_slot; }

private:
    std::shared_ptr<updater::DownloadCancellation::RequestSlot> m_slot;
};
// winhttp.dll messages resolve the 12000-range codes (12002 timeout,
// 12029 cannot-connect); the bare number stays in the message either way.
void setWinHttpError(std::wstring &errorMessage, const wchar_t *text)
{
    const DWORD error = ::GetLastError();
    wchar_t reason[256] = {};
    const HMODULE module = ::GetModuleHandleW(L"winhttp.dll");
    if (module)
        ::FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
                         module, error, 0, reason, static_cast<DWORD>(std::size(reason)), nullptr);
    std::wstring message = std::wstring(text) + L" (error " + std::to_wstring(error) + L")";
    while (*reason && (reason[wcslen(reason) - 1] == L'\r' || reason[wcslen(reason) - 1] == L'\n'
                       || reason[wcslen(reason) - 1] == L' '))
        reason[wcslen(reason) - 1] = L'\0';
    if (*reason)
        message += std::wstring(L": ") + reason;
    errorMessage = std::move(message);
}

struct ParsedUrl
{
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool secure = true;
};

bool parseUrl(const std::wstring &url, ParsedUrl &parsed)
{
    URL_COMPONENTS components = {};
    components.dwStructSize = sizeof(components);
    components.dwSchemeLength = static_cast<DWORD>(-1);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!::WinHttpCrackUrl(url.c_str(), 0, 0, &components))
        return false;

    parsed.host.assign(components.lpszHostName, components.dwHostNameLength);
    parsed.path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0)
        parsed.path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    parsed.port = components.nPort;
    parsed.secure = components.nScheme == INTERNET_SCHEME_HTTPS;
    return !parsed.host.empty() && !parsed.path.empty();
}

bool readResponseBody(HINTERNET request,
                      std::vector<std::uint8_t> &bytes,
                      std::wstring &errorMessage,
                      const updater::DownloadProgressCallback &progressCallback,
                      updater::DownloadCancellation *cancellation = nullptr);
struct DownloadCandidate
{
    std::wstring url;
    unsigned long accessType;
    bool mirror;
    std::wstring label;
};
// Ordered download sources for a URL: CN mirrors first (release assets
// only), then GitHub through the system proxy, then GitHub direct.
std::vector<DownloadCandidate> downloadCandidatesForUrl(const std::wstring &url, bool includeMirrors);
bool sendHttpRequest(const std::wstring &url,
                     const wchar_t *acceptTypes[],
                     std::vector<std::uint8_t> &responseBytes,
                     std::wstring &errorMessage,
                     const updater::DownloadProgressCallback &progressCallback = {},
                     updater::DownloadCancellation *cancellation = nullptr,
                     bool includeMirrors = true);
bool sendHttpRequestOnce(const std::wstring &url,
                     unsigned long accessType,
                     bool mirror,
                     const wchar_t *acceptTypes[],
                     std::vector<std::uint8_t> &responseBytes,
                     std::wstring &errorMessage,
                     const updater::DownloadProgressCallback &progressCallback = {},
                     updater::DownloadCancellation *cancellation = nullptr);
bool winhttp_detail::readResponseBody(HINTERNET request,
                      std::vector<std::uint8_t> &bytes,
                      std::wstring &errorMessage,
                      const updater::DownloadProgressCallback &progressCallback,
                      updater::DownloadCancellation *cancellation)
{
    bytes.clear();
    std::uint64_t totalBytes = 0;
    DWORD totalBytesSize = sizeof(totalBytes);
    if (!::WinHttpQueryHeaders(request,
                               WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX,
                               &totalBytes,
                               &totalBytesSize,
                               WINHTTP_NO_HEADER_INDEX)) {
        totalBytes = 0;
    }

    std::uint64_t receivedBytes = 0;
    if (progressCallback)
        progressCallback(receivedBytes, totalBytes);

    for (;;) {
        if (cancellation && cancellation->cancelled()) {
            errorMessage = L"Update request was cancelled.";
            return false;
        }

        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(request, &available)) {
            setWinHttpError(errorMessage, L"Failed to query update response size.");
            return false;
        }
        if (available == 0) {
            // A mirror (or a reset connection) can close the body early with a
            // 200 still on the wire; a short read is a failed candidate, not a
            // truncated update that only the SHA-256 gate rejects later.
            if (totalBytes > 0 && receivedBytes != totalBytes) {
                errorMessage = L"Update response was truncated.";
                return false;
            }
            return true;
        }

        const std::size_t start = bytes.size();
        bytes.resize(start + available);
        DWORD read = 0;
        if (!::WinHttpReadData(request, bytes.data() + start, available, &read)) {
            setWinHttpError(errorMessage, L"Failed to read update response.");
            return false;
        }
        bytes.resize(start + read);
        receivedBytes += read;
        if (progressCallback)
            progressCallback(receivedBytes, totalBytes);
        if (read == 0) {
            if (totalBytes > 0 && receivedBytes != totalBytes) {
                errorMessage = L"Update response was truncated.";
                return false;
            }
            return true;
        }
    }
}


std::vector<winhttp_detail::DownloadCandidate> winhttp_detail::downloadCandidatesForUrl(
    const std::wstring &url, bool includeMirrors)
{
    // CN networks reset GitHub connections at random, and a broken system
    // proxy must not take the mirrors down with it: every candidate is a URL
    // plus the WinHTTP access type it is tried with, in order. Mirrors sit in
    // CN and go direct; GitHub itself is asked through the system proxy first
    // (WinHTTP decides per URL via PAC/WPAD, no proxy configured = direct) and
    // then direct. api.github.com cannot be mirrored, so it only gets the two
    // GitHub attempts.
    std::vector<DownloadCandidate> candidates;
    const bool isGithubRelease = url.rfind(L"https://github.com/", 0) == 0;
    if (includeMirrors && isGithubRelease) {
        // ghfast.top / gh-proxy.com: one gh-proxy service, two domains; hedges
        // domain-level DNS/CDN failure. ghproxy.net/cc/gh.llkk.cc died 2026-10.
        candidates.push_back({L"https://ghfast.top/" + url, WINHTTP_ACCESS_TYPE_NO_PROXY, true, L"ghfast.top"});
        candidates.push_back({L"https://gh-proxy.com/" + url, WINHTTP_ACCESS_TYPE_NO_PROXY, true, L"gh-proxy.com"});
    }
    candidates.push_back({url, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, false, L"GitHub (system proxy)"});
    candidates.push_back({url, WINHTTP_ACCESS_TYPE_NO_PROXY, false, L"GitHub (direct)"});
    return candidates;
}

bool winhttp_detail::sendHttpRequest(const std::wstring &url,
                     const wchar_t *acceptTypes[],
                     std::vector<std::uint8_t> &responseBytes,
                     std::wstring &errorMessage,
                     const updater::DownloadProgressCallback &progressCallback,
                     updater::DownloadCancellation *cancellation,
                     bool includeMirrors)
{
    const std::vector<DownloadCandidate> candidates = downloadCandidatesForUrl(url, includeMirrors);
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (cancellation && cancellation->cancelled()) {
            errorMessage = L"Update request was cancelled.";
            return false;
        }
        if (sendHttpRequestOnce(candidates[i].url, candidates[i].accessType, candidates[i].mirror,
                                acceptTypes, responseBytes, errorMessage, progressCallback, cancellation))
            return true;
        if (i + 1 < candidates.size())
            ::Sleep(1000);
    }
    return false;
}
bool winhttp_detail::sendHttpRequestOnce(const std::wstring &url,
                     unsigned long accessType,
                     bool mirror,
                     const wchar_t *acceptTypes[],
                     std::vector<std::uint8_t> &responseBytes,
                     std::wstring &errorMessage,
                     const updater::DownloadProgressCallback &progressCallback,
                     updater::DownloadCancellation *cancellation)
{
    ParsedUrl parsed;
    if (!parseUrl(url, parsed)) {
        errorMessage = L"Invalid update URL.";
        return false;
    }

    UniqueWinHttpHandle session(::WinHttpOpen(L"RdpBox/1.0",
                                              accessType,
                                              WINHTTP_NO_PROXY_NAME,
                                              WINHTTP_NO_PROXY_BYPASS,
                                              0));
    if (!session) {
        setWinHttpError(errorMessage, L"Failed to open HTTP session.");
        return false;
    }

    // Resolve/connect/send/receive timeouts (ms): bounds stalled update
    // sockets so a dead server cannot pin the download thread forever.
    // A slow-drip source under 30s/recv still passes every timeout, which is
    // what the cancellation handle closes: it unblocks even a live drip.
    // Mirrors get short timeouts: a dead one must not hold the fallback for a
    // full GitHub timeout cycle before the next candidate is tried.
    if (mirror)
        ::WinHttpSetTimeouts(static_cast<HINTERNET>(session.get()), 5'000, 5'000, 10'000, 10'000);
    else
        ::WinHttpSetTimeouts(static_cast<HINTERNET>(session.get()), 10'000, 10'000, 30'000, 30'000);

    UniqueWinHttpHandle connection(::WinHttpConnect(static_cast<HINTERNET>(session.get()),
                                                    parsed.host.c_str(),
                                                    parsed.port,
                                                    0));
    if (!connection) {
        setWinHttpError(errorMessage, L"Failed to connect to update server.");
        return false;
    }

    const DWORD flags = parsed.secure ? WINHTTP_FLAG_SECURE : 0;
    CancelableRequestHandle request(::WinHttpOpenRequest(static_cast<HINTERNET>(connection.get()),
                                                         L"GET",
                                                         parsed.path.c_str(),
                                                         nullptr,
                                                         WINHTTP_NO_REFERER,
                                                         acceptTypes,
                                                         flags));
    if (!request.get()) {
        setWinHttpError(errorMessage, L"Failed to create update request.");
        return false;
    }

    // Registered so a cancel() from another thread closes the handle under a
    // blocking call: the request then fails and this thread unwinds instead of
    // pinning whoever joins it past every per-operation timeout.
    if (cancellation) {
        if (cancellation->cancelled()) {
            errorMessage = L"Update request was cancelled.";
            return false;
        }
        cancellation->adoptRequestSlot(request.slot());
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    ::WinHttpSetOption(static_cast<HINTERNET>(request.get()),
                       WINHTTP_OPTION_REDIRECT_POLICY,
                       &redirectPolicy,
                       sizeof(redirectPolicy));

    // no-cache: an update check/download must never be answered from a
    // proxy or mirror cache holding the previous release (the unversioned
    // asset name made that possible; versioned names plus revalidation
    // close both halves of the hole).
    const std::wstring headers =
        L"User-Agent: RdpBox\r\n"
        L"Accept: application/vnd.github+json\r\n"
        L"X-GitHub-Api-Version: 2022-11-28\r\n"
        L"Cache-Control: no-cache\r\n"
        L"Pragma: no-cache\r\n";
    if (!::WinHttpSendRequest(static_cast<HINTERNET>(request.get()),
                              headers.c_str(),
                              static_cast<DWORD>(headers.size()),
                              WINHTTP_NO_REQUEST_DATA,
                              0,
                              0,
                              0)) {
        setWinHttpError(errorMessage, L"Failed to send update request.");
        return false;
    }

    if (!::WinHttpReceiveResponse(static_cast<HINTERNET>(request.get()), nullptr)) {
        setWinHttpError(errorMessage, L"Failed to receive update response.");
        return false;
    }

    DWORD statusCode = 0;
    DWORD size = sizeof(statusCode);
    if (!::WinHttpQueryHeaders(static_cast<HINTERNET>(request.get()),
                               WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX,
                               &statusCode,
                               &size,
                               WINHTTP_NO_HEADER_INDEX)) {
        setWinHttpError(errorMessage, L"Failed to read update status code.");
        return false;
    }

    if (statusCode < 200 || statusCode >= 300) {
        wchar_t buffer[64] = {};
        std::swprintf(buffer, std::size(buffer), L"Update request failed (%lu).", statusCode);
        errorMessage = buffer;
        return false;
    }
    // A mirror that answers 200 with an HTML error/limit page (instead of the
    // file) must count as a failed candidate so the direct GitHub fallback runs;
    // only mirrors get this check, the API answers JSON.
    wchar_t contentType[128] = {};
    DWORD contentTypeBytes = sizeof(contentType);
    if (mirror
        && ::WinHttpQueryHeaders(static_cast<HINTERNET>(request.get()), WINHTTP_QUERY_CONTENT_TYPE,
                                 WINHTTP_HEADER_NAME_BY_INDEX, contentType, &contentTypeBytes,
                                 WINHTTP_NO_HEADER_INDEX)
        && wcsncmp(contentType, L"text/html", 9) == 0) {
        errorMessage = L"Update mirror returned a web page instead of the file.";
        return false;
    }

    return winhttp_detail::readResponseBody(static_cast<HINTERNET>(request.get()), responseBytes, errorMessage, progressCallback, cancellation);
}
}  // namespace winhttp_detail
#endif  // _WIN32

namespace updater
{
#ifdef _WIN32
void DownloadCancellation::cancel()
{
    m_cancelled.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto &slot : m_slots) {
        if (!slot->closed.exchange(true))
            ::WinHttpCloseHandle(static_cast<HINTERNET>(slot->handle));
    }
}

void DownloadCancellation::adoptRequestSlot(const std::shared_ptr<RequestSlot> &slot)
{
    if (!slot)
        return;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_slots.push_back(slot);
}
#else
void DownloadCancellation::cancel()
{
    m_cancelled.store(true, std::memory_order_release);
}

void DownloadCancellation::adoptRequestSlot(const std::shared_ptr<RequestSlot> &)
{
}
#endif

#ifdef _WIN32
namespace
{
// Streaming SHA-256 of a file on disk (the apply-time re-hash); the
// download path hashes the in-memory bytes instead.
bool sha256FileHex(const std::wstring &path, std::string &hexOut)
{
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input)
        return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    std::vector<char> buffer(64 * 1024);
    while (ok && input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize read = input.gcount();
        if (read > 0) {
            ok = BCRYPT_SUCCESS(BCryptHashData(hash,
                                               reinterpret_cast<PUCHAR>(buffer.data()),
                                               static_cast<ULONG>(read), 0));
        }
    }
    ok = ok && input.eof();
    std::uint8_t digest[32] = {};
    if (ok)
        ok = BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash)
        BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok)
        return false;
    static const char *const kHex = "0123456789abcdef";
    hexOut.clear();
    for (const std::uint8_t byte : digest) {
        hexOut.push_back(kHex[byte >> 4]);
        hexOut.push_back(kHex[byte & 0x0f]);
    }
    return true;
}

// Re-hash gate: when the download left a .sha256 sidecar, the file about to
// be executed must still match it. No sidecar (downloaded by an older
// version) keeps the previous behaviour instead of blocking the update.
bool downloadedUpdateMatchesSidecar(const std::wstring &downloadedPath)
{
    const std::wstring sidecarPath = downloadedPath + L".sha256";
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(sidecarPath), ec))
        return true;
    std::string actualHex;
    if (!sha256FileHex(downloadedPath, actualHex))
        return false;
    return detail::sha256SidecarMatches(AppPaths::readFileContent(sidecarPath), actualHex);
}
}

bool applyDownloadedUpdate(const std::wstring &downloadedPath,
                           const std::wstring &currentExePath,
                           const std::vector<launch::RestorableSession> &sessions)
{
    const std::wstring updatesDir = AppPaths::updatesDirectoryPath();
    if (downloadedPath.empty() || currentExePath.empty() || updatesDir.empty())
        return false;
    if (!downloadedUpdateMatchesSidecar(downloadedPath))
        return false;

    const std::wstring params =
        launch::buildUpdateLaunchParams(sessions, AppPaths::isPortableMode());

    const std::wstring backupExePath = currentExePath + L".bak";
    const std::wstring scriptPath = updatesDir + L"\\apply-update-"
        + std::to_wstring(::GetCurrentProcessId()) + L".ps1";
    const std::wstring logPath = updatesDir + L"\\update-apply.log";
    const std::wstring script = launch::buildUpdateApplyScript(downloadedPath,
                                                               currentExePath,
                                                               backupExePath,
                                                               params,
                                                               scriptPath,
                                                               logPath);
    if (script.empty())
        return false;
    if (!AppPaths::writeFileContent(scriptPath, launch::updateScriptUtf8(script)))
        return false;

    std::wstring commandLine = launch::buildPowerShellScriptCommandLine(scriptPath);
    STARTUPINFOW startupInfo = {};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo = {};
    BOOL created = ::CreateProcessW(nullptr,
                                    commandLine.data(),
                                    nullptr,
                                    nullptr,
                                    FALSE,
                                    CREATE_NO_WINDOW,
                                    nullptr,
                                    nullptr,
                                    &startupInfo,
                                    &processInfo);
    if (!created)
        return false;

    ::CloseHandle(processInfo.hThread);
    ::CloseHandle(processInfo.hProcess);
    return true;
}
#else
bool applyDownloadedUpdate(const std::wstring &,
                           const std::wstring &,
                           const std::vector<launch::RestorableSession> &)
{
    return false;  // the update flow is a Windows-only harness for now
}
#endif
}

namespace updater
{
bool isNewerReleaseTag(const std::wstring &currentTag, const std::wstring &candidateTag)
{
    const std::vector<int> current = parseVersionComponents(currentTag);
    const std::vector<int> candidate = parseVersionComponents(candidateTag);
    const std::size_t count = std::max(current.size(), candidate.size());
    for (std::size_t i = 0; i < count; ++i) {
        const int currentValue = i < current.size() ? current[i] : 0;
        const int candidateValue = i < candidate.size() ? candidate[i] : 0;
        if (candidateValue != currentValue)
            return candidateValue > currentValue;
    }
    return false;
}


#ifdef _WIN32
bool fetchLatestRelease(const std::wstring &owner,
                        const std::wstring &repository,
                        const std::wstring &assetName,
                        ReleaseAsset &asset,
                        std::wstring &errorMessage,
                        DownloadCancellation *cancellation)
{
    const std::wstring url =
        L"https://api.github.com/repos/" + owner + L"/" + repository + L"/releases/latest";
    const wchar_t *acceptTypes[] = { L"*/*", nullptr };
    std::vector<std::uint8_t> responseBytes;
    if (!winhttp_detail::sendHttpRequest(url, acceptTypes, responseBytes, errorMessage, {}, cancellation))
        return false;

    nlohmann::json root = nlohmann::json::parse(responseBytes.begin(), responseBytes.end(), nullptr, false);
    if (!root.is_object()) {
        errorMessage = L"Failed to parse release metadata.";
        return false;
    }

    const std::string tagName = root.value("tag_name", "");
    if (tagName.empty()) {
        errorMessage = L"Latest release tag is missing.";
        return false;
    }

    const auto assetsIt = root.find("assets");
    if (assetsIt == root.end() || !assetsIt->is_array()) {
        errorMessage = L"Latest release does not contain assets.";
        return false;
    }

    // Prefer the versioned asset ("RdpBox-v2.6.9.exe") over the stable
    // unversioned name: a cache keyed by file name served the previous
    // release's exe under the new tag, and every source then failed the
    // SHA-256 gate. The versioned name is unique per release, so no cache
    // can hold stale bytes for it. Unversioned stays as a fallback for
    // releases that predate the versioned copies.
    const std::vector<std::wstring> candidates =
        detail::releaseAssetNameCandidates(assetName, wideFromUtf8(tagName));
    for (const std::wstring &candidate : candidates) {
        for (const auto &item : *assetsIt) {
            if (!item.is_object())
                continue;

            const std::string currentAssetName = item.value("name", "");
            if (wideFromUtf8(currentAssetName) != candidate)
                continue;

            const std::string browserDownloadUrl = item.value("browser_download_url", "");
            if (browserDownloadUrl.empty())
                continue;

            asset.tagName = wideFromUtf8(tagName);
            asset.assetName = wideFromUtf8(currentAssetName);
            asset.downloadUrl = wideFromUtf8(browserDownloadUrl);
            return true;
        }
    }

    errorMessage = L"Expected release asset was not found.";
    return false;
}

namespace
{
std::string toLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool sha256BytesHex(const std::vector<std::uint8_t> &bytes, std::string &hexOut, std::wstring &errorMessage)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
        errorMessage = L"Failed to open SHA-256 provider.";
        return false;
    }
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0))) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
        errorMessage = L"Failed to create SHA-256 hash.";
        return false;
    }
    bool ok = bytes.empty()
        || BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()),
                                         static_cast<ULONG>(bytes.size()), 0));
    if (!ok)
        errorMessage = L"Failed to hash downloaded update.";
    std::uint8_t digest[32] = {};
    if (ok && !BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0))) {
        errorMessage = L"Failed to finish SHA-256 hash.";
        ok = false;
    }
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok)
        return false;

    static const char *const kHex = "0123456789abcdef";
    hexOut.clear();
    hexOut.reserve(sizeof(digest) * 2);
    for (const std::uint8_t byte : digest) {
        hexOut.push_back(kHex[byte >> 4]);
        hexOut.push_back(kHex[byte & 0x0f]);
    }
    return true;
}

bool findReleaseAssetDownloadUrl(const std::wstring &owner,
                                 const std::wstring &repository,
                                 const std::wstring &tagName,
                                 const std::wstring &assetName,
                                 std::wstring &downloadUrl,
                                 std::wstring &errorMessage,
                                 updater::DownloadCancellation *cancellation)
{
    // Pin to the release the asset came from, not "latest": a release
    // published (or a cache expiring) between the update check and the
    // download would otherwise pair the asset with another release's sums.
    const std::wstring url =
        L"https://api.github.com/repos/" + owner + L"/" + repository
        + (tagName.empty() ? std::wstring(L"/releases/latest")
                           : L"/releases/tags/" + tagName);
    const wchar_t *acceptTypes[] = { L"*/*", nullptr };
    std::vector<std::uint8_t> responseBytes;
    if (!winhttp_detail::sendHttpRequest(url, acceptTypes, responseBytes, errorMessage, {}, cancellation))
        return false;

    nlohmann::json root = nlohmann::json::parse(responseBytes.begin(), responseBytes.end(), nullptr, false);
    if (!root.is_object()) {
        errorMessage = L"Failed to parse release metadata.";
        return false;
    }
    const auto assets = root.find("assets");
    if (assets == root.end() || !assets->is_array()) {
        errorMessage = L"Latest release does not contain assets.";
        return false;
    }
    for (const auto &item : *assets) {
        if (!item.is_object())
            continue;
        if (wideFromUtf8(item.value("name", "")) != assetName)
            continue;
        downloadUrl = wideFromUtf8(item.value("browser_download_url", ""));
        return !downloadUrl.empty();
    }
    errorMessage = L"Release does not contain the requested asset.";
    return false;
}

// Expected digest from the release's SHA256SUMS.txt. Sums come from GitHub
// only (proxy, then direct): a mirror serving a stale sums file would make
// a good asset look corrupt, and reaching api.github.com is already a
// prerequisite for knowing an update exists. Only when GitHub cannot serve
// the sums file at all do mirrors get a chance, so a blocked release CDN
// does not kill an otherwise downloadable update.
bool fetchExpectedSha256(const std::wstring &owner,
                         const std::wstring &repository,
                         const std::wstring &tagName,
                         const std::wstring &assetName,
                         std::string &expectedHex,
                         std::wstring &errorMessage,
                         updater::DownloadCancellation *cancellation)
{
    std::wstring sumsUrl;
    if (!findReleaseAssetDownloadUrl(owner, repository, tagName, L"SHA256SUMS.txt", sumsUrl, errorMessage, cancellation))
        return false;

    const wchar_t *acceptTypes[] = { L"*/*", nullptr };
    for (const bool includeMirrors : {false, true}) {
        std::vector<std::uint8_t> sumsBytes;
        std::wstring fetchError;
        if (!winhttp_detail::sendHttpRequest(sumsUrl, acceptTypes, sumsBytes, fetchError,
                                             {}, cancellation, includeMirrors)) {
            errorMessage = fetchError;
            if (cancellation && cancellation->cancelled())
                return false;
            continue;
        }
        expectedHex = detail::expectedSha256FromSums(
            std::string(sumsBytes.begin(), sumsBytes.end()), utf8FromWide(assetName));
        if (expectedHex.empty()) {
            errorMessage = L"SHA256SUMS.txt does not list the downloaded asset.";
            return false;
        }
        return true;
    }
    return false;
}
}  // anonymous namespace

bool downloadAndVerifyReleaseAsset(const std::wstring &owner,
                                   const std::wstring &repository,
                                   const ReleaseAsset &asset,
                                   const std::wstring &targetPath,
                                   std::wstring &errorMessage,
                                   DownloadProgressCallback progressCallback,
                                   DownloadCancellation *cancellation)
{
    std::string expectedHex;
    if (!fetchExpectedSha256(owner, repository, asset.tagName, asset.assetName, expectedHex, errorMessage, cancellation))
        return false;

    // The digest check lives inside the candidate loop: a mirror can return
    // corrupt or truncated bytes with a plausible length (chunked bodies
    // hide truncation entirely), and that must fall through to the next
    // source instead of failing the whole update after "success".
    const wchar_t *acceptTypes[] = { L"*/*", nullptr };
    const auto candidates = winhttp_detail::downloadCandidatesForUrl(asset.downloadUrl, true);
    std::wstring lastError;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (cancellation && cancellation->cancelled()) {
            errorMessage = L"Update request was cancelled.";
            return false;
        }
        if (progressCallback)
            progressCallback(0, 0);
        std::vector<std::uint8_t> bytes;
        std::wstring candidateError;
        if (!winhttp_detail::sendHttpRequestOnce(candidates[i].url, candidates[i].accessType,
                                                 candidates[i].mirror, acceptTypes, bytes,
                                                 candidateError, progressCallback, cancellation)) {
            lastError = candidates[i].label + L": " + candidateError;
        } else {
            std::string actualHex;
            if (!sha256BytesHex(bytes, actualHex, candidateError))
                return false;  // local crypto failure: retrying sources cannot help
            if (toLowerAscii(actualHex) == toLowerAscii(expectedHex)) {
                if (!AppPaths::writeFileContent(
                        targetPath,
                        std::string(reinterpret_cast<const char *>(bytes.data()),
                                    reinterpret_cast<const char *>(bytes.data()) + bytes.size()))) {
                    errorMessage = L"Failed to write downloaded update file.";
                    return false;
                }
                // Best-effort sidecar for the apply-time re-hash; failing to
                // write it must not fail an otherwise verified download.
                AppPaths::writeFileContent(targetPath + L".sha256", expectedHex + "\n");
                return true;
            }
            lastError = detail::sha256MismatchMessage(candidates[i].label, bytes.size(),
                                                      expectedHex, actualHex);
        }
        if (cancellation && cancellation->cancelled()) {
            errorMessage = L"Update request was cancelled.";
            return false;
        }
        if (i + 1 < candidates.size())
            ::Sleep(1000);
    }
    errorMessage = L"Update download failed from all sources. Last error: " + lastError;
    return false;
}
#else
bool fetchLatestRelease(const std::wstring &,
                        const std::wstring &,
                        const std::wstring &,
                        ReleaseAsset &,
                        std::wstring &errorMessage,
                        DownloadCancellation *)
{
    errorMessage = L"Updates are not supported on this platform.";
    return false;
}

bool downloadAndVerifyReleaseAsset(const std::wstring &,
                                   const std::wstring &,
                                   const ReleaseAsset &,
                                   const std::wstring &,
                                   std::wstring &errorMessage,
                                   DownloadProgressCallback,
                                   DownloadCancellation *)
{
    errorMessage = L"Updates are not supported on this platform.";
    return false;
}
#endif
}
