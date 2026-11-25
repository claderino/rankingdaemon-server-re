$d = "C:\serverside_re\ranking\tests\e2e\myrun"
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
  <option name='worker-thread' value='4'/>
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
  <option name='ranking-list-update-period' value='1000'/>
  <option name='accumulate-season-interim-score-period' value='600'/>
</config>
"@ | Set-Content -Path "$d\rankingd.config.xml" -Encoding ASCII
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out.txt" -RedirectStandardError "$d\err.txt" -PassThru -WindowStyle Hidden
$sw = [Diagnostics.Stopwatch]::StartNew()
while (-not $p.HasExited -and $sw.Elapsed.TotalSeconds -lt 30) {
  foreach ($port in 22601, 22602, 32600) {
    $t = New-Object System.Net.Sockets.TcpClient
    try { $t.Connect("127.0.0.1", $port); "port $port OPEN at $($sw.Elapsed.TotalSeconds)s"; $t.Close(); break } catch {}
  }
  Start-Sleep -Milliseconds 500
}
"exited=$($p.HasExited) after $($sw.Elapsed.TotalSeconds)s"
foreach ($port in 22601, 22602, 32600) {
  $t = New-Object System.Net.Sockets.TcpClient
  try { $t.Connect("127.0.0.1", $port); "port $port OPEN"; $t.Close() } catch { "port $port closed" }
}
"=== err ==="; Get-Content "$d\err.txt" -ErrorAction SilentlyContinue
"=== out ==="; Get-Content "$d\out.txt" -ErrorAction SilentlyContinue | Select-Object -First 20
"=== logs ==="; Get-ChildItem "$d\log" -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { "{0,8}  {1}" -f $_.Length, $_.FullName.Substring($d.Length+1) }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "stopped" }
