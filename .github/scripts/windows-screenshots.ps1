# Visual-regression screenshots for the MFC front end (CI only, not a gate).
# Launches the freshly built RdpBox.exe in portable mode with seeded fake
# profiles, screenshots the main window, opens the Connections dialog with
# Ctrl+P (the default openConnections shortcut; there is no CLI hook for it),
# and screenshots the full screen plus the dialog itself.
#
# Fragile by nature: SendKeys needs the app focused, window titles must stay
# "RdpBox" / "Connections", and timing sleeps paper over first-paint. That is
# acceptable for an acceptance aid; the workflow step is continue-on-error.
param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Win32Shot {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string className, string windowName);
    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
    [DllImport("user32.dll")]
    public static extern bool MoveWindow(IntPtr hWnd, int x, int y, int w, int h, bool repaint);
    [DllImport("user32.dll")]
    public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")]
    public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, IntPtr extra);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int GetWindowText(IntPtr hWnd, System.Text.StringBuilder text, int count);
    [DllImport("user32.dll")]
    public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr lParam);
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    public static IntPtr FindByTitle(string title) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => {
            var sb = new System.Text.StringBuilder(256);
            if (GetWindowText(h, sb, 256) > 0 && sb.ToString() == title) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static string[] TopWindowTitles() {
        var titles = new System.Collections.Generic.List<string>();
        EnumWindows((h, l) => {
            var sb = new System.Text.StringBuilder(256);
            if (GetWindowText(h, sb, 256) > 0) titles.Add(sb.ToString());
            return true;
        }, IntPtr.Zero);
        return titles.ToArray();
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }
}
'@

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exeDir = Split-Path -Parent $ExePath

# Portable mode: profiles.json next to the exe with portableMode=true.
# Fake connections only, no passwords; every row renders disconnected
# (a Connected state cannot be faked without a live session).
$profiles = @{
    portableMode = $true
    profiles = @(
        @{ name = 'office-pc';   host = '192.168.1.10';  port = 3389;  username = 'alice'; description = 'Desk by the window'; extraAddresses = @('office-pc.lan', '#10.0.0.10') }
        # Overlong every column: text must ellipsize inside its cell,
        # never draw over the neighbouring column.
        @{ name = 'a-very-long-connection-name-that-must-not-overflow'; host = 'a-very-long-hostname.example.com'; port = 3389; username = 'a-very-long-username'; description = 'A very long description that must ellipsize inside the last column instead of overflowing' }
        @{ name = 'build-box';   host = '192.168.1.20';  port = 3389;  username = 'dev' }
        @{ name = 'nas';         host = 'nas.lan';       port = 3389;  username = 'admin' }
        @{ name = 'cloud-vm';    host = 'vm.example.com'; port = 13389; username = 'ubuntu'; description = 'CI runner, do not reboot' }
        @{ name = 'lab-server';  host = '10.10.1.189';   port = 3389;  username = 'administrator' }
        # Extra rows so the vertical scrollbar renders in the shot.
        @{ name = 'vm-01'; host = '192.168.1.31'; port = 3389; username = 'dev' }
        @{ name = 'vm-02'; host = '192.168.1.32'; port = 3389; username = 'dev' }
        @{ name = 'vm-03'; host = '192.168.1.33'; port = 3389; username = 'dev' }
        @{ name = 'vm-04'; host = '192.168.1.34'; port = 3389; username = 'dev' }
        @{ name = 'vm-05'; host = '192.168.1.35'; port = 3389; username = 'dev' }
        @{ name = 'vm-06'; host = '192.168.1.36'; port = 3389; username = 'dev' }
        @{ name = 'vm-07'; host = '192.168.1.37'; port = 3389; username = 'dev' }
        @{ name = 'vm-08'; host = '192.168.1.38'; port = 3389; username = 'dev' }
        @{ name = 'vm-09'; host = '192.168.1.39'; port = 3389; username = 'dev' }
        @{ name = 'vm-10'; host = '192.168.1.40'; port = 3389; username = 'dev' }
        @{ name = 'vm-11'; host = '192.168.1.41'; port = 3389; username = 'dev' }
        @{ name = 'vm-12'; host = '192.168.1.42'; port = 3389; username = 'dev' }
        @{ name = 'vm-13'; host = '192.168.1.43'; port = 3389; username = 'dev' }
    )
} | ConvertTo-Json -Depth 4
Set-Content -Path (Join-Path $exeDir 'profiles.json') -Value $profiles -Encoding utf8

function Save-Screenshot([string]$Path, [System.Drawing.Rectangle]$Bounds) {
    $bitmap = New-Object System.Drawing.Bitmap $Bounds.Width, $Bounds.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($Bounds.Location, [System.Drawing.Point]::Empty, $Bounds.Size)
    $bitmap.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose()
    $bitmap.Dispose()
    Write-Host "saved $Path ($($Bounds.Width)x$($Bounds.Height))"
}

function Wait-Window([string]$Title, [int]$TimeoutSec = 30) {
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    while ((Get-Date) -lt $deadline) {
        $hwnd = [Win32Shot]::FindByTitle($Title)
        if ($hwnd -ne [IntPtr]::Zero) { return $hwnd }
        if ($script:proc -and $script:proc.HasExited) {
            throw "process exited with code $($script:proc.ExitCode) before window '$Title' appeared"
        }
        Start-Sleep -Milliseconds 500
    }
    $titles = [Win32Shot]::TopWindowTitles() -join ' | '
    throw "window '$Title' did not appear within ${TimeoutSec}s; top windows: $titles"
}

$proc = Start-Process -FilePath $ExePath -ArgumentList '--portable' -WorkingDirectory $exeDir -PassThru
$script:proc = $proc
try {
    # Prefer the process's own main window handle; fall back to title search.
    $main = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(30)
    while ((Get-Date) -lt $deadline -and $main -eq [IntPtr]::Zero) {
        if ($proc.HasExited) { throw "process exited with code $($proc.ExitCode) before main window appeared" }
        $proc.Refresh()
        $main = $proc.MainWindowHandle
        if ($main -eq [IntPtr]::Zero) { $main = [Win32Shot]::FindWindow($null, 'RdpBox') }
        if ($main -eq [IntPtr]::Zero) { Start-Sleep -Milliseconds 500 }
    }
    if ($main -eq [IntPtr]::Zero) {
        $titles = [Win32Shot]::TopWindowTitles() -join ' | '
        throw "main window did not appear within 30s; top windows: $titles"
    }
    # Runner desktops default to 1024x768; size the window to what fits.
    # (Changing the display mode itself is usually rejected on hosted VMs.)
    $screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $w = [Math]::Min(1600, $screen.Width)
    $h = [Math]::Min(1000, $screen.Height)
    [Win32Shot]::MoveWindow($main, 0, 0, $w, $h, $true) | Out-Null
    [Win32Shot]::SetForegroundWindow($main) | Out-Null
    Start-Sleep -Seconds 2
    # Startup auto-opens the Connections dialog (WM_APP_OPEN_CONNECTIONS);
    # only fall back to Ctrl+P if it is not already there.
    $dialog = [Win32Shot]::FindByTitle('Connections')
    if ($dialog -eq [IntPtr]::Zero) {
        [System.Windows.Forms.SendKeys]::SendWait('^p')
        $dialog = Wait-Window 'Connections' 15
    }
    [Win32Shot]::SetForegroundWindow($dialog) | Out-Null
    Start-Sleep -Seconds 2
    Save-Screenshot (Join-Path $OutDir 'connections-fullscreen.png') $screen

    $rect = New-Object Win32Shot+RECT
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-dialog.png') $bounds
    }

    # Unfocused filter: Tab moves focus from the search box to the
    # list, so the shot shows the search box's four gray borders
    # with no orange focus underline. Shift+Tab returns focus for
    # the filter shot below.
    [System.Windows.Forms.SendKeys]::SendWait('{TAB}')
    Start-Sleep -Seconds 1
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-unfocused.png') $bounds
    }
    [System.Windows.Forms.SendKeys]::SendWait('+{TAB}')
    Start-Sleep -Milliseconds 500

    # Hover regression: sweep the cursor across the list, then park
    # it on the filter box. On a real machine the table's left/
    # bottom border vanished after this (parent erase overpainting
    # the list's NC frame ring); the shot must show all four table
    # borders and the filter border with the focus underline.
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        [Win32Shot]::SetCursorPos($rect.Left + 200, $rect.Top + 200) | Out-Null
        [Win32Shot]::mouse_event(0x0001, 0, 0, 0, [IntPtr]::Zero)
        Start-Sleep -Milliseconds 500
        [Win32Shot]::SetCursorPos($rect.Left + 120, $rect.Top + 58) | Out-Null
        [Win32Shot]::mouse_event(0x0001, 0, 0, 0, [IntPtr]::Zero)
        Start-Sleep -Seconds 1
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-hover.png') $bounds

        # Header hover regression: park the cursor on the column
        # header. The table's top border vanished under the mouse
        # (the header child sat on the frame's top row and its hover
        # repaint white-filled it); the shot must show the top
        # border complete with the cursor on the header.
        [Win32Shot]::SetCursorPos($rect.Left + 200, $rect.Top + 96) | Out-Null
        [Win32Shot]::mouse_event(0x0001, 0, 0, 0, [IntPtr]::Zero)
        Start-Sleep -Seconds 1
        Save-Screenshot (Join-Path $OutDir 'connections-header-hover.png') $bounds
    }

    # Filter, then Esc: the search text clears AND the full list must
    # come back (regression shot for the Esc-refresh bug, where
    # WM_SETTEXT sent no EN_CHANGE and the filtered list stayed).
    [System.Windows.Forms.SendKeys]::SendWait('office')
    Start-Sleep -Seconds 1
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-filtered.png') $bounds
    }
    [System.Windows.Forms.SendKeys]::SendWait('{ESC}')
    Start-Sleep -Seconds 1
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-esc-cleared.png') $bounds
    }

    # ProfileEdit / About / Shortcuts dialogs (style-consistency shots).
    # Opened by posting WM_COMMAND with the resource.h ids (1102 =
    # IDC_CONNECTION_NEW on the Connections dialog, 1206 =
    # ID_MAIN_SHORTCUTS, 1202 = ID_MAIN_ABOUT on the main window):
    # PostMessage, not SendMessage, because each opens a modal dialog
    # that would block a synchronous send until closed. Fragile if the
    # ids are renumbered or the dialog titles change; Esc closes each.
    function Save-DialogShot([string]$Title, [string]$File, [string]$CloseKeys = '{ESC}') {
        $hwnd = Wait-Window $Title 15
        [Win32Shot]::SetForegroundWindow($hwnd) | Out-Null
        Start-Sleep -Seconds 1
        $r = New-Object Win32Shot+RECT
        if ([Win32Shot]::GetWindowRect($hwnd, [ref]$r)) {
            $b = New-Object System.Drawing.Rectangle $r.Left, $r.Top, ($r.Right - $r.Left), ($r.Bottom - $r.Top)
            Save-Screenshot (Join-Path $OutDir $File) $b
        }
        [System.Windows.Forms.SendKeys]::SendWait($CloseKeys)
        Start-Sleep -Seconds 1
    }
    [Win32Shot]::PostMessage($dialog, 0x0111, [IntPtr]1102, [IntPtr]::Zero) | Out-Null
    Save-DialogShot 'Connection Properties' 'profile-edit.png'

    # Flat message dialog: Delete on the selected row opens the
    # Yes/No confirmation (1104 = IDC_CONNECTION_DELETE). Esc is
    # inert there by design, so close with Alt+N (the &No mnemonic);
    # nothing is deleted.
    [Win32Shot]::SetForegroundWindow($dialog) | Out-Null
    Start-Sleep -Milliseconds 500
    [Win32Shot]::PostMessage($dialog, 0x0111, [IntPtr]1104, [IntPtr]::Zero) | Out-Null
    Save-DialogShot 'Delete Connection' 'message-dialog.png' '%n'

    # Close the dialog and shoot the bare main window.
    [System.Windows.Forms.SendKeys]::SendWait('{ESC}')
    Start-Sleep -Seconds 1
    [Win32Shot]::SetForegroundWindow($main) | Out-Null
    Start-Sleep -Milliseconds 500
    Save-Screenshot (Join-Path $OutDir 'main-window.png') $screen

    [Win32Shot]::PostMessage($main, 0x0111, [IntPtr]1206, [IntPtr]::Zero) | Out-Null
    Save-DialogShot 'Shortcuts' 'shortcuts.png'
    [Win32Shot]::PostMessage($main, 0x0111, [IntPtr]1202, [IntPtr]::Zero) | Out-Null
    Save-DialogShot 'About RdpBox' 'about.png'

    # Second run with no profiles: empty-list hint + main empty state.
    Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
    $proc.WaitForExit()
    $empty = @{ portableMode = $true; profiles = @() } | ConvertTo-Json -Depth 4
    Set-Content -Path (Join-Path $exeDir 'profiles.json') -Value $empty -Encoding utf8
    $proc = Start-Process -FilePath $ExePath -ArgumentList '--portable' -WorkingDirectory $exeDir -PassThru
    $script:proc = $proc
    $dialog = Wait-Window 'Connections' 30
    [Win32Shot]::SetForegroundWindow($dialog) | Out-Null
    Start-Sleep -Seconds 1
    $rect = New-Object Win32Shot+RECT
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-empty.png') $bounds
    }
    [System.Windows.Forms.SendKeys]::SendWait('{ESC}')
    Start-Sleep -Seconds 1
    Save-Screenshot (Join-Path $OutDir 'main-empty.png') $screen
} catch {
    # Always leave a desktop shot for diagnosis, then rethrow.
    try {
        $screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        Save-Screenshot (Join-Path $OutDir 'failure-desktop.png') $screen
    } catch { Write-Host "failure screenshot also failed: $_" }
    throw
} finally {
    if ($proc -and -not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
    }
}
