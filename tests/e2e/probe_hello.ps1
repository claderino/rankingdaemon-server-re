$d = "C:\serverside_re\ranking\tests\e2e\myrun"
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out2.txt" -RedirectStandardError "$d\err2.txt" -PassThru -WindowStyle Hidden
Start-Sleep -Seconds 8
$p.Refresh(); "alive=$(-not $p.HasExited)"
foreach ($port in 22601, 22602, 32600) {
  $t = New-Object System.Net.Sockets.TcpClient
  try { $t.Connect("127.0.0.1", $port); "port $port OPEN"; $t.Close() } catch { "port $port closed" }
}
# send a raw game hello: cmd 1 "hhh" version 6 cluster 7801  -> [u16 len=8][01 00][06 00][81 1E]
$t = New-Object System.Net.Sockets.TcpClient
$t.Connect("127.0.0.1", 22601)
$s = $t.GetStream()
$hello = [byte[]](8,0, 1,0, 6,0, 0xF1,0x1E)   # len=8, cmd=1, version=6, clusterId=7801 (0x1E7F? no: 7801 = 0x1E79)
$hello = [byte[]](8,0, 1,0, 6,0, 0x79,0x1E)   # 7801 = 0x1E79
$s.Write($hello, 0, $hello.Length)
$s.Flush()
Start-Sleep -Milliseconds 1500
$buf = New-Object byte[] 64
$n = 0
if ($s.DataAvailable) { $n = $s.Read($buf, 0, 64) }
"reply bytes: $n"; if ($n -gt 0) { $buf[0..($n-1)] | ForEach-Object { "{0:X2} " -f $_ } }
$t.Close()
Start-Sleep -Seconds 2
"=== err2 tail ==="; Get-Content "$d\err2.txt" -ErrorAction SilentlyContinue | Select-Object -Last 14
"=== logs ==="; Get-ChildItem "$d\log" -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { "{0,8}  {1}" -f $_.Length, $_.FullName.Substring($d.Length+1) }
$n = Get-ChildItem "$d\log" -Filter '*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($n) { "=== $($n.Name) tail ==="; [System.IO.File]::ReadAllLines($n.FullName) | Select-Object -Last 22 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
