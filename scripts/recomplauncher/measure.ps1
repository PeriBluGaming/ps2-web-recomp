# Runs a command and samples the summed and largest working set of compiler/linker processes.
# Usage: measure.ps1 -Exe <path> -CmdArgs <string> -Log <file>
param([string]$Exe, [string]$CmdArgs, [string]$Log, [string]$WorkDir = (Get-Location).Path,
      [string[]]$Names = @('clang', 'clang++', 'lld-link', 'lld', 'ninja', 'cmake', 'eerecomp', 'vurecomp', 'ps2setup'))
$names = $Names
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $Exe -ArgumentList $CmdArgs -WorkingDirectory $WorkDir -RedirectStandardOutput $Log -RedirectStandardError "$Log.err" -PassThru -NoNewWindow
if (-not $p) { "start failed"; exit 1 }
$peakSum = 0; $peakOne = 0; $peakProcs = 0
while (-not $p.HasExited) {
    $procs = Get-Process -Name $names -ErrorAction SilentlyContinue
    if ($procs) {
        $sum = ($procs | Measure-Object WorkingSet64 -Sum).Sum
        $one = ($procs | Measure-Object WorkingSet64 -Maximum).Maximum
        if ($sum -gt $peakSum) { $peakSum = $sum }
        if ($one -gt $peakOne) { $peakOne = $one }
        if ($procs.Count -gt $peakProcs) { $peakProcs = $procs.Count }
    }
    Start-Sleep -Milliseconds 250
}
$p.WaitForExit()
$sw.Stop()
"exit={0} seconds={1:N1} peak_sum_MB={2:N0} peak_single_MB={3:N0} peak_procs={4}" -f $p.ExitCode, $sw.Elapsed.TotalSeconds, ($peakSum/1MB), ($peakOne/1MB), $peakProcs
