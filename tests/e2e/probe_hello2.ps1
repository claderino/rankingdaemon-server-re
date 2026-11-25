$d = "C:\serverside_re\ranking\tests\e2e\myrun"
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out3.txt" -RedirectStandardError "$d\err3.txt" -PassThru -WindowStyle Hidden
Start-Sleep -Seconds 8
$p.Refresh(); "alive=$(-not $p.HasExited)"
function SendPkt($port, [byte[]]$pkt) {
  $t = New-Object System.Net.Sockets.TcpClient
  $t.Connect("127.0.0.1", $port)
  $t.ReceiveTimeout = 3000
  $s = $t.GetStream()
  $s.Write($pkt, 0, $pkt.Length)
  $s.Flush()
  $all = New-Object System.Collections.Generic.List[byte]
  $buf = New-Object byte[] 4096
  $sw = [Diagnostics.Stopwatch]::StartNew()
  while ($sw.Elapsed.TotalMilliseconds -lt 3000) {
    if ($s.DataAvailable) { $n = $s.Read($buf, 0, 4096); for ($i=0;$i -lt $n;$i++) { $all.Add($buf[$i]) } }
    if ($all.Count -ge 2) { $len = $all[0] + $all[1]*256; if ($all.Count -ge $len) { break } }
    Start-Sleep -Milliseconds 50
  }
  $t.Close()
  return $all.ToArray()
}
# game hello: len=8 cmd=1 version=6 clusterId=7801(0x1E79)
$r = SendPkt 22601 ([byte[]](8,0, 1,0, 6,0, 0x79,0x1E))
"game hello reply ($($r.Length) bytes): $($r | ForEach-Object { '{0:X2}' -f $_ } | Out-String)"
# ping on same port needs authed session; new conn: cmd 3 ping pre-auth should be dropped (no reply)
$r2 = SendPkt 22601 ([byte[]](12,0, 3,0, 42,0,0,0,0,0,0,0, 0x79,0x1E))
"pre-auth ping reply ($($r2.Length) bytes)"
# infogate hello: len=10 cmd=1 ver=4 wid=10080(0x2760) port=22100(0x56C4)
$r3 = SendPkt 22602 ([byte[]](10,0, 1,0, 4,0, 0x60,0x27, 0xC4,0x56))
"infogate hello reply ($($r3.Length) bytes): $($r3 | ForEach-Object { '{0:X2}' -f $_ } | Out-String)"
# manage hello: len=8 cmd=1 wid=10090(0x276A) ver=1
$r4 = SendPkt 32600 ([byte[]](8,0, 1,0, 0x6A,0x27, 1,0))
"manage hello reply ($($r4.Length) bytes): $($r4 | ForEach-Object { '{0:X2}' -f $_ } | Out-String)"
"=== err3 tail ==="; Get-Content "$d\err3.txt" -ErrorAction SilentlyContinue | Select-Object -Last 10
$n = Get-ChildItem "$d\log" -Filter '*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($n) { "=== $($n.Name) tail ==="; [System.IO.File]::ReadAllLines($n.FullName) | Select-Object -Last 20 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
