# End-to-end test for the reconstructed RankingDaemon.
# Uses RankingDB_RE only and isolated ports 22601/22602/32600.
$ErrorActionPreference = "Stop"

$root = Split-Path (Split-Path $PSScriptRoot) -Parent
$e2eDir = $PSScriptRoot
$runDir = Join-Path $e2eDir "run"
$configDir = Join-Path $runDir "config"
$dataDir = Join-Path $runDir "data"
$logDir = Join-Path $runDir "log"
$transactionDir = Join-Path $runDir "transaction"
$configFile = Join-Path $runDir "rankingd.config.xml"
$daemonDir = Join-Path $root "RankingDaemon"
$daemonBuild = Join-Path $daemonDir "build.bat"
$daemonBuildDir = Join-Path $daemonDir "build"
$daemonExe = Join-Path $daemonBuildDir "RankingDaemon.exe"
$xmlDll = Join-Path $root "XmlReader_sv64\build\XmlReader_sv64.dll"
$compileScript = Join-Path $root "analysis\cl.ps1"
$clientExe = Join-Path $root "analysis\objs\e2e_client.exe"
$seedSql = Join-Path $e2eDir "seed_test_db.sql"
$certFile = Join-Path $e2eDir "cert-test.cfg"
$resultFile = Join-Path $root "analysis\e2e_result.md"
$stdoutFile = Join-Path $runDir "daemon.stdout.log"
$stderrFile = Join-Path $runDir "daemon.stderr.log"

$gamePort = 22601
$infoPort = 22602
$managePort = 32600
$daemon = $null
$selftestExit = -1
$selftestOutput = @()
$clientExit = -1
$clientOutput = @()
$failure = ""

function Get-Tail([string]$path, [int]$lines) {
    if (Test-Path -LiteralPath $path) {
        return @(Get-Content -LiteralPath $path -Tail $lines)
    }
    return @()
}

function Test-TcpPort([int]$port) {
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $task = $client.ConnectAsync("127.0.0.1", $port)
        return ($task.Wait(250) -and $client.Connected)
    } catch {
        return $false
    } finally {
        $client.Close()
    }
}

function Wait-TestPortsFree {
    $deadline = (Get-Date).AddSeconds(120)
    $quietChecks = 0
    while ((Get-Date) -lt $deadline) {
        $testDaemon = Get-CimInstance Win32_Process -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like "RankingDaemon*" -and
                ($_.ExecutablePath -like "$root\*" -or $_.CommandLine -like "*$root\*") }
        $busy = ($null -ne $testDaemon) -or (Test-TcpPort $gamePort) -or
            (Test-TcpPort $infoPort) -or (Test-TcpPort $managePort)
        if ($busy) {
            $quietChecks = 0
            Write-Host "[e2e] waiting for test ports to be released"
        } else {
            $quietChecks++
            if ($quietChecks -ge 40) { return }
        }
        Start-Sleep -Milliseconds 250
    }
    throw "timed out waiting for test ports 22601/22602/32600 to be released"
}

try {
    Wait-TestPortsFree
    $cert = (Get-Content -LiteralPath $certFile -Raw).Trim()
    if ($cert -notmatch "DATABASE\s*=\s*RankingDB_RE") {
        throw "cert-test.cfg must name DATABASE=RankingDB_RE"
    }
    if ($cert -match "DATABASE\s*=\s*RankingDB(?!_RE)") {
        throw "refusing to use a production database"
    }

    if (Test-Path -LiteralPath $runDir) {
        Remove-Item -LiteralPath $runDir -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path $configDir, $dataDir, $logDir, $transactionDir | Out-Null

    Write-Host "[e2e] reseeding RankingDB_RE"
    & sqlcmd -S "localhost\SQLEXPRESS" -E -b -i $seedSql 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "sqlcmd reseed failed with exit code $LASTEXITCODE"
    }

    Write-Host "[e2e] rebuilding RankingDaemon"
    Push-Location -LiteralPath $daemonDir
    try {
        & cmd.exe /c $daemonBuild 2>&1 | Out-Host
        $buildExit = $LASTEXITCODE
    } finally {
        Pop-Location
    }
    if ($buildExit -ne 0) {
        throw "RankingDaemon build failed with exit code $buildExit"
    }
    if (-not (Test-Path -LiteralPath $daemonExe)) {
        throw "RankingDaemon executable is missing: $daemonExe"
    }
    if (-not (Test-Path -LiteralPath $xmlDll)) {
        throw "XmlReader_sv64.dll is missing: $xmlDll"
    }
    Copy-Item -LiteralPath $xmlDll -Destination (Join-Path $daemonBuildDir "XmlReader_sv64.dll") -Force

    Copy-Item -LiteralPath (Join-Path $daemonDir "config\game-list.config.xml") -Destination $configDir -Force
    Copy-Item -LiteralPath (Join-Path $daemonDir "config\infogate-list.config.xml") -Destination $configDir -Force
    Copy-Item -LiteralPath (Join-Path $daemonDir "data\RankingRewardGroupData.xml") -Destination $dataDir -Force
    Copy-Item -LiteralPath $certFile -Destination (Join-Path $runDir "cert-test.cfg") -Force

    $escapedRun = [System.Security.SecurityElement]::Escape($runDir)
    $configText = @"
<?xml version='1.0' encoding='utf-8'?>
<config module='rankingd'>
  <option name='root-path' value='$escapedRun\'/>
  <option name='data-path' value='$escapedRun\data'/>
  <option name='log-path' value='$escapedRun\log\'/>
  <option name='config-path' value='$escapedRun\config\'/>
  <option name='transaction-log-path' value='$escapedRun\transaction\'/>
  <option name='cert-file' value='cert-test.cfg'/>
  <option name='worker-thread' value='4'/>
  <option name='max-world' value='64'/>
  <option name='dump-type' value='0'/>
  <option name='timer-interval' value='1000'/>
  <option name='timer-max-time' value='30'/>
  <option name='world-listen-port' value='$gamePort'/>
  <option name='infogate-listen-port' value='$infoPort'/>
  <option name='manage-listen-port' value='$managePort'/>
  <option name='service-world-id' value='10090'/>
  <option name='max-ranking-list-count-per-contents' value='10'/>
  <option name='max-ranking-count' value='10000'/>
  <option name='max-search-count-one-time' value='1000'/>
  <option name='skip-list-ex-max-level' value='15'/>
  <option name='skip-list-ex-prob' value='36'/>
  <option name='skip-list-ex-max-node-count' value='10000'/>
  <option name='pc-list-hash-count' value='10'/>
  <option name='ranking-list-update-period' value='600000'/>
  <option name='accumulate-season-interim-score-period' value='600'/>
</config>
"@
    Set-Content -LiteralPath $configFile -Value $configText -Encoding ASCII

    Write-Host "[e2e] compiling e2e_client"
    & powershell -NoProfile -ExecutionPolicy Bypass -File $compileScript -Out "e2e_client.exe" `
        -ObjDir (Join-Path $root "analysis\objs") -L ws2_32.lib `
        (Join-Path $e2eDir "e2e_client.cpp") `
        (Join-Path $root "RankingDaemon\src\BloodLib\PacketFormat.cpp") `
        (Join-Path $root "RankingDaemon\src\BloodLib\Log.cpp") `
        (Join-Path $root "RankingDaemon\src\BloodLib\RefCntObject.cpp")
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $clientExe)) {
        throw "e2e client build failed"
    }

    Write-Host "[e2e] running client selftest"
    $selftestOutput = @(& $clientExe --selftest 2>&1)
    $selftestExit = $LASTEXITCODE
    $selftestOutput | ForEach-Object { Write-Host "$_" }
    if ($selftestExit -ne 0) {
        throw "e2e client selftest exited with code $selftestExit"
    }

    Wait-TestPortsFree
    Write-Host "[e2e] starting RankingDaemon on $gamePort/$infoPort/$managePort"
    Add-Type -Namespace E2EConsole -Name Native -MemberDefinition @'
[DllImport("kernel32.dll")] public static extern IntPtr GetConsoleWindow();
[DllImport("kernel32.dll")] public static extern bool FreeConsole();
[DllImport("kernel32.dll")] public static extern bool AllocConsole();
'@
    if ([E2EConsole.Native]::GetConsoleWindow() -eq [IntPtr]::Zero) {
        [E2EConsole.Native]::FreeConsole() | Out-Null
        if (-not [E2EConsole.Native]::AllocConsole()) { throw "AllocConsole failed" }
    }
    $daemon = Start-Process -FilePath $daemonExe `
        -ArgumentList @("--text", "--conf=$configFile") `
        -WorkingDirectory $runDir -NoNewWindow -PassThru `
        -RedirectStandardOutput $stdoutFile -RedirectStandardError $stderrFile

    $deadline = (Get-Date).AddSeconds(60)
    $ready = $false
    while ((Get-Date) -lt $deadline) {
        $daemon.Refresh()
        if ($daemon.HasExited) {
            throw "RankingDaemon exited early with code $($daemon.ExitCode)"
        }
        if ((Test-TcpPort $gamePort) -and (Test-TcpPort $infoPort) -and (Test-TcpPort $managePort)) {
            $ready = $true
            break
        }
        Start-Sleep -Milliseconds 250
    }
    if (-not $ready) {
        throw "Timed out waiting for RankingDaemon test ports"
    }

    Write-Host "[e2e] running wire client"
    $clientOutput = @(& $clientExe $gamePort $infoPort $managePort --expect-db 2>&1)
    $clientExit = $LASTEXITCODE
    $clientOutput | ForEach-Object { Write-Host "$_" }
    if ($clientExit -ne 0) {
        $failure = "e2e client exited with code $clientExit"
    }
} catch {
    $failure = $_.Exception.Message
    Write-Host "[e2e] ERROR: $failure"
} finally {
    if ($null -ne $daemon) {
        $daemon.Refresh()
        if (-not $daemon.HasExited) {
            Stop-Process -Id $daemon.Id -Force -ErrorAction SilentlyContinue
        }
        try { $daemon.WaitForExit(10000) | Out-Null } catch { }
    }
}

function Remove-Nuls([string[]]$lines) {
    if ($null -eq $lines) { return @() }
    return @($lines | ForEach-Object {
        if ($null -ne $_) { $_.Replace([string][char]0, "") }
    })
}

$daemonLog = Get-ChildItem -LiteralPath $logDir -Filter "*.log" -File -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
$logTail = if ($null -ne $daemonLog) { Remove-Nuls (Get-Tail $daemonLog.FullName 160) } else { @() }
$stdoutTail = Remove-Nuls (Get-Tail $stdoutFile 100)
$stderrTail = Remove-Nuls (Get-Tail $stderrFile 100)
$clientOutput = Remove-Nuls $clientOutput
$selftestOutput = Remove-Nuls $selftestOutput
Write-Host "[e2e] daemon log tail"
$logTail | ForEach-Object { Write-Host "$_" }

$verdict = if ([string]::IsNullOrEmpty($failure) -and $clientExit -eq 0) { "PASS" } else { "FAIL" }
$result = New-Object System.Collections.Generic.List[string]
$result.Add("# RankingDaemon E2E Result")
$result.Add("")
$result.Add("- Verdict: $verdict")
$result.Add("- Client exit: $clientExit")
$result.Add("- Ports: $gamePort/$infoPort/$managePort")
$result.Add("- Database: RankingDB_RE")
$result.Add("- Selftest exit: $selftestExit")
$result.Add("- Run directory: $runDir")
if ($failure) { $result.Add("- Failure: $failure") }
$result.Add("")
$result.Add("## Selftest output")
$result.Add("")
$result.Add('```text')
if ($selftestOutput.Count -gt 0) { $result.AddRange([string[]]$selftestOutput) } else { $result.Add("(no selftest output)") }
$result.Add('```')
$result.Add("")
$result.Add("## Client output")
$result.Add("")
$result.Add('```text')
if ($clientOutput.Count -gt 0) { $result.AddRange([string[]]$clientOutput) } else { $result.Add("(no client output)") }
$result.Add('```')
$result.Add("")
$result.Add("## Daemon log tail")
$result.Add("")
$result.Add('```text')
if ($logTail.Count -gt 0) { $result.AddRange([string[]]$logTail) } else { $result.Add("(no daemon log file)") }
$result.Add('```')
$result.Add("")
$result.Add("## Daemon stdout tail")
$result.Add("")
$result.Add('```text')
if ($stdoutTail.Count -gt 0) { $result.AddRange([string[]]$stdoutTail) } else { $result.Add("(empty)") }
$result.Add('```')
$result.Add("")
$result.Add("## Daemon stderr tail")
$result.Add("")
$result.Add('```text')
if ($stderrTail.Count -gt 0) { $result.AddRange([string[]]$stderrTail) } else { $result.Add("(empty)") }
$result.Add('```')
Set-Content -LiteralPath $resultFile -Value $result -Encoding ASCII

Write-Host "[e2e] verdict: $verdict"
Write-Host "[e2e] result: $resultFile"
if ($verdict -eq "PASS") { exit 0 }
exit 1
