#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include <cjson/cJSON.h>

#include "common/PasswordProtection.h"
#include "common/Win32String.h"
#include "common/profiles/ProfileRepository.h"

namespace
{
std::string readTextFile(const std::filesystem::path &path)
{
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void writeTextFile(const std::filesystem::path &path, const std::string &contents)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

cJSON *parseJsonFile(const std::filesystem::path &path)
{
    const std::string contents = readTextFile(path);
    return cJSON_Parse(contents.c_str());
}
}

int main()
{
    PasswordProtection::setMode(PasswordProtection::Mode::Dpapi);

    const std::filesystem::path filePath =
        std::filesystem::temp_directory_path()
        / wideFromUtf8("RdpBox-ProfileRepositoryTests-" + createGuidString() + ".json");
    std::filesystem::remove(filePath);

    {
        ProfileRepository repository(filePath.wstring());

        Profile profile = Profile::create();
        profile.name = L"server-a";
        profile.host = L"10.0.0.8";
        profile.username = L"alice";
        profile.password = L"secret";
        assert(repository.addProfile(profile));
        assert(!repository.addProfile(profile));

        const Profile stored = repository.profileByName(L"server-a");
        assert(stored.name == L"server-a");
        assert(stored.host == L"10.0.0.8");

        const std::vector<Profile> searchResults = repository.search(L"SERVER");
        assert(searchResults.size() == 1);
        assert(searchResults[0].name == L"server-a");
    }

    {
        ProfileRepository repository(filePath.wstring());
        assert(repository.profiles().size() == 1);
        assert(repository.profiles()[0].name == L"server-a");
        assert(repository.profiles()[0].password == L"secret");

        Profile renamed = repository.profileByName(L"server-a");
        renamed.name = L"server-b";
        renamed.port = 3390;
        renamed.fullScreenOnConnect = true;
        renamed.lastConnectedAt = "2026-05-27T12:34:56Z";
        assert(repository.updateProfile(L"server-a", renamed));

        const Profile reloaded = repository.profileByName(L"server-b");
        assert(reloaded.name == L"server-b");
        assert(reloaded.port == 3390);
        assert(reloaded.fullScreenOnConnect);
        assert(reloaded.lastConnectedAt == "2026-05-27T12:34:56Z");
        assert(!repository.profileByName(L"server-a").isValid());

        Profile conflict;
        conflict.name = L"server-c";
        conflict.host = L"10.0.0.9";
        assert(repository.addProfile(conflict));
        Profile third;
        third.name = L"server-d";
        third.host = L"10.0.0.10";
        assert(repository.addProfile(third));

        assert(repository.moveProfile(L"server-b", 3));
        assert(repository.profiles().size() == 3);
        assert(repository.profiles()[0].name == L"server-c");
        assert(repository.profiles()[1].name == L"server-d");
        assert(repository.profiles()[2].name == L"server-b");
        assert(repository.moveProfile(L"server-b", 0));
        assert(repository.profiles()[0].name == L"server-b");
        assert(repository.profiles()[1].name == L"server-c");
        assert(repository.profiles()[2].name == L"server-d");

        Profile duplicateName = repository.profileByName(L"server-b");
        duplicateName.name = L"server-c";
        assert(!repository.updateProfile(L"server-b", duplicateName));

        cJSON *root = parseJsonFile(filePath);
        assert(root && cJSON_IsObject(root));
        cJSON *profiles = cJSON_GetObjectItemCaseSensitive(root, "profiles");
        assert(profiles && cJSON_IsArray(profiles));
        assert(cJSON_GetArraySize(profiles) == 3);
        cJSON *jsonProfile = cJSON_GetArrayItem(profiles, 0);
        assert(jsonProfile && cJSON_IsObject(jsonProfile));
        assert(!cJSON_GetObjectItemCaseSensitive(jsonProfile, "id"));
        assert(cJSON_GetObjectItemCaseSensitive(jsonProfile, "passwordProtected"));
        cJSON_Delete(root);

        assert(repository.removeProfile(L"server-c"));
        assert(!repository.removeProfile(L"does-not-exist"));
        assert(repository.profiles().size() == 2);
    }

    {
        const std::filesystem::path legacyPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryLegacyTests-" + createGuidString() + ".json");
        std::filesystem::remove(legacyPath);

        writeTextFile(legacyPath,
                      "{\"portableMode\":false,\"profiles\":["
                      "{\"id\":\"legacy-a\",\"host\":\"10.0.0.10\"},"
                      "{\"name\":\"duplicate\",\"host\":\"10.0.0.11\"},"
                      "{\"name\":\"duplicate\",\"host\":\"10.0.0.12\"},"
                      "{\"name\":\"quoted\",\"host\":\"10.0.0.13\",\"passwordProtected\":\"not-base64\"}"
                      "]}");

        ProfileRepository repository(legacyPath.wstring());
        assert(repository.profiles().size() == 4);
        assert(repository.profiles()[0].name == L"legacy-a");
        assert(repository.profiles()[1].name == L"duplicate");
        assert(repository.profiles()[2].name == L"duplicate (2)");
        assert(repository.profiles()[3].password.empty());

        std::filesystem::remove(legacyPath);
    }

    {
        const std::filesystem::path defaultsPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryDefaultsTests-" + createGuidString() + ".json");
        std::filesystem::remove(defaultsPath);

        writeTextFile(defaultsPath,
                      "{\"portableMode\":false,\"profiles\":[{\"id\":\"defaults\",\"host\":\"10.0.0.15\"}]}");

        ProfileRepository repository(defaultsPath.wstring());
        assert(repository.profiles().size() == 1);
        const Profile &profile = repository.profiles()[0];
        assert(profile.name == L"defaults");
        assert(profile.host == L"10.0.0.15");
        assert(profile.port == 3389);
        assert(profile.username.empty());
        assert(profile.password.empty());
        assert(!profile.fullScreenOnConnect);
        assert(profile.lastConnectedAt.empty());

        std::filesystem::remove(defaultsPath);
    }

    {
        PasswordProtection::setMode(PasswordProtection::Mode::Portable);
        assert(PasswordProtection::isReady());

        const std::filesystem::path portablePath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryPortableTests-" + createGuidString() + ".json");
        std::filesystem::remove(portablePath);

        const std::filesystem::path statePath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryStateTests-" + createGuidString() + ".json");
        std::filesystem::remove(statePath);

        {
            ProfileRepository repository(portablePath.wstring(), statePath.wstring());
            Profile profile = Profile::create();
            profile.name = L"portable";
            profile.host = L"10.0.0.20";
            profile.password = L"portable-secret";
            assert(repository.addProfile(profile));

            WindowState state;
            state.leftRatio = 0.1;
            state.topRatio = 0.2;
            state.widthRatio = 0.3;
            state.heightRatio = 0.4;
            state.monitorDeviceName = L"\\\\.\\DISPLAY1";
            state.showCmd = 3;
            state.valid = true;
            repository.saveWindowState(state);
        }

        cJSON *root = parseJsonFile(portablePath);
        assert(root && cJSON_IsObject(root));
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "portableMode")));
        cJSON *profiles = cJSON_GetObjectItemCaseSensitive(root, "profiles");
        assert(profiles && cJSON_IsArray(profiles));
        cJSON *profile = cJSON_GetArrayItem(profiles, 0);
        assert(profile && cJSON_IsObject(profile));
        assert(cJSON_GetObjectItemCaseSensitive(profile, "passwordPortable"));
        assert(!cJSON_GetObjectItemCaseSensitive(profile, "passwordProtected"));
        // Window geometry moved to the machine-local state file: profiles.json
        // (which may sit in a synced folder) must not carry it anymore.
        assert(!cJSON_GetObjectItemCaseSensitive(root, "windowState"));
        cJSON_Delete(root);

        cJSON *stateRoot = parseJsonFile(statePath);
        assert(stateRoot && cJSON_IsObject(stateRoot));
        const cJSON *leftRatio = cJSON_GetObjectItemCaseSensitive(stateRoot, "leftRatio");
        assert(leftRatio && cJSON_IsNumber(leftRatio) && leftRatio->valuedouble == 0.1);
        cJSON_Delete(stateRoot);

        {
            ProfileRepository repository(portablePath.wstring(), statePath.wstring());
            assert(repository.profileByName(L"portable").password == L"portable-secret");
            const WindowState restored = repository.loadWindowState();
            assert(restored.valid);
            assert(restored.monitorDeviceName == L"\\\\.\\DISPLAY1");
        }

        std::filesystem::remove(portablePath);
        std::filesystem::remove(statePath);
        PasswordProtection::setMode(PasswordProtection::Mode::Dpapi);
    }

    // A prepared mode stores the secret and stays quiet.
    {
        PasswordProtection::setMode(PasswordProtection::Mode::Dpapi);
        assert(PasswordProtection::isReady());
        std::filesystem::remove(filePath);

        ProfileRepository repository(filePath.wstring());
        Profile profile = Profile::create();
        profile.name = L"with-password-mode";
        profile.host = L"10.0.0.10";
        profile.password = L"stored-secret";
        assert(repository.addProfile(profile));
        assert(!repository.saveFailed());
        assert(!repository.persistWarningNeeded());

        cJSON *root = parseJsonFile(filePath);
        assert(root && cJSON_IsObject(root));
        const cJSON *profiles = cJSON_GetObjectItemCaseSensitive(root, "profiles");
        const cJSON *stored = profiles ? cJSON_GetArrayItem(profiles, 0) : nullptr;
        assert(stored && cJSON_IsObject(stored));
        assert(cJSON_GetObjectItemCaseSensitive(stored, "passwordProtected"));
        cJSON_Delete(root);

        assert(ProfileRepository(filePath.wstring()).profileByName(L"with-password-mode").password
               == L"stored-secret");
    }


    {
        // Legacy layout: windowState inside profiles.json is the fallback
        // until a machine-local state file exists (first run after upgrade).
        const std::filesystem::path legacyProfiles =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryLegacyWindowStateTests-" + createGuidString() + ".json");
        const std::filesystem::path missingState =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryMissingStateTests-" + createGuidString() + ".json");
        writeTextFile(legacyProfiles,
                      "{\"portableMode\":true,\"profiles\":[],\"windowState\":{"
                      "\"leftRatio\":0.5,\"topRatio\":0.25,\"widthRatio\":0.3,\"heightRatio\":0.4,"
                      "\"monitorDeviceName\":\"legacy\",\"showCmd\":3}}");

        ProfileRepository repository(legacyProfiles.wstring(), missingState.wstring());
        const WindowState legacy = repository.loadWindowState();
        assert(legacy.valid);
        assert(legacy.leftRatio == 0.5);
        assert(legacy.showCmd == 3);

        std::filesystem::remove(legacyProfiles);
    }

    {
        // Connect-only churn (lastConnectedAt) must not rewrite profiles.json:
        // a synced portable folder conflicts on every connect otherwise.
        PasswordProtection::setMode(PasswordProtection::Mode::Portable);
        assert(PasswordProtection::isReady());

        const std::filesystem::path churnPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryChurnTests-" + createGuidString() + ".json");
        std::filesystem::remove(churnPath);

        ProfileRepository repository(churnPath.wstring());
        Profile profile = Profile::create();
        profile.name = L"churn";
        profile.host = L"10.0.0.30";
        profile.password = L"churn-secret";
        assert(repository.addProfile(profile));

        const std::string afterAdd = readTextFile(churnPath);

        Profile connected = repository.profileByName(L"churn");
        connected.lastConnectedAt = "2026-10-27T03:00:00Z";
        assert(repository.updateProfile(L"churn", connected));
        assert(readTextFile(churnPath) == afterAdd); // volatile-only change: no rewrite

        // Connecting must not overwrite a change synced while the app was open.
        ProfileRepository otherDevice(churnPath.wstring());
        Profile synced = otherDevice.profileByName(L"churn");
        synced.port = 3391;
        assert(otherDevice.updateProfile(synced.name, synced));
        const std::string afterSync = readTextFile(churnPath);
        assert(afterSync != afterAdd);
        repository.touchLastConnectedAt(L"CHURN");
        const auto connectedAt = repository.profileByName(L"churn").lastConnectedAt;
        assert(!connectedAt.empty() && connectedAt != connected.lastConnectedAt);
        assert(readTextFile(churnPath) == afterSync);

        Profile edited = repository.profileByName(L"churn");
        edited.port = 3390;
        assert(repository.updateProfile(L"churn", edited));
        const std::string afterEdit = readTextFile(churnPath);
        assert(afterEdit != afterSync); // a real edit still lands

        cJSON *root = parseJsonFile(churnPath);
        cJSON *stored = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root, "profiles"), 0);
        const cJSON *port = cJSON_GetObjectItemCaseSensitive(stored, "port");
        assert(port && cJSON_IsNumber(port) && port->valueint == 3390);
        const cJSON *timestamp = cJSON_GetObjectItemCaseSensitive(stored, "lastConnectedAt");
        assert(cJSON_IsString(timestamp) && connectedAt == timestamp->valuestring);
        cJSON_Delete(root);

        std::filesystem::remove(churnPath);
        PasswordProtection::setMode(PasswordProtection::Mode::Dpapi);
    }

    {
        const auto dir = std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-Retry-" + createGuidString());
        const auto path = dir / "profiles.json";
        ProfileRepository repository(path.wstring());
        Profile profile = Profile::create();
        profile.name = L"retry";
        profile.host = L"10.0.0.31";
        assert(repository.addProfile(profile));
        assert(repository.saveFailed() && repository.persistWarningNeeded());
        std::filesystem::create_directory(dir);
        repository.touchLastConnectedAt(profile.name);
        assert(!repository.saveFailed() && !repository.persistWarningNeeded());
        assert(ProfileRepository(path.wstring()).profileByName(profile.name).host == profile.host);
        std::filesystem::remove(path);
        std::filesystem::remove(dir);
    }

    {
        // Multiple addresses round-trip; a legacy file without the new keys
        // still loads (empty extras).
        const std::filesystem::path multiPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryMultiTests-" + createGuidString() + ".json");
        std::filesystem::remove(multiPath);

        {
            ProfileRepository repository(multiPath.wstring());
            Profile profile = Profile::create();
            profile.name = L"multi";
            profile.host = L"10.0.0.8";
            profile.port = 3390;
            profile.extraAddresses = { L"pc.example.com", L"[::1]:3389", L"192.168.1.20" };
            assert(repository.addProfile(profile));
        }
        {
            ProfileRepository repository(multiPath.wstring());
            const Profile stored = repository.profileByName(L"multi");
            assert(stored.extraAddresses.size() == 3);
            assert(stored.extraAddresses[1] == L"[::1]:3389");

            const std::vector<ProfileAddress> addresses = profileAddresses(stored);
            assert(addresses.size() == 4);
            assert(addresses[0] == (ProfileAddress{ L"10.0.0.8", 3390 }));
            assert(addresses[1] == (ProfileAddress{ L"pc.example.com", 3389 }));
            assert(addresses[2] == (ProfileAddress{ L"::1", 3389 }));
            assert(addresses[3] == (ProfileAddress{ L"192.168.1.20", 3389 }));

            cJSON *root = parseJsonFile(multiPath);
            cJSON *storedJson = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root, "profiles"), 0);
            // The legacy host/port pair stays in sync with the first address.
            assert(strcmp(cJSON_GetObjectItemCaseSensitive(storedJson, "host")->valuestring, "10.0.0.8") == 0);
            assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(storedJson, "extraAddresses")) == 3);
            cJSON_Delete(root);
        }
        {
            ProfileRepository repository(multiPath.wstring());
            const Profile edited = [&] {
                Profile p = repository.profileByName(L"multi");
                p.extraAddresses.push_back(L"10.10.10.10:3391");
                return p;
            }();
            assert(repository.updateProfile(L"multi", edited)); // a changed address list is a real edit
            assert(repository.profileByName(L"multi").extraAddresses.size() == 4);
            // Search also matches the username and the fallback addresses.
            assert(repository.search(L"10.10.10.10").size() == 1);
        }
        std::filesystem::remove(multiPath);
    }

    {
        // Legacy profiles.json from the removed relay tunnel: rustdesk* keys
        // (and the dead domain/clipboardEnabled/ignoreCertificate keys) are
        // ignored, other fields survive, and a tunnel-only profile loads
        // as a named address-less profile instead of vanishing. Saving after
        // a real edit drops the legacy keys.
        const std::filesystem::path legacyPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryLegacyTests-" + createGuidString() + ".json");
        writeTextFile(legacyPath,
            "{\"profiles\":["
            "{\"name\":\"with-address\",\"host\":\"10.0.0.8\",\"port\":3390,"
            "\"username\":\"alice\",\"password\":\"secret\","
            "\"extraAddresses\":[\"pc.example.com\"],"
            "\"domain\":\"CORP\",\"clipboardEnabled\":false,\"ignoreCertificate\":false,"
            "\"rustdeskId\":\"123456789\",\"rustdeskPassword\":\"rd-secret\"},"
            "{\"name\":\"tunnel-only\",\"host\":\"\",\"port\":3389,"
            "\"username\":\"bob\",\"rustdeskId\":\"987654321\","
            "\"rustdeskPasswordProtected\":\"AAAA\"}"
            "]}");

        ProfileRepository repository(legacyPath.wstring());
        assert(repository.profiles().size() == 2);
        const Profile withAddress = repository.profileByName(L"with-address");
        assert(withAddress.isValid());
        assert(withAddress.host == L"10.0.0.8" && withAddress.port == 3390);
        assert(withAddress.username == L"alice" && withAddress.password == L"secret");
        assert(withAddress.extraAddresses.size() == 1);
        const Profile tunnelOnly = repository.profileByName(L"tunnel-only");
        assert(tunnelOnly.name == L"tunnel-only");
        assert(tunnelOnly.host.empty() && !tunnelOnly.isValid());
        assert(tunnelOnly.username == L"bob");

        Profile edited = withAddress;
        edited.host = L"10.0.0.9";
        assert(repository.updateProfile(L"with-address", edited));
        const std::string saved = readTextFile(legacyPath);
        assert(saved.find("rustdesk") == std::string::npos);
        assert(saved.find("clipboardEnabled") == std::string::npos);
        assert(saved.find("ignoreCertificate") == std::string::npos);
        assert(saved.find("\"domain\"") == std::string::npos);
        assert(saved.find("tunnel-only") != std::string::npos);
        std::filesystem::remove(legacyPath);
    }

    assert(parseProfileAddress(L"10.0.0.8").port == 3389);
    assert(parseProfileAddress(L" pc.example.com:3390 ").port == 3390);
    assert(parseProfileAddress(L"pc.example.com:3390").host == L"pc.example.com");
    assert(parseProfileAddress(L"[fe80::1]:3390").host == L"fe80::1");
    assert(parseProfileAddress(L"fe80::1").host == L"fe80::1"); // bare IPv6, no brackets
    assert(parseProfileAddress(L"fe80::1").port == 3389);
    assert(parseProfileAddress(L"host:abc").host.empty());      // malformed: rejected
    assert(parseProfileAddress(L"host:").host.empty());
    assert(parseProfileAddress(L"").host.empty());
    assert(formatProfileAddress(L"10.0.0.8", 3389) == L"10.0.0.8");
    assert(formatProfileAddress(L"10.0.0.8", 3390) == L"10.0.0.8:3390");
    assert(formatProfileAddress(L"::1", 3389) == L"[::1]");

    // Editable address lines: first line is host:port, the rest are extras.
    {
        Profile p = Profile::create();
        p.name = L"lines";
        p.host = L"10.0.0.8";
        p.port = 3390;
        p.extraAddresses = { L"pc.example.com", L"[::1]:3389" };
        const std::vector<std::wstring> lines = profileAddressLines(p);
        assert(lines.size() == 3);
        assert(lines[0] == L"10.0.0.8:3390");
        assert(lines[1] == L"pc.example.com");
        assert(lines[2] == L"[::1]");

        const ProfileAddressListParse parsed =
            parseProfileAddressLines(L"10.0.0.8:3390\r\n\r\n  pc.example.com \n[::1]\n");
        assert(parsed.badLine == 0);
        assert(parsed.addresses.size() == 3);
        assert(parsed.addresses[0].host == L"10.0.0.8" && parsed.addresses[0].port == 3390);
        assert(parsed.addresses[2].host == L"::1" && parsed.addresses[2].port == 3389);

        // A malformed line is reported by its 1-based line number, blank
        // lines included in the count.
        const ProfileAddressListParse bad =
            parseProfileAddressLines(L"10.0.0.8\n\nhost:99999\npc.example.com");
        assert(bad.badLine == 3);
        assert(bad.badText == L"host:99999");
        assert(bad.addresses.size() == 1);

        // '#' lines are disabled: kept in lines/storage order, skipped for
        // connecting, still validated.
        const ProfileAddressListParse toggled = parseProfileAddressLines(
            L"#10.0.0.8:3390\n  # pc.example.com \n192.168.1.20\n");
        assert(toggled.badLine == 0);
        assert(toggled.addresses.size() == 1);
        assert(toggled.addresses[0].host == L"192.168.1.20");
        assert(toggled.lines.size() == 3);
        assert(toggled.lines[0] == L"#10.0.0.8:3390");
        assert(toggled.lines[1] == L"#pc.example.com");

        Profile stored;
        stored.name = L"toggled";
        applyProfileAddressLines(stored, toggled);
        assert(stored.host == L"#10.0.0.8" && stored.port == 3390);
        assert(stored.extraAddresses.size() == 2);
        assert(stored.extraAddresses[0] == L"#pc.example.com");
        assert(stored.isValid());
        assert(profileAddresses(stored).size() == 1);
        assert(profileDisplayAddress(stored) == L"192.168.1.20");
        const std::vector<std::wstring> roundTrip = profileAddressLines(stored);
        assert(roundTrip == toggled.lines);

        // All disabled: no enabled address, not valid, display empty.
        const ProfileAddressListParse allOff =
            parseProfileAddressLines(L"#a.example.com\n#b.example.com");
        assert(allOff.addresses.empty() && allOff.lines.size() == 2);
        Profile off;
        off.name = L"off";
        applyProfileAddressLines(off, allOff);
        assert(!off.isValid());
        assert(profileDisplayAddress(off).empty());

        // A malformed disabled line is still reported.
        const ProfileAddressListParse badDisabled =
            parseProfileAddressLines(L"10.0.0.8\n#host:99999");
        assert(badDisabled.badLine == 2);

        // Empty text parses to no addresses.
        const ProfileAddressListParse none = parseProfileAddressLines(L"  \r\n\n");
        assert(none.badLine == 0 && none.addresses.empty());
        Profile noAddress = Profile::create();
        noAddress.name = L"legacy";
        assert(profileAddressLines(noAddress).empty());
        assert(!noAddress.isValid());
    }
    // Repeated '#' markers normalize to one disabled line on parse,
    // storage, and display lines; they never reach the host name.
    {
        const ProfileAddressListParse doubled = parseProfileAddressLines(
            L"##10.0.0.8:3390\n# # pc.example.com\n192.168.1.20\n#192.168.1.21\n");
        assert(doubled.badLine == 0);
        assert(doubled.lines.size() == 4);
        assert(doubled.lines[0] == L"#10.0.0.8:3390");
        assert(doubled.lines[1] == L"#pc.example.com");
        assert(doubled.addresses.size() == 1);
        Profile stored;
        stored.name = L"doubled";
        applyProfileAddressLines(stored, doubled);
        assert(stored.host == L"#10.0.0.8");
        assert(profileAddressLines(stored) == doubled.lines);
        // Summary: first enabled, (+N) counts enabled fallbacks only.
        assert(profileAddressSummary(stored) == L"192.168.1.20");
        Profile multi;
        multi.name = L"summary";
        multi.host = L"10.0.0.8";
        multi.port = 3390;
        multi.extraAddresses = { L"pc.example.com", L"#10.0.0.9", L"192.168.1.20" };
        assert(profileAddressSummary(multi) == L"10.0.0.8:3390 (+2)");
        multi.extraAddresses = { L"#pc.example.com" };
        assert(profileAddressSummary(multi) == L"10.0.0.8:3390");
    }

    // Description round-trips, is searchable, and is absent (empty)
    // for profiles written before the field existed.
    {
        const std::filesystem::path descPath =
            std::filesystem::temp_directory_path()
            / wideFromUtf8("RdpBox-ProfileRepositoryDescTests-" + createGuidString() + ".json");
        std::filesystem::remove(descPath);
        {
            ProfileRepository repository(descPath.wstring());
            Profile profile = Profile::create();
            profile.name = L"described";
            profile.host = L"10.0.0.8";
            profile.description = L"Build machine by the window";
            assert(repository.addProfile(profile));
            Profile plain = Profile::create();
            plain.name = L"plain";
            plain.host = L"10.0.0.9";
            assert(repository.addProfile(plain));
        }
        {
            ProfileRepository repository(descPath.wstring());
            assert(repository.profileByName(L"described").description
                   == L"Build machine by the window");
            assert(repository.profileByName(L"plain").description.empty());
            assert(repository.search(L"BUILD MACHINE").size() == 1);
            assert(repository.search(L"window")[0].name == L"described");
            // Editing only the description is a real change and saves.
            Profile edited = repository.profileByName(L"plain");
            edited.description = L"now noted";
            assert(repository.updateProfile(L"plain", edited));
        }
        {
            ProfileRepository repository(descPath.wstring());
            assert(repository.profileByName(L"plain").description == L"now noted");
            const std::string saved = readTextFile(descPath);
            assert(saved.find("\"description\"") != std::string::npos);
        }
        std::filesystem::remove(descPath);
    }
    std::filesystem::remove(filePath);
    return 0;
}
