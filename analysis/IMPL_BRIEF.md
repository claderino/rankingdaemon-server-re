# Implementation brief (read this first, in full)

You are implementing part of a C++17 reconstruction of NCSoft's Blade & Soul `RankingDaemon.exe`
(x64 server daemon) and its DLLs. The goal is a readable, buildable project that behaves like the
original: same wire protocol, same stored-procedure calls, same configuration, and logs that are
comparable line by line (same file names, line numbers, levels, tags, function names, texts).

## Where everything is

| What | Where |
|---|---|
| Project root | `C:\serverside_re\ranking\` |
| Framework sources ("BloodLib") | `C:\serverside_re\ranking\RankingDaemon\src\BloodLib\` |
| Ranking application sources | `C:\serverside_re\ranking\RankingDaemon\src\Ranking\` (+ `src\DataReader\`) |
| Contracts = headers | all `*.h` under `src\` - **already written and frozen** (see your task for the ones you own) |
| Analysis reports = your specification | `C:\serverside_re\ranking\analysis\REPORT_*.md` |
| Decompiled original (Ghidra pseudo-C) | `C:\serverside_re\ranking\analysis\decomp\` |
| Annotated assembly of a function | `python showfn.py <rva>` (run in `analysis\`; RVAs are in the reports) |
| Vtable dump | `python vt.py <rva> [slots]` |
| Tests | `C:\serverside_re\ranking\tests\` (prefix your test files with what they test) |
| Original image for differential tests | `C:\serverside_re\ranking\analysis\RankingDaemon.oracle.dll` (loadable, call functions by RVA) |
| Copies of the original DLLs | `C:\serverside_re\ranking\analysis\dll\orig\*.dll` |

## Hard rules

1. `D:\service\` is a LIVE production installation: read-only. Never run, stop, modify or write
   anything there. Never use ports 22501 / 22502 / 32500 in tests.
2. Create/modify ONLY the files assigned in your task (plus your own test files). Other agents are
   working in the same tree at the same time.
3. Headers are the contracts between the parallel implementers. You may ADD declarations to headers
   you own; never change or remove an existing declaration. If a contract is wrong or missing
   something you need: work around it inside your own files where possible, and list the needed
   change in your final message ("CONTRACT CHANGES").
4. Use absolute paths. For shell commands set the working directory to `C:\serverside_re\ranking`.
5. Sources are ASCII only (compiler flag `/utf-8`): write non-ASCII characters as `\uXXXX` escapes.
6. No third-party libraries, no C++ exceptions thrown or caught by our code (`/EHsc`), no RTTI
   dependency. Windows API, Winsock2, ODBC (`sql.h`/`sqlext.h`, `odbccp32.lib`) are available.

## Compile check (compile only - other modules may not exist yet)

```
powershell -NoProfile -ExecutionPolicy Bypass -File C:\serverside_re\ranking\analysis\cl.ps1 -c -ObjDir C:\serverside_re\ranking\analysis\objs\<tag> <your .cpp files>
```

To link and run a test of your own:

```
powershell -NoProfile -ExecutionPolicy Bypass -File C:\serverside_re\ranking\analysis\cl.ps1 -Out <name>.exe [-L ws2_32.lib] [-L odbccp32.lib] <files...>   (output: analysis\objs\)
```

Your files must compile with ZERO errors (and no new warnings) before you finish. Re-run the check
after every batch of edits.

## Coding conventions

* One `.cpp` per ORIGINAL source file, named like it (`GameChannel.cpp`, `Session.cpp`, ...).
  Use the class / function names of the reports (original names where recovered).
* `namespace blood { }` for the framework, `namespace ranking { }` for the application. Type
  aliases `u8 u16 u32 u64 i8 i16 i32 i64` exist in `blood` (and are imported into `ranking`).
* Start every `.cpp` with `SOURCE_FILE("OriginalName.cpp");` and log exactly like the original:

      LOG(1, 70, L"[%s], %s; decomposed packet, ranking-game-packet-version:%d, cluster-id:%d",
          L"game", L"HandleRankingGame_HelloReq", 6, clusterId);

  i.e. `LOG(level, ORIGINAL line, format, tag, function name, values...)`. Copy level, line number,
  format string, tag and function name literally from the report. Wide printf semantics of MSVC:
  `%s` = wchar_t*, `%I64d` / `%I64X` / `%I64u` = 64-bit, `%p` prints 16 hex digits on x64.
  `LOG0(level, line, fmt, tag, func, errorCode, args...)` = the original LogWrite0 (appends
  ", error: %d, msg: %s" with the system message of errorCode).
* Assertions of the original are fatal: `CRASH(line, L"== CRASH == ...", args...)` logs the record
  and raises the fatal assert exception (do not write code that relies on continuing after it).
* Format-driven packet functions are variadic; on x64 every argument is one 8-byte slot:
  pass ints for 1/2/4-byte fields, `double` for `f`, and **explicitly cast 64-bit fields to
  `(u64)`** (an `int` there would corrupt the value and all following arguments).
* Object lifetimes use the intrusive reference count of `blood::RefCntObject`: the creator owns
  one reference, `AddRef()` / `Release()`; functions documented as "ADDED reference" return a
  new reference the caller must release.
* Follow the report's pseudocode for control flow, the ORDER of checks, constants and log
  messages. Object layouts need not match the original byte for byte (there is no PDB), but keep
  every field and its meaning. Where the report says `UNVERIFIED`, look at the assembly with
  `showfn.py` and decide; if still unclear implement the most plausible behaviour and mark the
  place in your code with `// UNVERIFIED:` and a comment.
* Comment your code where the reason for something is not obvious (protocol, locking, lifetimes).

## Differential testing against the original (where your task asks for it)

The oracle image is the unpacked original loaded as a DLL: `LoadLibraryExW(path, NULL,
DONT_RESOLVE_DLL_REFERENCES)` is NOT enough - copy the loader of `tests\diff_packetformat.cpp`
(it resolves imports, then zeroes the daemon pointer at RVA 0xA0B68 so the original's logging is
skipped). Call original functions through `base + rva`. Never trigger an original assert
(overflow, NULL argument): the original raises a fatal exception.
The original DLL copies in `analysis\dll\orig\` can be loaded with `LoadLibraryW` from a test
(their VS2010 runtime is installed system-wide).

## Final message

When done, report: (1) files created, (2) compile status, (3) what is implemented and verified,
(4) deviations, `UNVERIFIED` items and anything the integrator must know, (5) CONTRACT CHANGES
(header declarations you need added or fixed). Keep it under 40 lines.
