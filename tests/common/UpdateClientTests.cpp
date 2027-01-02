#include <cassert>
#include <string>

#include "common/UpdateClient.h"

int main()
{
    assert(updater::isNewerReleaseTag(L"v1.9.2", L"v1.9.3"));
    assert(updater::isNewerReleaseTag(L"1.9.2", L"v1.10.0"));
    assert(!updater::isNewerReleaseTag(L"v1.9.2", L"v1.9.2"));
    assert(!updater::isNewerReleaseTag(L"v1.9.3", L"v1.9.2"));
    assert(!updater::isNewerReleaseTag(L"v1.9.3", L"v1.9"));

    // Versioned asset names: the updater must download the per-release
    // name so no file-name-keyed cache can serve the previous release.
    assert(updater::detail::versionedReleaseAssetName(L"RdpBox.exe", L"v2.6.9")
           == L"RdpBox-v2.6.9.exe");
    assert(updater::detail::versionedReleaseAssetName(L"RdpBoxQt.exe", L"v2.6.9")
           == L"RdpBoxQt-v2.6.9.exe");
    assert(updater::detail::versionedReleaseAssetName(L"RdpBox.exe", L"2.6.9")
           == L"RdpBox-v2.6.9.exe");
    assert(updater::detail::versionedReleaseAssetName(L"RdpBox.exe", L"") == L"RdpBox.exe");
    assert(updater::detail::versionedReleaseAssetName(L"", L"v2.6.9").empty());
    const auto candidates =
        updater::detail::releaseAssetNameCandidates(L"RdpBox.exe", L"v2.6.9");
    assert(candidates.size() == 2);
    assert(candidates[0] == L"RdpBox-v2.6.9.exe");
    assert(candidates[1] == L"RdpBox.exe");
    const auto noTagCandidates =
        updater::detail::releaseAssetNameCandidates(L"RdpBox.exe", L"");
    assert(noTagCandidates.size() == 1 && noTagCandidates[0] == L"RdpBox.exe");

    const std::string sums =
        "aaaa1111  RdpBox.exe\r\n"
        "bbbb2222 *RdpBoxQt.exe\n"
        "cccc3333\tSHA256SUMS.txt\n";
    assert(updater::detail::expectedSha256FromSums(sums, "RdpBox.exe") == "aaaa1111");
    assert(updater::detail::expectedSha256FromSums(sums, "RdpBoxQt.exe") == "bbbb2222");
    assert(updater::detail::expectedSha256FromSums(sums, "Missing.exe").empty());
    assert(updater::detail::expectedSha256FromSums("", "RdpBox.exe").empty());
    // A name that is only a suffix of a listed asset must not match.
    assert(updater::detail::expectedSha256FromSums(sums, "Box.exe").empty());

    const std::wstring message = updater::detail::sha256MismatchMessage(
        L"ghfast.top", 12345, "0123456789abcdef0123", "fedcba9876543210fedc");
    assert(message.find(L"ghfast.top") != std::wstring::npos);
    assert(message.find(L"12345") != std::wstring::npos);
    assert(message.find(L"0123456789ab...") != std::wstring::npos);
    assert(message.find(L"fedcba987654...") != std::wstring::npos);

    const std::string digest(64, 'a');
    assert(updater::detail::sha256SidecarMatches(digest + "\n", digest));
    assert(updater::detail::sha256SidecarMatches(
        std::string(64, 'A') + "  RdpBox.exe\n", digest));
    assert(!updater::detail::sha256SidecarMatches(std::string(64, 'b'), digest));
    assert(!updater::detail::sha256SidecarMatches("aaaa", digest));
    assert(!updater::detail::sha256SidecarMatches("", digest));
    assert(!updater::detail::sha256SidecarMatches(digest, "short"));
    assert(!updater::detail::sha256SidecarMatches(std::string(64, 'z'), digest));
    return 0;
}
