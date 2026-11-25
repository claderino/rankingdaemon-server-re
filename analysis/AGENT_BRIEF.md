# AGENT BRIEF - reverse engineering of Blade & Soul `RankingDaemon.exe`

You are helping to reconstruct, in clean C++, a server program of which only the binary exists.
Your job in this session is ANALYSIS ONLY: read the decompiled/disassembled code you are pointed
to and write a precise technical report. A later step writes the C++ from your report, so anything
you omit or get wrong becomes a bug that is hard to find later. Precision beats prose.

## The program
`D:\service\RankingDaemon\bin\RankingDaemon.exe` - NCSoft "Blade&Soul Ranking Daemon" 0.0.210.92
(x64, MSVC 2010, IOCP networking, ODBC/SQL Server storage, runs as a console program or Windows
service). It keeps ranking boards (skip lists) in memory, receives score updates from game
servers, serves ranking lists to "InfoGate" servers and answers management tools.
It is built on an in-house framework ("PlatformBinary 0.0.210", sources under
`Program\Server\BloodLib\`), a "datareader" library and a crypto library.

## Where the material is (everything under `C:\serverside_re\ranking\analysis\`)
* `decomp\<module>.c` - Ghidra pseudo-C of every function, grouped by ORIGINAL SOURCE FILE
  (`GamePacketHandler.cpp.c`, `Port.cpp.c`, `RankingDB.cpp.c`, ...). This is your main input.
* `disasm_annotated.txt` - full annotated assembly. `strings_with_rva.txt` - all string literals
  with their RVA. `functions.tsv` - `rva <TAB> module <TAB> name` for every function.
* `xrefs.txt` - per function: strings/imports/callees.
* Helper (use it whenever the pseudo-C is unclear about arguments, constants or string refs).
  Run it from a PowerShell shell with working directory `C:\serverside_re\ranking\analysis`:
      python showfn.py 05710          (by RVA)
      python showfn.py HelloReq       (by partial name)
      python showfn.py 0x5F7D0        (any address: vtables etc. - shows the data as code, each
                                       qword slot annotated with "-> name" = the function it points to)
      python showfn.py --dll XmlReader_sv64 CreateXmlReader     (for the DLLs)
  It prints the function's assembly with every RIP-relative operand resolved:
  `; L"text"` wide string, `; "text"` ascii, `; __imp_KERNEL32.dll!X` import,
  `; sub_12345` / a recovered function name, `; -> name` for a pointer slot's target.

## How to read the pseudo-C
* Function header: `// ===== sub_05710  HandleRankingGame_HelloReq  size=1487 =====`.
  `sub_05710` is the function's RVA; addresses inside the code are VAs:
  `FUN_7ff6bf9a4a00` = sub_04A00, `DAT_7ff6bfa40b68` = global at RVA 0xA0B68,
  `LAB_7ff6bf9a5833` = RVA 0x05833 (image base is 0x7ff6bf9a0000).
* `DAT_7ff6bfa40b68` is the RankingDaemon singleton pointer (`g_daemon`); members are accessed
  as `*(type *)(DAT_7ff6bfa40b68 + 0xNN)`.
* `PTR_...` / `&PTR_LAB_...` are vtables in .rdata: `(**(code **)(*obj + 0x18))(obj, ...)` calls
  vtable slot 3 (offset 0x18). Use showfn.py on the address to see which function a slot holds.
* `in_stack_...`, `extraout_var`, `extraout_RAX`, `CONCAT44(..)`, `&param_5`, `local_res20` are
  decompiler noise for values passed in registers/stack that it could not type.
* `(*(code *)0x0)(...)` or `(**(code **)0x0)` would be an unresolved call through a pointer -
  check the assembly with showfn.py.
* The framework's diagnostics are variadic, and Ghidra does NOT show their extra arguments:
      LogWrite(level, L"file.cpp", line, L"format", tag, funcName, arg1, arg2, ...)
  level (rcx): 0 = trace, 1 = debug, 3 = notice, (higher = more severe; see Log.cpp).
  The tag, funcName and values are the stack arguments. In the assembly they appear as
      mov qword ptr [rsp+0x20], rX   ; tag literal       (e.g. L"game")
      mov qword ptr [rsp+0x28], rY   ; function name literal (or a pointer to it)
      mov qword ptr [rsp+0x30], rZ   ; first format argument
      mov qword ptr [rsp+0x38], ...  ; second format argument   (8 bytes each, ints in low half)
  Trace registers back to their source (`lea rX,[rip+..]` literal, `mov rX,[reg+0xNN]` member)
  to learn WHICH value is logged - that tells you the meaning of members.
  A log line on disk looks like:
      GamePacketHandler.cpp,70,(debug),[game], HandleRankingGame_HelloReq; decomposed packet, ranking-game-packet-version:6, cluster-id:7801
* Asserts: `Assert_FailW(L"file", line, L"expr", ...)` (sub_2B220), `Assert_FailA` (sub_2FF00)
  preceded by `LogWrite(0, ..., L"== CRASH == ASSERT CRASH")`. They sit in branches that are
  unreachable while invariants hold; they mark the invariants - mention them, do not dwell.
* Types in the pseudo-C are guesses. A `short` loaded with `movzx eax, word ptr` is an unsigned
  16-bit wire value, `movsx` means signed. A pointer that is really `this` is often shown as
  `param_1` (int/longlong).

## Facts already established (do not re-derive, but use)
### Packet field engine (PacketBuffer.cpp: Compose = sub_35CC0, Decompose = sub_36050)
Packets are described by ASCII format strings. Per character, little-endian:

| chars | wire | meaning |
|---|---|---|
| `c`, `Q` | 1 byte | u8 |
| `h`, `E`, `U`, `C` | 2 bytes | u16 |
| `i`, `d` | 4 bytes | u32 |
| `f` | 4 bytes | float (compose converts a double) |
| `q` | 8 bytes | u64 |
| `o` | 16 bytes | raw 128-bit value (uuid) |
| `s` | u16 charCount + UTF-16LE | NUL-terminated wchar_t* on compose; on decompose the argument is `{wchar_t* buf; short cap}` (cap >= count+1 required, result NUL-terminated) |
| `b`, `K` | u16 byteCount + bytes | argument is `{const char* data; short len}` on compose, `{char* buf; short cap}` on decompose (cap >= count, len variable receives count) |
| `P` | u8 type, u16 id, u16 len, len bytes | "property": compose arg struct `{u8 type @0; u16 id @8; const char* data @0x10; u16 len @0x18}`; decompose args `{u8* type; u16* id; char* buf; u16* capInOut}` (type must be > 0) |
| `C` ... `;` | u16 count, then the block | repeat block: `C` writes/reads the element count, the following chars up to the matching `;` are one element, repeated `count` times. Blocks nest (a format ends with one `;` per `C` plus one for the implicit top level, e.g. `"hiCihihqqqCihqqhQ;;"`). Max nesting depth 2. |
| other | - | `;` = block end, anything else: "Unknown type %C" and failure |

Compose returns the number of bytes written (0 on error), Decompose the number of bytes read (0 on
error). Both abort (trace log + crash) on buffer overflow.
Usage seen: `Packet_Decompose(packet, "hhh", &ver, &clusterId, &x)` and
`Session_SendFmt(session, "hh", 3, 5)` = compose a reply packet from a format + values.
(In assembly those calls pass the values as varargs: rcx, rdx = object, fmt; r8, r9, then stack.)

### Layout (already grouped for you)
App code: AccumulateSeasonInterimScoreJobTimer, DataManager, GameChannel(+GamePacketHandler),
InfoGateChannel(+InfoGatePacketHandler), JobContext, ManageChannel(+ManagePacketHandler),
PlayerManager, RankingBoardManager, RankingDaemon, RankingDB, RankingList, RankingSeason,
SkipListEx{,Node,NodePool,Manager}, UpdatePerfCounter.
Framework: ThreadFreePacketPump, FragmentPacket, PacketUtil, Packet, PacketBuffer(+Handler),
Session(+SessionBuffer), Connection, Listener, Port, IoWorkerThread, Network, Channel, Thread,
Timer, DelayedRelease, Daemon, DaemonConfig, Log(+LogBuffer, LogMedia, LogFile), AlertSender,
Memory(+MemoryManager), RefCntObject, CrashHandler, PipeConsole, WindowConsole,
WinServiceConsole, Db. Libraries: datareader (DataReader*.cpp), Crypto, CRT.

## Your report
Write it to the path you are told. Use exactly these sections:

    # REPORT <area>
    ## 1. Summary
    ## 2. Functions            (table: RVA | inferred C++ signature | purpose)
    ## 3. Data structures      (every class/struct you can see: field offsets, types, meaning; vtables: slot -> function)
    ## 4. Externally visible behaviour
    ## 5. Algorithms            (pseudocode of every non-trivial function)
    ## 6. Constants, enums, result codes, strings
    ## 7. Interfaces used from / provided to other subsystems
    ## 8. Open questions / UNVERIFIED
    ## 9. Reconstruction checklist

Section 4 must contain the exact bytes/strings/formats of everything that crosses a boundary:
wire packets (format string, field order, cmd ids), file formats and file names, log lines
(format strings verbatim), SQL text and parameter order, config keys/defaults, registry/service
names, pipe protocols, time intervals. Section 5: write real pseudocode (C-like), preserving
order of checks, side effects, comparisons (signed/unsigned, `<` vs `<=`), constants and units.
Never invent: if you cannot determine something, write `UNVERIFIED: <what and why>`.
Do not paste large blocks of pseudo-C; describe and cite RVAs.

## Hard rules
* `D:\service\` is a LIVE production installation. The original process (RankingDaemon.exe,
  PID 21992) must not be disturbed. Never run, stop, restart or reconfigure anything there, never
  write to `D:\`. Do not use the network ports 22501/22502/32500.
* Create/modify only the one report file you were assigned. Do not edit the analysis tools or
  other reports.
* Finish with a short message listing: the report path, the 10 most important findings, and
  anything you could not resolve.
