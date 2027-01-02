#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common/ConnectionLaunchArgs.h"

namespace updater
{
struct ReleaseAsset
{
    std::wstring tagName;
    std::wstring assetName;
    std::wstring downloadUrl;
};
// Cross-thread cancellation for the WinHTTP update requests. cancel() closes
// the in-flight request handle, which unblocks a stalled socket that every
// per-operation timeout would otherwise keep alive (a slow-drip mirror). The
// worker thread simply sees a failed request. Off Windows no handles exist
// and cancel() only sets the flag.
class DownloadCancellation
{
public:
    // Internal bookkeeping shared with the winhttp layer: exactly one closer.
    struct RequestSlot
    {
        void *handle = nullptr;
        std::atomic_bool closed{false};
    };

    void cancel();
    bool cancelled() const { return m_cancelled.load(std::memory_order_acquire); }
    void adoptRequestSlot(const std::shared_ptr<RequestSlot> &slot);

private:
    std::atomic_bool m_cancelled{false};
    std::mutex m_mutex;
    std::vector<std::shared_ptr<RequestSlot>> m_slots;
};

bool isNewerReleaseTag(const std::wstring &currentTag, const std::wstring &candidateTag);

bool fetchLatestRelease(const std::wstring &owner,
                        const std::wstring &repository,
                        const std::wstring &assetName,
                        ReleaseAsset &asset,
                        std::wstring &errorMessage,
                        DownloadCancellation *cancellation = nullptr);
using DownloadProgressCallback = std::function<void(std::uint64_t bytesReceived, std::uint64_t totalBytes)>;

// Downloads the release asset and verifies it against the same release's
// SHA256SUMS.txt before writing it to targetPath. A SHA-256 mismatch counts
// as a failed download candidate (a mirror serving corrupt/truncated bytes
// with a plausible length), so the next source is tried; only when every
// source fails is an error returned, carrying the expected/actual digest
// prefixes, byte count and source for diagnosis. Callers must refuse to
// execute anything when this returns false.
bool downloadAndVerifyReleaseAsset(const std::wstring &owner,
                                   const std::wstring &repository,
                                   const ReleaseAsset &asset,
                                   const std::wstring &targetPath,
                                   std::wstring &errorMessage,
                                   DownloadProgressCallback progressCallback = {},
                                   DownloadCancellation *cancellation = nullptr);

namespace detail
{
// Pure helpers, exposed for tests. The versioned asset name for a release
// ("RdpBox.exe" + "v2.6.9" -> "RdpBox-v2.6.9.exe"): the updater downloads
// this name so no cache keyed by the stable unversioned file name (proxy,
// mirror, CDN) can serve the previous release's bytes under the new tag.
// Returns assetName unchanged when tagName is empty.
std::wstring versionedReleaseAssetName(const std::wstring &assetName,
                                       const std::wstring &tagName);
// Asset names to look for in a release, best first: the versioned name,
// then the unversioned name as a fallback for releases that predate the
// versioned copies.
std::vector<std::wstring> releaseAssetNameCandidates(const std::wstring &assetName,
                                                     const std::wstring &tagName);
// Parses sha256sum-style text and returns
// the expected hex digest for assetName, or empty when not listed.
std::string expectedSha256FromSums(const std::string &sumsText, const std::string &assetName);
// One-line mismatch diagnosis: source label, byte count, digest prefixes.
std::wstring sha256MismatchMessage(const std::wstring &sourceLabel,
                                   std::uint64_t byteCount,
                                   const std::string &expectedHex,
                                   const std::string &actualHex);
// True when the sidecar text's first token is a 64-hex digest equal to
// actualHex (case-insensitive). The sidecar is written next to the verified
// download so applyDownloadedUpdate can re-hash the file it is about to
// execute; it guards against corruption/replacement between download and
// apply, not against an attacker who can rewrite both files.
bool sha256SidecarMatches(const std::string &sidecarText, const std::string &actualHex);
}

// Writes the apply-update PowerShell script and spawns it. Returns true once the
// helper process is running; it waits (bounded) for this process to exit,
// replaces the exe and relaunches it with the given sessions restored,
// console tabs included. When a .sha256 sidecar sits next to the download
// the file is re-hashed first and a mismatch refuses the update.
bool applyDownloadedUpdate(const std::wstring &downloadedPath,
                           const std::wstring &currentExePath,
                           const std::vector<launch::RestorableSession> &sessions);
}
