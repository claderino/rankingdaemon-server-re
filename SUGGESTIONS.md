# SUGGESTIONS — reverse-engineering NCSoft server daemons (lessons from `ranking/`)

Sibling module folders live in `C:\serverside_re\<module>\` (accountinventory, achievement,
arenalobby, cache, cachegate, channelchatting, craft, duelbot, game, infogate, lobby,
lobbygate, marketdealer, ...). Live production installs are under `D:\service\<Module>\bin\`.
Everything below was proven on the `ranking` module (RankingDaemon.exe 0.0.210.92); reuse it.

## Safety rules (hard-won, do not break)

- `D:\service\` is **read-only**: never run/stop/modify anything there. Read configs/logs/binaries freely.
- Never bind the production ports of a module (ranking: 22501/22502/32500). Use a test offset (we used +100: 22601/22602/32600).
- Production DBs are read-only for us. Copy via backup/restore to a test DB (`RankingDB` → `RankingDB_RE` on `localhost\SQLEXPRESS`), and point the test daemon at it with a **cert-file = raw ODBC connection string only, no comments** (e.g. `DRIVER={ODBC Driver 17 for SQL Server};SERVER=localhost\SQLEXPRESS;DATABASE=RankingDB_RE;Trusted_Connection=yes;`).
- The production cert files (`D:\service\DBConfig\<module>.cfg`) contain `DRIVER={SQL Server};SERVER=<machine>\SQLEXPRESS;UID=sa;PWD=...` — treat as secret, never print into logs. Legacy-driver + machine-name strings can transiently time out (HYT00); `localhost` + Driver 17 + trusted is reliable for tests.
- Kill only stray *test* daemons: `Get-Process | ? { $_.ProcessName -match 'RankingDaemon' -and $_.Id -ne <prod_pid> }` → Stop-Process. Before every rebuild, kill test daemons or `build.bat` fails with LNK1104 (exe locked).

## Environment gotchas (Windows + PowerShell + this harness)

- MSVC 14.44 at `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207`; SDK 10.0.26100.0. Build via each module's `build.bat` (cl /O2 /MT /std:c++17).
- PowerShell: **no heredocs, no `&&`, no `||`, no `sed`/`grep`** (use Select-String / the grep tool); .NET calls ignore `cd` (use absolute paths); `python` needs `$env:PYTHONIOENCODING='utf-8'`; use write/edit tools for files, not shell redirection.
- Processes spawned from this harness have **no console** → `GetConsoleWindow()==NULL` → daemons go to service mode and exit. Spawn test daemons with `Start-Process -WindowStyle Hidden` (child gets a console) or pass `--text --conf=<dir>` with redirected output.
- The original parses CLI args **only when a console exists**: no console → runMode=0 (service); console + no args → runMode=2 (window); `--text`=1, `--window`=2, `--conf=<dir>`, `--install/--uninstall`, `--version` (only pre-console check). Replicate exactly; do NOT add a headless `--help`.
- Ship a **placeholder** config (`value='0'`) in source, like the original; deploy real configs at install. A runnable `release\` folder = rebuilt exe + our two DLLs + dbghelp.dll + byte-identical copy of the original `rankingd.config.xml` (absolute D:\ paths make it self-locating).

## RE workflow that worked

1. Unpack the custom `.bns0/.bns1` packer via a **read-only in-memory dump** of the running... no — load the exe in a *test* process and dump; original on-disk `.text` raw size is 0 (packed). Keep an `oracle.dll` that loads original code by RVA so tests can call original functions directly.
2. Ghidra headless → `analysis/decomp/*.c`; annotate with `analysis/showfn.py <rva>`, `vt.py`, `functions.tsv`.
3. Capture DB schema + stored procs read-only from the local SQLEXPRESS (`analysis/db/procs/*.sql`).
4. Reconstruct layout: `src/BloodLib/` (framework), `src/<Module>/`, `src/DataReader/`; separate small projects for the referenced DLLs (`XmlReader_sv64`, `bsConsole_sv64`). The exe only dynamic-loads XmlReader_sv64.dll + bsConsole_sv64.dll (+ dbghelp for dumps); GameGuard etc. are unreferenced — scope them out with import-table evidence.
5. **Wire format**: `[u16 len incl. itself][u16 cmd][fields...]` LE, max 4000; fragments get 8-byte headers `[u16 len][u16 cmd][u32 total/0xFFFFFFFF/0]`. Field chars: `c Q`=u8, `h E U C u`=u16, `i d`=u32, `f`=float, `q`=u64, `o`=16B, `s`=u16+UTF16, `b K`=u16+bytes, `C...;`=repeat block. Differential-test compose/decompose against the oracle DLL (we got 443,885 checks, 0 failures).
6. **Logs**: preserve ORIGINAL file/line/level/tag strings in every LOG call for line-by-line comparability (we matched `DaemonConfig.cpp,132/141/156/164`, `GameChannel.cpp,629/631`, etc.). Log levels: 0=error,1=debug,2=trace,3=notice. `LogWrite(level,file,line,fmt,...)`: tag/func are just the first varargs of formats starting with `[%s]`; formats WITHOUT `[%s]` still receive (tag, func) as leading metadata — do not strip them when formatting. Some call sites (config PrintAll) pass NO func arg — match the original per call site.

## Pitfalls we hit (all fixed; don't re-hit)

- `LogWriteV` must not consume tag/func from the format varargs of non-`[%s]` formats (shifted every field).
- `asService = (runMode == 0)` — not `!= 0`.
- Register **console as a log media in initLog before PrintAll** (original sub_31E50: console at 0x157, logfile at 0x15c); `WindowConsole::Open` must NOT self-register (original has no AddMedia there). Otherwise the window shows only 2 banner lines.
- `PrintAll` call sites: pass (tag, real args) only — no func arg — for `[%s], ==== %s ====`-style formats; cert-file logs at line 164, other strings 156, ints 141, sections 132; u64 types print `%I64d`.
- `selectNetworkAddresses`: public stays `0.0.0.0` when only a private NIC exists (only internal falls back to public).
- ODBC: give every BindParam/BindCol its own `SQLLEN` indicator (aliasing corrupts wide strings / NULL detection); param count must match `SQLNumParams` exactly or you get 07002.
- Stored procs validate inputs (e.g. `usp_InsertPlayerSeasonScore` rejects empty playerName) — pass real values, bind timestamps as SQL_TIMESTAMP_STRUCT.
- Skip-list boards: rank 1 = largest key (descending); full-board eviction semantics (new<tail→drop, ==tail→dup error, >tail→evict+insert); **mask primary score `& 0xffffffff00000000` for contents types 1-4,7 on insert AND on search/update/delete** or lookups/removals miss.
- `IsSeasonRankableAtRequestTime` = `now <= resultExpiration && startTime <= requestTime <= endTime` (original reads season+0x110/+0x120 = startTime/resultExpiration in its layout).
- `~Session` must release `channel` exactly once.
- `LoadSeasonScorePerJob` takes (seasonNumber, limit=max-ranking-count from config+0x58, job) — a missing arg silently binds pointers as ints.

## Verification harness (reuse as-is)

- `analysis/cl.ps1 -Out x.exe [-c] [-D..] [-L..] files...` — compile helper, objects into `analysis/objs/`.
- `analysis/build_dbg.ps1` — /Od+/Zi PDB build for crash analysis; `analysis/build_o2dbg.ps1` — /O2+/Zi (reproduces release-only bugs with symbols). Minidumps land in `<run>\log\fatal\`; parse with the python minidump snippet + `dumpbin /disasm` + a `/MAP` link (add `/MAP` to build.bat link line) to symbolize RVAs.
- `tests/e2e/` — `final_e2e.ps1` (full client run on test ports + reseed via `seed_test_db.sql`), `e2e_client.cpp` (22 scenario checks), `probe_*.ps1` for targeted probes. Always use a private run dir; never share `run`/`myrun` between concurrent agents.
- E2E gotcha: run with `worker-thread=1` in the test config (see known issue below); `Start-Process -WindowStyle Hidden`; poll ports until all accept.

## Known issue (carry-over, fix first in the next module)

With `worker-thread > 1`, the /O2 build has a **use-after-free in session/channel teardown** on mass disconnect (crash in `RefCntObject::Release` on a dangling pointer; dumps in `tests/e2e/final/log/fatal/`). Single-worker and /Od builds are clean. The refcount dance to audit: `Session`↔`Channel` (Bind/Detach/DelayedUnbind/UnbindIfEqual), `Port::AllocSlot/RemoveBySession`, pump jobs, worker `obj->Release()`. Production config uses `worker-thread=0` (system default = many), so this matters for real deployment.

## Deliverables per module

`SUMMARY.md` (what it is, how RE'd, layout, build/run, verification, scope decisions, safety), `analysis/verification.md` (test table + known issues), `analysis/e2e_result.md`, `analysis/REPORT_*.md` + `WIRE_PROTOCOL.md`, `analysis/db/` (schema+procs), `release/` folder configured byte-identically to the original's bin config.
