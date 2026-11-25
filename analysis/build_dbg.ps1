# Build a debug daemon with PDB + fixed base for crash analysis.
$msvc = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207"
$sdkv = "10.0.26100.0"
$wininc = "C:\Program Files (x86)\Windows Kits\10\Include\$sdkv"
$root = "C:\serverside_re\ranking"
$objDir = "$root\analysis\objs\dbgfull"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null
$srcs = Get-ChildItem "$root\RankingDaemon\src" -Recurse -Filter *.cpp | ForEach-Object { $_.FullName }
$common = @("/nologo", "/EHsc", "/std:c++17", "/Zi", "/Od", "/W3", "/utf-8", "/FC", "/c",
    "/I$msvc\include", "/I$wininc\ucrt", "/I$wininc\um", "/I$wininc\shared",
    "/I$root\RankingDaemon\src\BloodLib", "/I$root\RankingDaemon\src\Ranking", "/I$root\RankingDaemon\src\DataReader")
$objs = @()
foreach ($s in $srcs) {
    $o = Join-Path $objDir (([IO.Path]::GetFileNameWithoutExtension($s)) + ".obj")
    & "$msvc\bin\Hostx64\x64\cl.exe" @common "/Fo$o" $s 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { "COMPILE FAIL $s"; exit 1 }
    $objs += $o
}
$winlib = "C:\Program Files (x86)\Windows Kits\10\Lib\$sdkv"
& "$msvc\bin\Hostx64\x64\link.exe" /NOLOGO /DEBUG /FIXED "/OUT:$objDir\RankingDaemon_dbg.exe" @objs `
    "/LIBPATH:$msvc\lib\x64" "/LIBPATH:$winlib\ucrt\x64" "/LIBPATH:$winlib\um\x64" `
    ws2_32.lib odbccp32.lib advapi32.lib version.lib user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib 2>&1 | Out-Null
"link exit: $LASTEXITCODE"
Get-Item "$objDir\RankingDaemon_dbg.exe", "$objDir\RankingDaemon_dbg.pdb" -ErrorAction SilentlyContinue | Select-Object Name, Length
