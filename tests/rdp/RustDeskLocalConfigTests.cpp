#include <cassert>
#include <string>

#include "common/rdp/RustDeskLocalConfig.h"

int main()
{
    // A self-hosted setup as RustDesk writes it.
    const RustDeskLocalConfig custom = parseRustDeskLocalConfig(
        "rendezvous_server = 'example.com:21116'\n"
        "nat_type = 1\n"
        "serial = 0\n"
        "\n"
        "[options]\n"
        "custom-rendezvous-server = 'example.com'\n"
        "relay-server = 'relay.example.com:21117'\n"
        "api-server = 'https://example.com'\n"
        "key = 'abcDEF123='\n");
    assert(custom.rendezvousServer == "example.com");
    assert(custom.relayServer == "relay.example.com:21117");
    assert(custom.key == "abcDEF123=");

    // Public-server default: no server options at all.
    const RustDeskLocalConfig plain = parseRustDeskLocalConfig(
        "rendezvous_server = 'rs-ny.rustdesk.com:21116'\n"
        "[options]\n"
        "enable-check-update = 'N'\n");
    assert(plain.rendezvousServer.empty());
    assert(plain.relayServer.empty());
    assert(plain.key.empty());

    // Lookalike keys and unquoted values never match.
    const RustDeskLocalConfig tricky = parseRustDeskLocalConfig(
        "my-key = 'nope'\n"
        "key2 = 'nope'\n"
        "custom-rendezvous-server = example.com\n"
        "key = \"double-quoted=\"\n");
    assert(tricky.rendezvousServer.empty());
    assert(tricky.key == "double-quoted=");

    assert(parseRustDeskLocalConfig("").rendezvousServer.empty());
    return 0;
}
