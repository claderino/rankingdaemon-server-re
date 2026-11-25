$d = "C:\serverside_re\ranking\tests\e2e\myrun"
Remove-Item "$d\log" -Recurse -Force -ErrorAction SilentlyContinue
$p = Start-Process -FilePath "$d\RankingDaemon.exe" -ArgumentList @("--text", "--conf=$d") -WorkingDirectory $d -RedirectStandardOutput "$d\out4.txt" -RedirectStandardError "$d\err4.txt" -PassThru -WindowStyle Hidden
Start-Sleep -Seconds 8
$t = New-Object System.Net.Sockets.TcpClient
$t.Connect("127.0.0.1", 22601)
$s = $t.GetStream()
$hello = [byte[]](8,0, 1,0, 6,0, 0x79,0x1E)
$s.Write($hello, 0, 8)
Start-Sleep -Milliseconds 2500
$p.Refresh()
"alive after hello=$(-not $p.HasExited)"
Start-Sleep -Seconds 2
$p.Refresh(); "alive later=$(-not $p.HasExited)"
"=== err4 tail ==="; Get-Content "$d\err4.txt" -ErrorAction SilentlyContinue | Select-Object -Last 12
$f = Get-ChildItem "$d\log\fatal" -Filter '*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($f) { "=== fatal $($f.Name) ==="; [System.IO.File]::ReadAllLines($f.FullName) | Select-Object -First 14 }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
