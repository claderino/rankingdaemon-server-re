# Verification results — RankingDaemon reconstruction (2026-11-24)

All tests run on Windows, MSVC 14.44, against the original binaries loaded read-only
(`analysis/RankingDaemon.oracle.dll`, `analysis/dll/orig/XmlReader_sv64.dll`). The live
production install (`D:\service\`, PID 21992, ports 22501/22502/32500) was never touched;
all DB writes went to the `RankingDB_RE` copy on `localhost\SQLEXPRESS`.

## Builds (clean, `build.bat` per project)

| Project | Result |
|---|---|
| `RankingDaemon\build.bat` → `build\RankingDaemon.exe` | BUILD OK |
| `XmlReader_sv64\build.bat` → `build\XmlReader_sv64.dll` | BUILD OK (7 exports) |
| `bsConsole_sv64\build.bat` → `build\bsConsole_sv64.dll` | BUILD OK (3 exports) |

`RankingDaemon.exe --version` prints exactly:
```
packet ranking-game 6.0
packet ranking-infogate 4.0
data rankingrewardgroup 0.5
lib xmlreader 13.0
security cert 6.0
```

## Differential tests vs the original code

| Test | Result |
|---|---|
| `diff_packetformat.exe` (oracle.dll, 20000 trials) | PASS: compose 15158 + decompose 428727 checks, 0 failures |
| `diff_packetcore.exe` (oracle.dll) | PASS: 23 checks, 0 failures |
| `XmlReader_sv64\tests\run.ps1` (vs original DLL) | PASS: 7595 checks, 0 failures |
| `bsConsole_sv64\tests\run.ps1` | PASS: 35 items, 0 failures |
| `test_rankingcore2.exe` (skip-list vs std::map, 20k random ops + eviction) | PASS |

## End-to-end (`tests\e2e\final_e2e.ps1`, test ports 22601/22602/32600, DB `RankingDB_RE`)

**PASS 22/22** on the release build (worker-thread=1), client exit 0 — re-verified
after the console-media registration fix (2026-11-24 20:10):

game hello / wrong version / unknown cluster / pre-auth drop / ping /
retrieve ranking / retrieve invalid tid / insert ranking / insert request zero /
retrieve inserted ranking / insert db row (verified via direct SQL) / pc list /
guild list / delete player silent / infogate hello / infogate list / infogate best
record / manage hello / manage hello wrong version / manage blacklist insert /
manage blacklist delete / manage blacklist delete again.

The debug build (`analysis\build_dbg.ps1`, /Od) also passes 22/22 and stays alive.

## Fixes made during bring-up (all verified against the original's decompilation)

- `Log.cpp` LogWriteV: undeclared `ap` (clean build broke) + va_list tag/func shift on
  formats not starting with `[%s]`.
- `Daemon.cpp`: `asService = (runMode == 0)` (was inverted).
- `RankingBoardManager.cpp`: NULL deref on empty boards vector; search key now masked
  with the same `& 0xffffffff00000000` rule as the insert path (contents types 1-4, 7);
  `UpdateScoreForRatingScoreType`/`DeleteScore` normalize old/new keys the same way so
  board removal actually finds the stored (masked) node.
- `RankingDaemon.cpp`/`RankingDB.cpp`: `LoadSeasonScorePerJob` now passes the job
  argument; uses `GetMaxRankingCount()` (config+0x58, as the original).
- `RankingSeason.cpp` `IsSeasonRankableAtRequestTime`: rankable =
  `now <= resultExpiration && startTime <= requestTime <= endTime` (sub_22200 reads
  season+0x110/+0x120 = startTime/resultExpiration in the original layout).
- `RankingDB.cpp`: ODBC indicator aliasing fixed in `LoadSeasonScorePerJob` and
  `RetrieveRankingResultList` (columns now bind at distinct `ind[]` slots).
- `Session.cpp` `~Session`: removed a double `channel->Release()`.
- `RankingDaemon::initLog`: the console is now registered as a log media
  (`Log::AddMedia`, original error 0x157) before the log file (0x15c), matching
  sub_31E50 — previously only the LogFile was registered, so window/text consoles
  showed only the two banner lines. `WindowConsole::Open` no longer self-registers
  (the original has no AddMedia there), avoiding duplicates when bsConsole_sv64.dll
  is present. Media registration also happens before `DaemonConfig::PrintAll()` so
  the config dump is no longer dropped; `PrintAll`'s records no longer pass a stray
  func argument (original logs `[config], ==== path ====` / `root-path : ...` /
  `cert-file` at line 164), and `selectNetworkAddresses` no longer overwrites
  `public` with the internal IP (original prints `public: 0.0.0.0, internal: <lan ip>`).

## Known issue

With `worker-thread` > 1, the optimized build hits a use-after-free in the
session/channel teardown path when several sessions close at once (crash in
`RefCntObject::Release` on a dangling pointer; minidumps in `tests\e2e\final\log\fatal`).
With `worker-thread=1` (used for the e2e above) or the /Od build, everything passes
and the daemon stays alive. The production config uses `worker-thread=0` (system
default), so this race is worth fixing before any production-parity run.
