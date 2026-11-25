$d = "C:\serverside_re\ranking\tests\e2e\myrun"
# daemon is already running in $d (from myrun_setup); verify ports
foreach ($port in 22601, 22602, 32600) {
  $t = New-Object System.Net.Sockets.TcpClient
  try { $t.Connect("127.0.0.1", $port); "port $port OPEN"; $t.Close() } catch { "port $port CLOSED" }
}
$client = "C:\serverside_re\ranking\tests\e2e\e2e_client.exe"
if (-not (Test-Path $client)) {
  & powershell -NoProfile -ExecutionPolicy Bypass -File "C:\serverside_re\ranking\analysis\cl.ps1" -Out e2e_client.exe `
    "C:\serverside_re\ranking\tests\e2e\e2e_client.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\PacketFormat.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\Log.cpp" `
    "C:\serverside_re\ranking\RankingDaemon\src\BloodLib\RefCntObject.cpp" `
    -L ws2_32.lib -L odbc32.lib -L odbccp32.lib
  $client = "C:\serverside_re\ranking\analysis\objs\e2e_client.exe"
}
& $client 22601 22602 32600 --expect-db 2>&1 | Out-File "$d\client_out.txt" -Encoding ASCII
"client exit: $LASTEXITCODE"
Get-Content "$d\client_out.txt" | Select-Object -First 60
