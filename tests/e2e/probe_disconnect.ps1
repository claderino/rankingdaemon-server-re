$d = "C:\serverside_re\ranking\tests\e2e\final"
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out5.txt" -RedirectStandardError "$d\err5.txt" -PassThru -WindowStyle Hidden
Start-Sleep -Seconds 6
for ($i = 1; $i -le 8; $i++) {
  $t = New-Object System.Net.Sockets.TcpClient
  try {
    $t.Connect("127.0.0.1", 22601)
    $s = $t.GetStream()
    $hello = [byte[]](8,0, 1,0, 6,0, 0x79,0x1E)
    $s.Write($hello, 0, 8)
    $s.Flush()
    $buf = New-Object byte[] 4096
    $s.ReadTimeout = 2000
    try { $n = $s.Read($buf, 0, 4096); "conn $i reply $n bytes" } catch { "conn $i no reply" }
    $t.Close()
  } catch { "conn $i failed: $($_.Exception.Message)" }
  Start-Sleep -Milliseconds 300
  $p.Refresh()
  if ($p.HasExited) { "DAEMON DIED after conn $i"; break }
}
$p.Refresh(); "daemon alive at end=$(-not $p.HasExited)"
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
