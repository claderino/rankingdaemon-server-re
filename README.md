# RankingDaemon reconstruction (C++17)

A readable, buildable reconstruction of NCSoft's Blade & Soul `RankingDaemon.exe`
(0.0.210.92, x64, VS2010 CRT, IOCP + ODBC) and its companion DLLs, reverse engineered from the
live installation under `D:\service\RankingDaemon\`. Everything in `analysis\` documents how
each part of the original works; the reconstruction lives here.

## Layout

```
RankingDaemon/
  build.bat                 MSVC build -> build\RankingDaemon.exe (+ config copies)
  src\BloodLib\             the server framework (logging, packets, IOCP network, timers,
                            daemon base, console, ODBC wrapper, XML/console DLL interfaces)
  src\Ranking\              the ranking service: channels, packet handlers, jobs, SQL layer,
                            seasons, players, boards (skip lists), ranking lists
  src\DataReader\           the XML data-table reader (RankingRewardGroupData.xml)
  config\                   rankingd.config.xml, RankingDaemon.man, game-list/infogate-list
  data\                     RankingRewardGroupData.xml
XmlReader_sv64/             reconstruction of XmlReader_sv64.dll (build.bat -> build\*.dll)
bsConsole_sv64/             reconstruction of bsConsole_sv64.dll
tests\                      unit + differential tests (against the original code loaded from
                            analysis\RankingDaemon.oracle.dll / analysis\dll\orig\*.dll)
tests\e2e\                  end-to-end test: fake clients on the three ports against the real
                            SQL Server test copy RankingDB_RE (never the production RankingDB)
analysis\                   all reverse-engineering artifacts: REPORT_*.md per subsystem,
                            WIRE_PROTOCOL.md, decomp\ (Ghidra pseudo-C), db\ (the real schema +
                            stored-procedure sources captured read-only), oracle DLL, tooling
```

## Build and run

```
cd RankingDaemon && build.bat
cd build && RankingDaemon.exe --text --conf=<dir-with-rankingd.config.xml>
```

Run modes: `--window` (default when a console exists; uses bsConsole_sv64.dll), `--text`,
`--service` / `--install` / `--uninstall`, `--conf <path>`, `--version`, `--help`.
Ports come from `rankingd.config.xml` (`world-listen-port`, `infogate-listen-port`,
`manage-listen-port`); the live installation uses 22501 / 22502 / 32500 - never bind those in
tests. The database connection string is read from the plain-text file named by `cert-file`.

## Verification

- `tests\diff_packetformat.exe` - the packet field engine vs the original code by RVA:
  ~660k checks, 0 failures.
- `tests\diff_packetcore.exe` - PacketUtil/splitter/concatenater/Validate vs the original.
- `tests\test_rankingcore.exe` - skip list vs std::map reference, seasons, boards.
- XmlReader_sv64 / bsConsole_sv64 `tests\` - both DLLs driven side by side with the original DLLs.
- `tests\e2e\` - full daemon on test ports with fake game/infogate/manage clients, real ODBC
  against `RankingDB_RE` (seeded by `tests\e2e\seed_test_db.sql`), asserting hello, ping,
  score insert (and the DB row it produces), ranking retrieval, ranking list broadcast,
  blacklist insert/delete.

## Scope of the DLLs in the original `bin\` folder (verified against the exe)

Static imports of the exe: KERNEL32, USER32, WS2_32, ODBC32, ADVAPI32, SHLWAPI, SHELL32,
VERSION, IPHLPAPI, MSVCR100/MSVCP100 (system/CRT only). Dynamic `LoadLibraryW` sites:
`XmlReader_sv64.dll` (config + game-list + infogate-list + data reader), `bsConsole_sv64.dll`
(window console), `dbghelp.dll` (crash dumps), `advapi32.dll` (perf counters).

Therefore only these two NCSoft DLLs are reconstructed:
- `XmlReader_sv64.dll` -> `XmlReader_sv64\`
- `bsConsole_sv64.dll` -> `bsConsole_sv64\`

Scoped OUT (confirmed unreferenced by the exe - they appear neither in its import table nor as
strings): `GeoData_sv64.dll` (terrain loader), `StsMsgSrv64.dll` (store/billing protocol),
`ggauth64_53.dll` / `ncguardserver64.dll` (GameGuard, third-party), `dbghelp.dll` (Microsoft's).

See `analysis\REPORT_*.md` (per subsystem), `analysis\WIRE_PROTOCOL.md` (commands and formats),
`analysis\db\README.md` (database schema and stored procedures).
