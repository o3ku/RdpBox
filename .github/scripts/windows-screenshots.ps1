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
    public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
    [DllImport("user32.dll")]
    public static extern bool MoveWindow(IntPtr hWnd, int x, int y, int w, int h, bool repaint);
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
        @{ name = 'office-pc';   host = '192.168.1.10';  port = 3389;  username = 'alice' }
        @{ name = 'build-box';   host = '192.168.1.20';  port = 3389;  username = 'dev' }
        @{ name = 'nas';         host = 'nas.lan';       port = 3389;  username = 'admin' }
        @{ name = 'cloud-vm';    host = 'vm.example.com'; port = 13389; username = 'ubuntu' }
        @{ name = 'lab-server';  host = '10.10.1.189';   port = 3389;  username = 'administrator' }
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
        $hwnd = [Win32Shot]::FindWindow($null, $Title)
        if ($hwnd -ne [IntPtr]::Zero) { return $hwnd }
        Start-Sleep -Milliseconds 500
    }
    throw "window '$Title' did not appear within ${TimeoutSec}s"
}

$proc = Start-Process -FilePath $ExePath -ArgumentList '--portable' -PassThru
try {
    $main = Wait-Window 'RdpBox'
    # Runner desktops default to 1024x768; size the window to what fits.
    # (Changing the display mode itself is usually rejected on hosted VMs.)
    $screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $w = [Math]::Min(1600, $screen.Width)
    $h = [Math]::Min(1000, $screen.Height)
    [Win32Shot]::MoveWindow($main, 0, 0, $w, $h, $true) | Out-Null
    [Win32Shot]::SetForegroundWindow($main) | Out-Null
    Start-Sleep -Seconds 2
    Save-Screenshot (Join-Path $OutDir 'main-window.png') $screen

    # Ctrl+P is the default "open Connections" shortcut.
    [System.Windows.Forms.SendKeys]::SendWait('^p')
    $dialog = Wait-Window 'Connections' 15
    [Win32Shot]::SetForegroundWindow($dialog) | Out-Null
    Start-Sleep -Seconds 1
    Save-Screenshot (Join-Path $OutDir 'connections-fullscreen.png') $screen

    $rect = New-Object Win32Shot+RECT
    if ([Win32Shot]::GetWindowRect($dialog, [ref]$rect)) {
        $bounds = New-Object System.Drawing.Rectangle $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
        Save-Screenshot (Join-Path $OutDir 'connections-dialog.png') $bounds
    }
} finally {
    if ($proc -and -not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
    }
}
