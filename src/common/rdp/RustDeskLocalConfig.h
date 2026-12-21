#pragma once

#include <string>

// The server settings a locally installed RustDesk client is configured
// with, from %APPDATA%\RustDesk\config\RustDesk2.toml [options]. Empty
// fields mean "not configured": the tunnel then uses the public server.
struct RustDeskLocalConfig
{
    std::string rendezvousServer;   // custom-rendezvous-server, host or host:port
    std::string relayServer;        // relay-server, host or host:port
    std::string key;                // key, base64 server public key
};

namespace rustdesk_local_config_detail
{
inline std::string trimmed(const std::string &text)
{
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}
}   // namespace rustdesk_local_config_detail

// Parses the three server options out of RustDesk2.toml text. The file is
// TOML with single-quoted string values; only exact key names match, so
// e.g. "api-server" or a top-level "rendezvous_server" never leak in.
inline RustDeskLocalConfig parseRustDeskLocalConfig(const std::string &text)
{
    using rustdesk_local_config_detail::trimmed;
    RustDeskLocalConfig config;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t eol = text.find('\n', pos);
        const std::string line =
            text.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
        pos = eol == std::string::npos ? text.size() : eol + 1;

        const std::size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string name = trimmed(line.substr(0, equals));
        std::string *target = nullptr;
        if (name == "custom-rendezvous-server")
            target = &config.rendezvousServer;
        else if (name == "relay-server")
            target = &config.relayServer;
        else if (name == "key")
            target = &config.key;
        if (!target)
            continue;

        const std::string rest = line.substr(equals + 1);
        const std::size_t quote = rest.find_first_of("'\"");
        if (quote == std::string::npos)
            continue;
        const std::size_t close = rest.find(rest[quote], quote + 1);
        if (close == std::string::npos)
            continue;
        *target = trimmed(rest.substr(quote + 1, close - quote - 1));
    }
    return config;
}
