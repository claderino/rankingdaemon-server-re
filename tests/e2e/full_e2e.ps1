$d = "C:\serverside_re\ranking\tests\e2e\myrun"
# assumes myrun_setup.ps1 already prepared $d and copied the exe/dll/config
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
$client = "C:\serverside_re\ranking\analysis\objs\e2e_client.exe"
if (-not (Test-Path $client)) {
  & powershell -NoProfile -ExecutionPolicy Bypass -File "C:\serverside_re\ranking\analysis\cl.ps1" -Out e2e_client.exe `
    "C:\serverside_re\ranking\tests\e2e\e2e_client.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\PacketFormat.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\Log.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\RefCntObject.cpp" `
    -L ws2_32.lib -L odbc32.lib -L odbccp32.lib | Out-Null
  $client = "C:\serverside_re\ranking\analysis\objs\e2e_client.exe"
}
if ($ready) {
  & $client 22601 22602 32600 --expect-db > "$d\client_out.txt" 2>&1
  "client exit: $LASTEXITCODE"
  Get-Content "$d\client_out.txt"
} else {
  "daemon never opened ports; err:"
  Get-Content "$d\err.txt"
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
"=== daemon log tail ==="
$n = Get-ChildItem "$d\log" -Filter '*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($n) { [System.IO.File]::ReadAllLines($n.FullName) | Select-Object -Last 25 }
