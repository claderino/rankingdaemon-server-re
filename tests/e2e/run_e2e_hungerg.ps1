[CmdletBinding()]
param([switch]$SkipBuild, [switch]$SkipSeed)

$ErrorActionPreference = 'Stop'
$root = 'C:\serverside_re\ranking'
$daemon = Join-Path $root 'RankingDaemon'
$e2e = Join-Path $root 'tests\e2e'
$run = Join-Path $e2e 'run_hungerg'
$build = Join-Path $daemon 'build'
$config = Join-Path $run 'rankingd.config.xml'
$client = Join-Path $e2e 'e2e_client.exe'
$ports = @(22601, 22602, 32600)

if ($ports | Where-Object { @(22501, 22502, 32500) -contains $_ }) { throw 'Refusing a production port.' }
if (Test-Path -LiteralPath $run) { Remove-Item -LiteralPath $run -Recurse -Force }
New-Item -ItemType Directory -Force -Path $run | Out-Null

if (-not $SkipBuild) {
    Write-Host '== BUILD =='
    & cmd.exe /c "`"$daemon\build.bat`" > `"$run\build.txt`" 2>&1"
    $buildExit = $LASTEXITCODE
    Get-Content -LiteralPath (Join-Path $run 'build.txt') -Tail 12
    if ($buildExit -ne 0) { throw "build.bat failed with exit code $buildExit" }
    if (-not (Select-String -Path (Join-Path $run 'build.txt') -Pattern 'BUILD OK' -Quiet)) {
        throw 'build.bat did not report BUILD OK.'
    }
}

if (-not $SkipSeed) {
    Write-Host '== RESEED RankingDB_RE =='
    & sqlcmd.exe -S 'localhost\SQLEXPRESS' -E -d RankingDB_RE -b -i (Join-Path $e2e 'seed_test_db.sql') 2>&1 |
        Tee-Object -FilePath (Join-Path $run 'seed.txt')
    if ($LASTEXITCODE -ne 0) { throw "sqlcmd failed with exit code $LASTEXITCODE" }
    if (-not (Select-String -Path (Join-Path $run 'seed.txt') -Pattern 'RankingDB_RE' -Quiet)) {
        throw 'Reseed output did not confirm RankingDB_RE.'
    }
}

$runConfig = Join-Path $run 'config'
$runData = Join-Path $run 'data'
$runLog = Join-Path $run 'log'
$runTransaction = Join-Path $run 'transaction'
New-Item -ItemType Directory -Force -Path $runConfig, $runData, $runLog, $runTransaction | Out-Null
Copy-Item -LiteralPath (Join-Path $daemon 'config\rankingd.config.xml') -Destination $config
Copy-Item -LiteralPath (Join-Path $daemon 'config\game-list.config.xml') -Destination $runConfig
Copy-Item -LiteralPath (Join-Path $daemon 'config\infogate-list.config.xml') -Destination $runConfig
Copy-Item -LiteralPath (Join-Path $daemon 'data\RankingRewardGroupData.xml') -Destination $runData
Copy-Item -LiteralPath (Join-Path $build 'RankingDaemon.exe') -Destination $run
Copy-Item -LiteralPath (Join-Path $e2e 'RankingDaemon_e2e.exe') -Destination (Join-Path $run 'RankingDaemon_hungerg.exe') -Force
Copy-Item -LiteralPath (Join-Path $e2e 'RankingDaemon_e2e.pdb') -Destination $run
Copy-Item -LiteralPath (Join-Path $root 'XmlReader_sv64\build\XmlReader_sv64.dll') -Destination $run
Copy-Item -LiteralPath (Join-Path $root 'XmlReader_sv64\build\XmlReader_sv64.dll') -Destination $build

$text = [IO.File]::ReadAllText($config)
function Set-Option([string]$name, [string]$value) {
    $pattern = "(<option name='$([regex]::Escape($name))' value=')[^']*(')"
    $script:text = [regex]::Replace($script:text, $pattern, {
        param($match)
        $match.Groups[1].Value + $value + $match.Groups[2].Value
    })
}
Set-Option 'root-path' ($run + '\')
Set-Option 'data-path' ($runData + '\')
Set-Option 'log-path' ($runLog + '\')
Set-Option 'config-path' ($runConfig + '\')
Set-Option 'transaction-log-path' ($runTransaction + '\')
Set-Option 'cert-file' (Join-Path $e2e 'cert-test.cfg')
Set-Option 'world-listen-port' '22601'
Set-Option 'infogate-listen-port' '22602'
Set-Option 'manage-listen-port' '32600'
# Recovered defaults replace the zero placeholders in the checked-in template.
Set-Option 'worker-thread' '0'
Set-Option 'max-world' '3000'
Set-Option 'dump-type' '1'
Set-Option 'timer-interval' '1000'
Set-Option 'timer-max-time' '30'
Set-Option 'service-world-id' '10090'
Set-Option 'max-ranking-list-count-per-contents' '10'
Set-Option 'max-ranking-count' '1000'
Set-Option 'max-search-count-one-time' '1000'
Set-Option 'pc-list-hash-count' '10'
Set-Option 'ranking-list-update-period' '1000'
Set-Option 'accumulate-season-interim-score-period' '600'
Set-Option 'skip-list-ex-max-level' '11'
Set-Option 'skip-list-ex-prob' '36'
Set-Option 'skip-list-ex-max-node-count' '1000'
[IO.File]::WriteAllText($config, $text, (New-Object Text.UTF8Encoding($false)))
if ($text -match 'D:\\service|D:\\Service|22501|22502|32500') {
    throw 'Generated config still contains a forbidden production path or port.'
}
Write-Host '== CONFIG =='
Select-String -Path $config -Pattern "root-path|data-path|log-path|config-path|transaction-log-path|cert-file|listen-port|update-period" |
    ForEach-Object { $_.Line.Trim() }

Write-Host '== BUILD E2E CLIENT =='
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'analysis\cl.ps1') `
    -Out $client -ObjDir (Join-Path $e2e 'obj_hungerg') -L ws2_32.lib -L odbc32.lib `
    (Join-Path $e2e 'e2e_client_hungerg.cpp') (Join-Path $root 'RankingDaemon\src\BloodLib\PacketFormat.cpp') `
    (Join-Path $e2e 'e2e_log_stub.cpp') 2>&1 | Tee-Object -FilePath (Join-Path $run 'client_build.txt')
if ($LASTEXITCODE -ne 0) { throw "e2e client build failed with exit code $LASTEXITCODE" }

$listeners = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()
foreach ($port in $ports) {
    if ($listeners | Where-Object { $_.Port -eq $port }) { throw "Test port $port is already listening." }
}

$out = Join-Path $run 'out.txt'
$err = Join-Path $run 'err.txt'
$process = $null
$clientExit = 1
try {
    Write-Host '== START DAEMON =='
    $process = Start-Process -FilePath (Join-Path $run 'RankingDaemon_hungerg.exe') `
        -ArgumentList @('--text', "--conf=$config") -WorkingDirectory $run -WindowStyle Hidden `
        -RedirectStandardOutput $out -RedirectStandardError $err -PassThru
    Write-Host "daemon pid: $($process.Id)"

    $ready = $false
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        if ($process.HasExited) { break }
        $all = $true
        foreach ($port in $ports) {
            $probe = New-Object Net.Sockets.TcpClient
            try {
                $task = $probe.ConnectAsync('127.0.0.1', $port)
                if (-not $task.Wait(200)) { $all = $false }
            } catch { $all = $false } finally { $probe.Dispose() }
        }
        if ($all) { $ready = $true; break }
        Start-Sleep -Milliseconds 200
    }
    if (-not $ready) {
        $exitText = if ($process.HasExited) { "exit=$($process.ExitCode)" } else { 'still running' }
        throw "daemon did not open all test ports within 20 seconds ($exitText)."
    }
    $serviceReady = $false
    $readyDeadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $readyDeadline) {
        $process.Refresh()
        if ($process.HasExited) { throw "RankingDaemon exited before Ready with code $($process.ExitCode)." }
        $started = (Test-Path $out) -and (Select-String -Path $out -Pattern '\[rankingd\], start, daemon:' -Quiet)
        $logReady = Get-ChildItem (Join-Path $runLog '*.log') -File -ErrorAction SilentlyContinue |
            Where-Object { Select-String -Path $_.FullName -Pattern 'RankingDaemon::onStart; Ready' -Quiet }
        if ($started -or $logReady) { $serviceReady = $true; break }
        Start-Sleep -Milliseconds 200
    }
    if (-not $serviceReady) { throw 'RankingDaemon listened but did not reach Ready within 20 seconds.' }

    Write-Host '== RUN E2E CLIENT =='
    & $client 22601 22602 32600 --expect-db 2>&1 | Tee-Object -FilePath (Join-Path $run 'client.txt')
    $clientExit = $LASTEXITCODE
} finally {
    if ($process -and -not $process.HasExited) {
        Start-Sleep -Milliseconds 1200
        Stop-Process -Id $process.Id -Force
        $process.WaitForExit(5000) | Out-Null
    }
    Write-Host '== DAEMON STDOUT (tail) =='
    if (Test-Path $out) { Get-Content $out -Tail 20 }
    Write-Host '== DAEMON STDERR (tail) =='
    if (Test-Path $err) { Get-Content $err -Tail 20 }
    $log = Get-ChildItem (Join-Path $runLog '*.log') -File -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($log) {
        Write-Host "== DAEMON LOG TAIL: $($log.FullName) =="
        Get-Content $log.FullName -Tail 40
        Write-Host '== DAEMON LOG ERRORS =='
        $errors = Select-String -Path $log.FullName -Pattern '\(error\)|CRASH|unhandled|exception'
        if ($errors) { $errors | Select-Object -First 80 | ForEach-Object { $_.Line } }
        else { Write-Host 'none' }
    } else {
        Write-Host 'No daemon log file was produced.'
        foreach ($file in @($out, $err)) {
            if (Test-Path $file) {
                Select-String -Path $file -Pattern 'error|failed|CRASH|exception' | Select-Object -First 5 |
                    ForEach-Object { $_.Line }
            }
        }
    }
}
Write-Host "== E2E EXIT: $clientExit =="
exit $clientExit
