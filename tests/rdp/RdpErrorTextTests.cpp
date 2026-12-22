#include <cassert>
#include <string>

#include "common/rdp/RdpErrorText.h"

int main()
{
    using rdp::humanizeRdpError;

    assert(humanizeRdpError("").empty());

    // Known codes become one human sentence, code kept in parentheses.
    assert(humanizeRdpError("ERRCONNECT_LOGON_FAILURE [0x00020014]")
           == "Logon failed - check the username and password (ERRCONNECT_LOGON_FAILURE)");
    assert(humanizeRdpError("ERRCONNECT_DNS_NAME_NOT_FOUND [0x00020005]")
               .find("Host name not found") == 0);
    assert(humanizeRdpError("ERRCONNECT_CONNECT_FAILED: no route to host")
               .find("Connection failed") == 0);
    assert(humanizeRdpError("ERRCONNECT_AUTH_FAILED: Logon failed.")
               .find("Authentication failed") == 0);
    assert(humanizeRdpError("ERRCONNECT_ACCOUNT_LOCKED_OUT")
               .find("locked out") != std::string::npos);
    assert(humanizeRdpError("ERRINFO_RPC_INITIATED_DISCONNECT")
               .find("Disconnected by the server") == 0);

    // Specific codes win over the generic certificate prefix.
    assert(humanizeRdpError("ERRCONNECT_CERTIFICATE_CHANGED")
           == "Server certificate problem (ERRCONNECT_CERTIFICATE)");

    // Unknown errors pass through unchanged.
    assert(humanizeRdpError("something else entirely") == "something else entirely");
    assert(humanizeRdpError("ERRCONNECT") == "ERRCONNECT");

    return 0;
}
