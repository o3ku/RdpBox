# RdpBox

## What It Is

RdpBox is a multi-tab Remote Desktop (RDP) client built on FreeRDP. It lets you manage multiple RDP sessions inside a single native desktop window instead of juggling many separate Remote Desktop windows. It speaks plain RDP only — reaching a host across NATs is left to your VPN/mesh layer.

## Major Features

- Multi-tab RDP session management: open, switch, close, and reconnect multiple remote desktop sessions in one app window.
- Connection management: create, edit, duplicate, delete, search, drag-reorder, and persist saved connections.
- Address fallback: each connection can list several addresses, tried in order until one connects.
- Session restore and launch arguments: launch specific saved connections by name and restore currently open connections when restarting into a newly downloaded version.
- Built-in update flow: check GitHub for new releases in the background, download the new version, and prompt the user to launch it.
- Remote desktop usability features: clipboard redirection, dynamic resolution updates, full-screen toggle, input forwarding, and handling for common system key combinations. Server certificates are not verified (no prompt) — RdpBox targets known hosts on trusted networks.

## Front Ends

Two UIs share the same session core:

- **MFC (legacy, Windows)**: `RdpBox.exe`, a single file of about 9.5 MB. The primary Windows build.
- **Qt 5**: `RdpBoxQt.exe` on Windows (about 24 MB, static Qt), plus Linux and macOS builds. The cross-platform build.

## Supported Platforms

- Windows (MFC and Qt)
- Linux (Qt, portable tar.gz)
- macOS (Qt, app bundle zip)

## Building

The default CMake presets build the legacy MFC `RdpBox.exe`. The Qt UI is optional and can be enabled with `-DRDPBOX_BUILD_QT=ON` when configuring CMake. See `AGENTS.md` for presets per platform.
