$d = "C:\serverside_re\ranking\tests\e2e\final"
$bt = "C:\serverside_re\ranking\RankingDaemon\build"
$xml = "C:\serverside_re\ranking\XmlReader_sv64\build"
Remove-Item $d -Recurse -Force -ErrorAction SilentlyContinue
foreach ($dir in @("$d", "$d\config", "$d\data", "$d\log", "$d\transaction")) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
Copy-Item "$bt\RankingDaemon.exe" "$d\RankingDaemon.exe" -Force
Copy-Item "$xml\XmlReader_sv64.dll" "$d\XmlReader_sv64.dll" -Force
Copy-Item "C:\serverside_re\ranking\tests\e2e\cert-test.cfg" "$d\cert-test.cfg" -Force
Copy-Item "C:\serverside_re\ranking\RankingDaemon\config\game-list.config.xml" "$d\config\" -Force
Copy-Item "C:\serverside_re\ranking\RankingDaemon\config\infogate-list.config.xml" "$d\config\" -Force
Copy-Item "C:\serverside_re\ranking\RankingDaemon\data\RankingRewardGroupData.xml" "$d\data\" -Force
$run = $d
@"
<?xml version='1.0' encoding='utf-8'?>
<config module='rankingd'>
  <option name='root-path' value='$run\'/>
  <option name='data-path' value='$run\data'/>
  <option name='log-path' value='$run\log\'/>
  <option name='config-path' value='$run\config\'/>
  <option name='transaction-log-path' value='$run\transaction\'/>
  <option name='cert-file' value='$run\cert-test.cfg'/>
  <option name='worker-thread' value='1'/>
  <option name='max-world' value='64'/>
  <option name='dump-type' value='0'/>
  <option name='timer-interval' value='1000'/>
  <option name='timer-max-time' value='30'/>
  <option name='world-listen-port' value='22601'/>
  <option name='infogate-listen-port' value='22602'/>
  <option name='manage-listen-port' value='32600'/>
  <option name='service-world-id' value='10090'/>
  <option name='max-ranking-list-count-per-contents' value='10'/>
  <option name='max-ranking-count' value='10000'/>
  <option name='max-search-count-one-time' value='1000'/>
  <option name='skip-list-ex-max-level' value='15'/>
  <option name='skip-list-ex-prob' value='25'/>
  <option name='skip-list-ex-max-node-count' value='10000'/>
  <option name='pc-list-hash-count' value='10'/>
  <option name='ranking-list-update-period' value='600000'/>
  <option name='accumulate-season-interim-score-period' value='600'/>
</config>
"@ | Set-Content -Path "$d\rankingd.config.xml" -Encoding ASCII
# reseed DB
sqlcmd -S "localhost\SQLEXPRESS" -E -i "C:\serverside_re\ranking\tests\e2e\seed_test_db.sql" -W | Select-Object -Last 3
# build client
& powershell -NoProfile -ExecutionPolicy Bypass -File "C:\serverside_re\ranking\analysis\cl.ps1" -Out e2e_client.exe `
  "C:\serverside_re\ranking\tests\e2e\e2e_client.cpp" `
  "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\PacketFormat.cpp" `
  "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\Log.cpp" `
  "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\RefCntObject.cpp" `
  -L ws2_32.lib -L odbc32.lib -L odbccp32.lib 2>&1 | Select-String -Pattern "error|LNK" | Select-Object -First 3
Copy-Item "C:\serverside_re\ranking\analysis\objs\e2e_client.exe" "$d\e2e_client.exe" -Force
# start daemon
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out.txt" -RedirectStandardError "$d\err.txt" -PassThru -WindowStyle Hidden
$ready = $false
$sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt 25) {
  $ok = $true
  foreach ($port in 22601, 22602, 32600) {
    $t = New-Object System.Net.Sockets.TcpClient
    try { $t.Connect("127.0.0.1", $port); $t.Close() } catch { $ok = $false }
  }
  if ($ok) { $ready = $true; break }
  Start-Sleep -Milliseconds 400
}
"ports ready=$ready after $($sw.Elapsed.TotalSeconds)s"
if ($ready) {
  & "$d\e2e_client.exe" 22601 22602 32600 --expect-db > "$d\client_out.txt" 2>&1
  "client exit: $LASTEXITCODE"
  Get-Content "$d\client_out.txt"
} else {
  "daemon never ready"; Get-Content "$d\err.txt" | Select-Object -Last 15
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
"=== daemon log tail ==="
$n = Get-ChildItem "$d\log" -Filter '*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($n) { [System.IO.File]::ReadAllLines($n.FullName) | Select-Object -Last 25 }
