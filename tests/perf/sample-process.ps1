# Run from a second PowerShell after the workload has warmed up.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][int]$ProcessId,
    [Parameter(Mandatory)][string]$Csv,
    [ValidateRange(1, 3600)][int]$Samples = 60
)
$ErrorActionPreference = 'Stop'
$p = Get-Process -Id $ProcessId
try {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $lastCpu = $p.TotalProcessorTime.TotalSeconds
    $lastTime = $clock.Elapsed.TotalSeconds
    $rows = for ($i = 0; $i -lt $Samples; $i++) {
        Start-Sleep -Seconds 1
        $p.Refresh()
        if ($p.HasExited) { throw "Target exited during sampling" }
        $cpu = $p.TotalProcessorTime.TotalSeconds
        $time = $clock.Elapsed.TotalSeconds
        [pscustomobject]@{
            elapsed_s = $time
            cpu_pct_one_core = 100 * ($cpu - $lastCpu) / ($time - $lastTime)
            private_bytes = $p.PrivateMemorySize64
            working_set_bytes = $p.WorkingSet64
        }
        $lastCpu = $cpu
        $lastTime = $time
    }
    $rows | Export-Csv -LiteralPath $Csv -NoTypeInformation -NoClobber
} finally {
    $p.Dispose()
}
