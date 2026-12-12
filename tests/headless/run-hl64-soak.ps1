param(
    [Parameter(Mandatory)][string]$Rom,
    [Parameter(Mandatory)][string]$Data,
    [string]$Harness="$PSScriptRoot/build/core-probe.exe",
    [string]$Output="$PSScriptRoot/hl64-soak-$([DateTime]::Now.ToString('yyyyMMdd-HHmmss'))",
    [int]$Seconds=900,
    [int[]]$Modes=@(8,64)
)
$ErrorActionPreference='Stop'
$romPath=(Resolve-Path -LiteralPath $Rom).Path
$dataPath=(Resolve-Path -LiteralPath $Data).Path
$harnessPath=(Resolve-Path -LiteralPath $Harness).Path
New-Item -ItemType Directory -Path $Output -Force | Out-Null
$outputPath=(Resolve-Path -LiteralPath $Output).Path
$jobs=@()
$oldEnv=@{}
foreach($key in 'S64_PROBE_SOAK','S64_PROBE_RSP_ONLY','S64_PROBE_AUTO_INPUT','S64_PROBE_TESTS','S64_PROBE_DUMP'){
    $oldEnv[$key]=[Environment]::GetEnvironmentVariable($key,'Process')
    [Environment]::SetEnvironmentVariable($key,$null,'Process')
}
try {
    $env:S64_PROBE_SOAK='1'
    $env:S64_PROBE_RSP_ONLY='1'
    $env:S64_PROBE_AUTO_INPUT='1'
    foreach($mode in $Modes){
        $config=Join-Path $outputPath "config-$mode"
        $stdout=Join-Path $outputPath "mode-$mode.log"
        $stderr=Join-Path $outputPath "mode-$mode.stderr.log"
        $args=@(('"'+$romPath+'"'),('"'+$dataPath+'"'),('"'+$config+'"'),"$Seconds","$mode")
        $process=Start-Process -FilePath $harnessPath -ArgumentList $args -WindowStyle Hidden -WorkingDirectory (Split-Path $harnessPath) -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
        $jobs+=[pscustomobject]@{Mode=$mode;Process=$process;Log=$stdout;ErrorLog=$stderr}
        Write-Output "Started mode=$mode PID=$($process.Id) target=$Seconds seconds"
    }
} finally {
    foreach($key in $oldEnv.Keys){[Environment]::SetEnvironmentVariable($key,$oldEnv[$key],'Process')}
}
do {
    $running=$false
    foreach($job in $jobs){
        $job.Process.Refresh()
        if(-not $job.Process.HasExited){
            $running=$true
            $p=$job.Process
            [pscustomobject]@{
                UTC=[DateTime]::UtcNow.ToString('o');Mode=$job.Mode;PID=$p.Id
                WallSeconds=[Math]::Round(((Get-Date)-$p.StartTime).TotalSeconds,1)
                CPUSeconds=[Math]::Round($p.TotalProcessorTime.TotalSeconds,1)
                WorkingSetMiB=[Math]::Round($p.WorkingSet64/1MB,1)
                PrivateMiB=[Math]::Round($p.PrivateMemorySize64/1MB,1)
                Handles=$p.HandleCount;Threads=$p.Threads.Count;MainWindow=$p.MainWindowHandle.ToInt64()
            } | Export-Csv (Join-Path $outputPath 'resources.csv') -Append -NoTypeInformation
        }
    }
    if($running){Start-Sleep -Seconds 10}
} while($running)
$failed=$false
foreach($job in $jobs){
    $job.Process.WaitForExit()
    Write-Output "Mode=$($job.Mode) exit=$($job.Process.ExitCode)"
    Get-Content -LiteralPath $job.Log -Tail 4
    if($job.Process.ExitCode -ne 0){$failed=$true}
}
if($failed){exit 1}

