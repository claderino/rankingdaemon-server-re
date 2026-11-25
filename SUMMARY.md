# RankingDaemon reconstruction — SUMMARY

## What the original is

`D:\service\RankingDaemon\bin\RankingDaemon.exe` (NCSoft Blade & Soul, build 0.0.210.92,
x64, VS2010 CRT) plus `XmlReader_sv64.dll` and `bsConsole_sv64.dll`. It is the ranking
daemon: an IOCP TCP server (ports 22501 game / 22502 infogate / 32500 manage) backed by
ODBC against SQL Server `RankingDB`, keeping per-season, per-job skip-list ranking
boards in memory and persisting scores through stored procedures.

## How it was reverse engineered

- The packed `.bns0/.bns1` sections were unpacked via a read-only in-memory dump; Ghidra
  headless produced `analysis\decomp\*.c` (see `analysis\REPORT_*.md`, `WIRE_PROTOCOL.md`).
- `analysis\RankingDaemon.oracle.dll` loads the original code by RVA so tests can call
  the original Compose/Decompose/LogWrite directly for differential comparison.
- The DB schema and stored procedures were captured read-only from the local
  `localhost\SQLEXPRESS` (`analysis\db\procs\*.sql`); writes only ever went to the
  `RankingDB_RE` test copy.
- Only `XmlReader_sv64.dll` and `bsConsole_sv64.dll` are referenced (dynamic loads);
  GameGuard/dbghelp/GeoData/StsMsgSrv are unreferenced and out of scope.

## Reconstruction layout (`C:\serverside_re\ranking`)

- `RankingDaemon\src\BloodLib` — framework: IOCP network (Network/Port/Listener/
  Session/Connection), packet engine (PacketFormat/Packet/Buffer/FragmentPacket/
  PacketUtil), logging (Log/LogFile/LogBuffer/media), timers, threads, packet pump,
  config (XmlReaderLib + DaemonConfig), Db (ODBC pool).
- `RankingDaemon\src\Ranking` — application: channels (game/infogate/manage), packet
  handlers, jobs (JobContext), RankingDB (all stored procs), seasons, skip-list boards,
  player manager, ranking list maker.
- `RankingDaemon\src\DataReader` — XML data loaders.
- `XmlReader_sv64\`, `bsConsole_sv64\` — the two DLLs, rebuilt with the original export
  sets and byte layout.

Build: `RankingDaemon\build.bat`, `XmlReader_sv64\build.bat`, `bsConsole_sv64\build.bat`
(MSVC 14.44, C++17, static CRT). Run: `build\RankingDaemon.exe [--text] --conf=<dir>`
with a `rankingd.config.xml` in the working directory; `--version` prints the component
versions.

## Verification

See `analysis\verification.md`: packet engine differential 443,885 checks / 0 failures
vs the original; packet core 23/0; XmlReader DLL 7,595/0 vs the original DLL; bsConsole
35/0; skip-list unit test PASS; full end-to-end over TCP+ODBC **22/22 PASS**
(`tests\e2e\final_e2e.ps1`, test ports 22601/22602/32600, DB `RankingDB_RE`).

Known issue: with more than one IOCP worker thread the optimized build has a
use-after-free in session teardown (see verification.md); single-worker runs are clean.

## Safety

`D:\service\` was treated as read-only throughout (original PID 21992 untouched, ports
22501/22502/32500 never bound by the reconstruction). The production `RankingDB` was
read-only; all test writes went to `RankingDB_RE`.
