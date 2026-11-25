# REPORT Daemon base framework (BloodLib) of RankingDaemon.exe

## 1. Summary

This report covers the framework ("PlatformBinary 0.0.210", sources under `Program\Server\BloodLib\`)
base that the game-specific `RankingDaemon` derives from: process entry / CLI, service installation,
the daemon state machine and timers, XML configuration loading, the logging subsystem, alerting,
the memory/ref-count infrastructure, the crash handler, the performance counters, the named-pipe
console, the window/service consoles and the ODBC wrapper.

Key architectural facts (all RVAs are relative to image base `0x7ff6bf9a0000`; Ghidra names such as
`DAT_7ff6bfa40b70` are RVA `0xa0b70`):

* `sub_28C80` (in `Memory.cpp.c`) is the real `main()`. The default run mode is **window console**
  (2) when a console window exists, otherwise **service** (0). `--text` selects mode 1.
* The global `g_daemon` at `0xa0b70` is the single `Daemon` instance (actually `RankingDaemon`);
  the derived vtable lives at RVA `0x7eca0`. The base `Daemon` vtable at `0x8a710` is
  pure-virtual for all overridable methods.
* Startup (`sub_296C0`, `Daemon::Start`) prints a fixed sequence of log lines; real logs confirm
  lines at `Daemon.cpp:483`, `:484`, `:530`, `:558`, `:571`, `:578`, `:650`.
* Log levels are `0=error, 1=debug, 2=trace, 3=notice, 4=resource, 5=archive, 6..11=undef,
  12=none` (pointer table at `0x9e280`, names in `.rdata` `0x8ac88` etc.). The briefing's claim
  "0 = trace" is **wrong**; the binary's own table and the real logs agree with the table above.
* Log files are named `<name>(<start YYYYMMDD-HHMMSS>,<pid>)<YYYYMMDD-HH>.log`, rotated at each
  hour boundary, with lines composed from a timestamp `SYSTEMTIME` packed into two qwords.
* The alert sender is a raw TCP client (`socket`/`WSAEventSelect`/`WSASend`), not SMTP; messages
  are length-prefixed records queued under a critical section.
* The crash handler installs an unhandled-exception filter and writes a text report plus dumps into
  a `fatal\` directory using dbghelp.dll loaded at runtime. Two basename builders exist:
  `rankingd(YYYYMMDD-HHMMSS,pid),` (`sub_2fd40`, stored at `0xa07c0`) and
  `rankingd<Thread>(tid),YYYYMMDD-HHMMSS` (`sub_2ffb0`, used for the actual files), with suffixes
  `.log`, `,tiny.dmp` and `.dmp`.
* 10 perf counters are declared in `RankingDaemon.man`; the exe uses the provider GUID from the
  manifest and pushes all 10 values through `PerfSetULongLongCounterValue`.
* `Db.cpp` implements a thin ODBC wrapper: `SQLDriverConnectW` with a plain-text connection string
  read from the `cert-file` config option; all SQL calls are logged via a common
  `"%s: [%d] %s, %s"` diagnostic loop.

## 2. Functions

All functions are listed in address order within their source module. `RVA` is the hex RVA used by
`showfn.py`. "Signature" is inferred; when varargs/Ghidra noise prevents exact typing the varargs
are shown as `...`.

### Daemon.cpp (16 functions)

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 28B30 | `Console* Daemon::createConsole()` | Allocates a console object depending on run mode `g_runMode@a0588`: 0 → `new` 0xE8-byte service console (`sub_53e0`), 1 → 0x8C8-byte text console (`sub_5460`), 2 → 0x118-byte window console (`sub_9610`); else assert `invalid run mode`. |
| 29080 | `Daemon::Daemon()` | Sets vtable `0x8a710`, initialises globals (`g_daemon`), start time `_time64`, `GetTickCount`, `GetTickCount64`, zeroises ~0x800 bytes of members and calls `sub_a100` to fill version fields from the PE version resource. |
| 29250 | `Daemon::~Daemon()` (deleting) | Clears `g_daemon`, sets vtable, closes handle at +0x28. |
| 29290 | `Daemon::~Daemon()` (non-deleting) | Same but no operator delete. |
| 292D0 | `bool Daemon::start(console, bool asService)` | Creates the log object (0x20 bytes), calls `sub_4b10(log,0x80)` (`Initialize`), creates the console via `sub_6f00`, then console->Open() and either `sub_ca050` (service dispatcher) or `sub_96c0` (interactive main loop). Failure logs `"[%s], cannot open console, daemon: %s"` / `"[%s], cannot start, daemon: %s"`. |
| 294B0 | `bool Daemon::reload(const wchar_t* what, int kind)` | If state != 4 (RUNNING) logs `"[%s], reload failed; not running"`; sets state 9 (RELOADING) in daemon and in console (under `console+0x30` critical section), calls `console->SetState(9)`, then virtual `+0x70` (derived `RankingDaemon::reload`); on success restores state 4. |
| 295D0 | `bool Daemon::cooldown()` | Same pattern for states 7 (COOLDOWNING) / 8 (COOLDOWNEND), calls virtual `+0x78`. |
| 296C0 | `bool Daemon::run()` (interactive main) | 2438-byte core: srand, CreateEvent, console open, memory-manager init, virtual initLog/initNetwork/initialize/onStart, timer thread setup, main wait loop, shutdown, logging every state transition. |
| 2A050 | `bool Daemon::runAsService()` | `StartServiceCtrlDispatcherW` with one `SERVICE_TABLE_ENTRYW {serviceName, sub_9e60}`; on failure logs `"[%s], service control dispatcher faild, daemon: %s, code: %s"`. |
| 2A100 | `void Daemon::readVersion(WORD* ver, wchar_t* text)` | `GetModuleFileNameW` → `GetFileVersionInfoSizeW/GetFileVersionInfoW/VerQueryValueW(L"\\")`, extracts 4 WORDs from `VS_FIXEDFILEINFO`, writes `"%d.%d.%d.%d"` into `text` (buffer 0x20). |
| 2A290 | `void Daemon::setCwdToExeDir()` | `GetModuleFileNameW`, `_wsplitpath_s`, `swprintf_s("%s%s")`, `SetCurrentDirectoryW`. |
| 2A370 | `void Daemon::selectNetworkAddresses()` | `sub_5970` (WSAStartup+gethostname+GetAdaptersAddresses); picks public/internal IPv4 by class (10/8, 172.16/12, 192.168/16 preferred, 169.254, 127, multicast excluded); logs `"[%s], internal address is not found; set public address"` / `"[%s], public address is not found"`; writes daemon+0x29c (public string), +0x59 (internal string), +0x2c4 (public in_addr), +0x53 (internal in_addr). |
| 2A7F0 | `void Daemon::timerLoopSimple()` | 10-minute wake loop (`600` seconds), `WaitForSingleObject(stopEvent, remainingMs)`, updates `g_now` and calls `sub_5020`; after 2 missed ticks signals the shutdown event. |
| 2A940 | `void Daemon::timerLoop(bool withTimers)` | Main tick loop: `GetTickCount64` deadline, `WaitForSingleObject`, `sub_5020`, `sub_84e0(timerQueue, &tm)`, then drains completed timers calling their callback and `RefCnt_Release`; logs `"[%s], no wait; wait interval is less than threshold, wait: %d, threshold: %d"` (line 992). |
| 2ABA0 | `void fmtv(wchar_t* buf, const wchar_t* fmt, ...)` | `vswprintf_s(buf, 0x208, fmt, va)` helper (two varargs). |
| 2ABD0 | `bool RefCntHistory::add(...)` | Records a 0x20-byte history entry into a per-object ring/pool (`time`, file, line, thread-id, ref, op). |

### Memory.cpp (2 functions — plus process entry)

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 28C80 | `int main(int argc, wchar_t** argv, ...)` | Process entry, CLI parsing (see §4.1), system info init, creates two MemoryManagers (sections 0 and 2), asserts `g_daemon`, sets default config path to exe directory, creates console, calls `Daemon::start`. |
| 2BA20 | `MemoryManager* MemoryManager::create(int section)` | Allocates a 0x10-byte manager, sets vtable `0x8fad0`, `HeapCreate(0,0,0)`, calls virtual `+8` with `(section,0)`. |

### Log.cpp / LogMedia.cpp / LogBuffer.cpp / LogFile.cpp

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 2BAB0 | `bool Log::init()` | Allocates Log object (0x120 bytes), vtable `0x8acf0`, `maxMedia=0x3c`, registers itself into the daemon (`sub_4b80(log)`). |
| 2BBC0 | `bool Log::addMedia(LogMedia* m)` | Calls `m->supports()` (vtable +8); if true appends to the 9 per-level lists at `log+0x90+8*level`, sets `media->index=log->count` at +4, increments counters at `log+0xf0+4*level`; also chains media into the 12 level lists using flags at `media+0x70`. Max 9 media. |
| 2BC90 | `void Log::flushAndStop()` | If logging active, sets `+0x31=1` and signals event at +0x38, clears `+0x30`. |
| 2BCD0 | `void Log::signalFlush()` | Signals the log thread event without clearing `+0x30`. |
| 2BD00 | `void LogWriteA(void*, int level, wchar_t* file, wchar_t* fmt, ...)` | For a non-zero level counter: `FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM, code=file)` then formats `"%s, error: %d, msg: %s"` into a TLS LogBuffer and dispatches it. |
| **2BE80** | `void LogWrite(int level, wchar_t* file, int line, wchar_t* fmt, ...)` | **Central logging entry**. Only writes when `log != 0`, `log->enabled@0x30`, and `log->levelCount[level]@0xf0 > 0`. Takes a TLS LogBuffer, sets `(level, file, line)`, formats the message into `+0x8e` with capacity `0x7b8`, calls `sub_cbfd0` (dispatch), `RefCnt_Release`. |
| 2BF50 | `void LogWrite0(wchar_t* file, int line, wchar_t* fmt, ...)` | Win32-error variant (calls `LogWriteA`). |
| 2BF90 | `LogBuffer::~LogBuffer()` | Releases buffer, resets vtable. |
| 2BFD0 | `void Log::dispatch(LogBuffer* b)` | Walks the per-level media list at `log+0x90+level*8`, calls each media's virtual `+0x28` (WriteLog); signals the flush event if any media returned 0. |
| 2C060 | `void Log::thread()` | Wait on event (1000 ms), `sub_ae50(media)` per registered media, and on flush request call each media's virtual `+0x10` (flush). |
| 2C140 | `int Log::getLevel()` | Returns short from +8 plus pointer +8 (decompiler artefact; UNVERIFIED). |
| 3ADB0 | `bool LogMedia::addRecord(level, item)` | Queue one LogBuffer into the media's linked list (+0xa8/+0xb0), clearing the item's next-pointer for the given level. |
| 3AE50 | `void LogMedia::flushQueue()` | Calls virtual `+0x28` (write) on the head list, then walks and `RefCnt_Release`s all queued items. |
| 3AEF0 | `LogMedia::LogMedia()` | Sets vtable `0x8fe38`, calls `sub_b320`. |
| 38E50 | `int LogBuffer::AddRef()` | `RefCnt_AddRef(this-0x18, "source\\LogBuffer.cpp",100)`. |
| 38EA0 | `bool LogBuffer::formatTimestamp(wchar_t* dst, size_t n)` | Formats the packed SYSTEMTIME at +0x50 with the timestamp format (see §4.3). |
| 38F80 | `LogBuffer* LogBuffer::acquire()` | TLS pool pop, initialises refcount/tag, bumps global `g_allocCount`. |
| 39060 | `void LogBuffer::release(LogBuffer*)` | Returns buffer to TLS pool; if >0x200 cached, frees half via `g_deadList`. |
| 39150 | `void LogBuffer::initTLS()` | Creates the per-thread pool header at TLS+0x18. |
| 391C0 | `void LogBuffer::initPool()` | Creates the global page allocator; allocation size starts 0x400 and doubles until >=0x1000. |
| 39280 | `LogBuffer* LogBuffer::allocFromPool()` | Up to 16 buffers recycled from dead list, else `VirtualAlloc(...,0x3000,PAGE_READWRITE)` chunks; each object prefixed with an 0x18-byte header. |
| 39420 | `LogBuffer::LogBuffer()` | Calls `sub_9440`. |

### AlertSender.cpp

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 2B070 | `void AlertSender::shutdown()` | Unregisters media, closes socket (`INVALID_SOCKET`), WSA event, handle; frees queued alert records. |
| 2B190 | `bool AlertSender::openSocket()` | `socket(AF_INET,SOCK_STREAM,IPPROTO_TCP)`, `WSACreateEvent`, `WSAEventSelect(socket,event,0x33)` (FD_READ/WRITE/CLOSE/CONNECT). |
| 2B220 | `void Assert_FailW(file,line,expr,...)` | Thin wrapper calling `sub_b240`. |
| 2B240 | `void AlertSender::enqueue(file,line,fmt,...)` | Builds a length-prefixed message: WORD + prefix string `DAT_411e8`, WORD + second string `DAT_4126a`, WORD + source-file base name, DWORD line, WORD(wchar count) + formatted text; queues it under CS `0x412f0` if count < max `0x411d0`, else frees it; signals event `0x411c0`. |
| 2B5B0 | `void AlertSender::thread()` | WaitForMultipleObjects(2 events, 1000 ms); on queue/socket events reconnect (`connect` to `sockaddr` at +0x56), `WSAEnumNetworkEvents`, on FD_CLOSE/errors sleep 3000 ms, drop over-limit messages, reset flags and retry. |
| 2B850 | `bool AlertSender::sendQueued(head*)` | Moves the global queue under CS, then `WSASend` each record; frees fully sent records; tolerates WSAEWOULDBLOCK (`0x2733`). |
| 2B9C0 / 2B9F0 | formatting helpers | `vswprintf_s` with sizes 0x104 / 0x40. |

### DaemonConfig.cpp

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 32220 | `void configErrorCallback(file,line,msg)` | Calls the console media's virtual `+0x48` to print an XML-reader error. |
| 32240 | `void DaemonConfig::printAll(config*)` | Iterates the 5-qword descriptor table at `0x9f768`, prints `==== section ====` (line 132) and each option (lines 141/156/164) with its typed format. |
| 324D0 | `void swprintf0(dst, fmt, ...)` | `vswprintf_s(dst,0x30c,fmt,va)`. |
| 32500 | `void fmt(dst,count,fmt,...)` | `_vswprintf_c_l(dst,count,fmt,0,va)` — used everywhere for building strings. |

The XML loading itself lives in `sub_31E50` (Ghidra assigns it to `Channel.cpp`), called from
`RankingDaemon::initLog`.

### MemoryManager*.c / Memory.cpp / DataReaderLib_StlMemory.h

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 3AA70 | `bool PagePool::init(size)` | Validates size in [0x400, arena size], rounds up to power of 2. |
| 3AB60 | `void* PagePool::alloc()` | `VirtualAlloc(arenaSize, 0x3000, PAGE_READWRITE)` on exhaustion, then bumps pointer by the fixed block size. |
| 3ABF0 | `bool StaticPagePool::init(page)` | Sets base=page, end=page+0x800, next=page+0x250. |
| 3AC90 | `void* StaticPagePool::alloc(size, source)` | Align size to 16; if it fits in the 0x5B0 static area bump, else call allocator virtual `+0x18`. |
| 3AD40 | `void StaticPagePool::free(ptr)` | If pointer outside static page, calls underlying allocator virtual `+0x38`. |
| 3AD60 | `PagePool::~PagePool()` | `DeleteCriticalSection`. |
| 3A820…3A920 | `operator new/delete` traps | Five stubs logging `"== CRASH == [memory], do not use this function"` (MemoryManager.h lines 0x70,0x71,0x75,0x76,0x77). |
| 3A960 | `HeapMemoryManager::~HeapMemoryManager()` | `HeapDestroy`. |
| 3A990 | `bool HeapMemoryManager::enableLowFragmentation()` | `HeapSetInformation(...,HeapCompatibilityInformation,2,4)`. |
| 01030 | `void* operator new trap` | `"== CRASH == [memory], DO NOT USE THIS NEW OPERATOR"` (Memory.h:0xa2). |
| 01070 | `RefCntObject::~RefCntObject()` | If refcount != 0 logs `"== CRASH == [ref obj], destructring with not zero reference count, this:0x%p, ref:%d, tag:0x%08x"`; ORs tag with 0xf0. |
| 01110 | `void RefCntObject::dumpHistory()` | Calls `sub_ac70(history, this)`. |
| 01170 | `void operator delete trap` | `"== CRASH == [memory], DO NOT USE THIS DEL OPERATOR"` (Memory.h:0xa5). |
| 011B0 | `void RefCntObject::operator delete trap` | `"== CRASH == [ref obj], DO NOT USE DELETE on RefCntObject, file:%s, line:%d"` (RefCntObject.h:0x89). |
| **01210** | `int RefCnt_AddRef(obj, file, line)` | Asserts ref>=1, LOCK, `++ref@+0xc`, optional history record with op=1. |
| **012F0** | `int RefCnt_Release(obj, file, line)` | Asserts ref>=1, LOCK, `--ref`, history op=2, and when result 0 calls virtual `+8` (destructor with file/line). |

### CrashHandler.cpp

| RVA | purpose |
|---|---|
| 2F0A0 | Recursive directory creation for the fatal log path (`fatal\`). |
| 2F220 | Exception code → ASCII name table (`0xc0000005`→`ACCESS_VIOLATION`, `0xc000ffff`→`USER_ASSERT_FAILED`, … `"?"`). |
| 2F490 | Writes `"\r\n\r\nRegisters:\r\n"` and the RAX..R15 register block to the report file. |
| 2F640 | Loads dbghelp.dll and resolves 10 APIs (see §4.6), sets `SymSetOptions(SymGetOptions()|0x14)`, `SymInitialize(GetCurrentProcess(),0,1)`. |
| 2F7E0 | Writes `"\r\n\r\nCall Stacks:\r\n"`, calls `StackWalk64(0x8664,…)`, `SymFunctionTableAccess64`, `SymGetSymFromAddr64`, `SymGetLineFromAddr64` per frame. |
| 2FB80 | `CrashHandler::CrashHandler()` singleton ctor. |
| 2FC00 | Restores the previous unhandled exception filter. |
| 2FC60 | `CrashHandler::init()` — installs `sub_ffb0` filter, records cwd, sets flags 3 / dump-type 5 / enabled 1, calls `sub_fd40(L".\\log\\")`. |
| 2FD40 | Computes the fatal directory and basename `rankingd(<ts>,<pid>),`. |
| 2FF00 | `Assert_FailA` — `RaiseException(0xc000ffff,1,1,{file,line,description})`, SetEvent(daemon+0x28), Sleep(1000). |
| **2FFB0** | Unhandled exception filter: writes dump(s), text report, registers, call stacks, cleans up. |

### UpdatePerfCounter.cpp

| RVA | purpose |
|---|---|
| 28980 | `UpdatePerfCounter::HandleEvent` — if daemon state in {1,2,7,8} logs `"finish update perf counter, "` and stops; else collects stats via `sub_15a00` and re-arms a 1000 ms timer. |
| 28A20 | `void printUsage(const wchar_t* exe)` — verbatim usage text, `exit(1)`. |
| 333E0 | `bool loadPerfApi()` — LoadLibraryW("advapi32.dll") + 12 GetProcAddress calls. |
| 335D0 | `bool initPerfProvider()` — `PerfStartProviderEx`, `PerfSetCounterSetInfo`. |
| 33700 | `LogFile::LogFile(path)` — constructs file media (also lives in this module). |
| 337E0 | `LogFile::~LogFile()`. |

### PipeConsole.cpp (22 functions)

| RVA | purpose |
|---|---|
| 36D00 | Queue command processor: `"cooldown-req"` → `Daemon::cooldown`, `"reload-req"` → `Daemon::reload`. |
| 36DA0 | Enqueue a parsed command (`argv`, argc) into the command queue at console+0x8c8. |
| 36E60 | Free a command list. |
| 36F00 | `PipeConsole::PipeConsole()` — alloc 0x10a88+ bytes, two lists, critical sections. |
| 37010 / 37030 | dtor / cleanup. |
| 370E0 | `PipeConsole::start()` — init pipes, start command thread (0x8c8) and pipe thread. |
| 37170 | Parse a client command: `state-req2`, `state-req`, `cooldown-req`, `reload-req`; reply `cooldown-ok/fail`, `reload-ok/fail`, `error "invalid cmd"`. |
| 37310 | Frozen-thread detector (every 5 s): logs `"[thread], thread frozen, name:%s, id:0x%08x, frozen-seconds:%d, max-frozen-seconds:%d"`. |
| 37650 | Store reply text at +0x2038 (0x1000 chars) and byte length at +0x2c. |
| 376C0 | Build state text: if daemon state==4 → `"\"%s:%s\" "` for each session, else `"\"%s\" "` for stored messages. |
| 37800 | Reply `"state-ok %s %s"` + state name. |
| 37890 | Reply `"state-ok2 %s %s %s %s"`. |
| 37930 | Pipe I/O thread: WaitForMultipleObjects(4 events,1000), state machine 0=connecting/1=read/2=write 0x2000-byte buffers. |
| 37C70 | Create 4 named pipes `\\.\pipe\bns_daemon_%08x` (PID), 0x2000 in/out buffers, 5 s timeouts. |
| 37DF0 | `ConnectNamedPipe` wrapper with ERROR_PIPE_CONNECTED (0x217) handling. |
| 37E90 | Disconnect + reconnect pipe. |
| 37F00 | Add a frozen-thread entry (name at +2, id at +0x10/0x18). |
| 37FC0 | Free a string list. |
| 38060 | `PipeConsole::shutdown()` — close 4 pipes/events, terminate own threads. |
| 38240 | `swprintf_s` helper (size 0x80). |
| 38270 | dtor wrapper. |

### WindowConsole.cpp / WinServiceConsole.cpp

| RVA | purpose |
|---|---|
| 39440 / 394D0 / 39550 | Window media destructor / wait-for-thread / signal+flush. |
| 39590 | Signal daemon stop event. |
| 395C0 | Window menu "reload" → `Daemon::reload(L"reload-req",1)`. |
| 395F0 | Window menu "cooldown" → `Daemon::cooldown()`. |
| 39610 / 39690 / 396B0 | Window console ctor/dtor/cleanup. |
| 39740 | `WindowConsole::open()` — `LoadLibraryW(L"bsConsole_sv64.dll")`, GetProcAddress ×3, call `CreateConsoleWindow(hModule)` → interface pointer, call its vtable[0] with callbacks; `FreeConsole()`. |
| 39A10 | `WindowConsole::close()` — call console interface vtable[1], `DestroyConsoleWindow`, `FreeLibrary`. |
| 39AE0 / 39B60 / 39C20 / 39CC0 | Write log records to window, `LogWriteW(level,file,line,fmt,...)`, write raw text, notify state. |
| 39CF0 | Service console singleton setter. |
| 39D70 / 39DD0 / 3A0A0 | `SetServiceStatus` helpers (SERVICE_START_PENDING=2, RUNNING=4, STOP_PENDING=3, STOPPED=1). |
| 39E60 | Service `ServiceMain`: parse `--conf`, `RegisterServiceCtrlHandlerW`, report START_PENDING, call `Daemon::start`. |
| 39FF0 | Format an event-log message. |
| 3A060 | Service control handler: `SERVICE_CONTROL_STOP`(1)→SetEvent, others → `reportStatus(current)`. |
| 3A120 | Format `GetLastError` as `"%s (0x%x)"`. |
| 3A1D0 | `writeEventLog(bool isError, msg)` — `RegisterEventSourceW`, `ReportEventW` (type 1 error / 4 info). |
| 3A300 | `--install` implementation: `OpenSCManagerW`, `CreateServiceW`. |
| 3A580 | `--uninstall` implementation: `OpenServiceW`, `ControlService(STOP)`, poll, `DeleteService`. |

### Db.cpp (19 functions)

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 2530 | `bool DbEnv::init(const wchar_t* dsn)` | Allocates the global environment structure, copies the connection string. |
| 26B0 | `void Db::closeAll(unsigned id)` | Frees all connections (id=0 → all, up to 0x29). |
| 27B0 | `DbTransaction* Db::acquireTransaction(...)` | Pops a transaction from the free list of DB id or allocates 0x28 bytes; calls `sub_3070`. |
| 28D0 | `void Db::releaseTransaction(DbTransaction*)` | `SQLFreeStmt(0/2/3)`, returns transaction to free list. |
| 29A0 | `void Db::timestampToTm(short*)` | Converts ODBC SQL_TIMESTAMP_STRUCT to `tm`, calls `_mktime64`. |
| 2A30 | `void Db::diag(handleType, handle, contextFmt, ...)` | `SQLGetDiagRecW` loop, logs `"%s: [%d] %s, %s"` for each record. |
| 2BA0 / 3380 / 33B0 | diagnostic wrappers for env / connection / statement handles. | |
| 2BE0 | `bool DbEnv::open()` | `SQLAllocHandle(SQL_HANDLE_ENV)`, `SQLSetEnvAttr(SQL_ATTR_ODBC_VERSION, SQL_OV_ODBC3=3)`. |
| 2CC0 | `void DbConnection::closeAllStatements()` | Drains statement list, `sub_3230` each. |
| 2D70 | `bool DbTransaction::Prepare(const wchar_t* sql)` | `SQLPrepareW(stmt, sql, SQL_NTS=-3)`, logs `"SQLPrepare(%s)"` on failure. |
| 2E20 | `bool DbTransaction::BindParam(...)` | `SQLBindParameter`, logs `"SQLBindParameter(%d, %d, %d, %d, %d, %d, %p, %d, %p)"`. |
| 2F60 | `bool DbTransaction::Execute()` | `SQLExecute`, logs `"SQLExecute()"`. |
| 2FE0 | `int DbTransaction::Fetch()` | `SQLFetch`; returns 1 on SQL_SUCCESS, 0 on SQL_NO_DATA, 0xffffffff on error; logs `"SQLFetch()"`. |
| 3070 | `bool DbConnection::connect(...)` (entry) | Checks `SQLGetConnectAttr(SQL_ATTR_AUTOCOMMIT)`, connect + initStatement. |
| 3120 | `bool DbConnection::connect(connStr)` | `SQLAllocHandle(SQL_HANDLE_DBC)`, `SQLDriverConnectW(...,SQL_NTS,...)`, logs `"SQLDriverConnect()"`. |
| 3230 | `void DbConnection::close()` | `SQLFreeStmt`, `SQLFreeHandle(STMT/DBC)`, `SQLDisconnect`. |
| 32C0 | `bool DbConnection::initStatement()` | `SQLAllocHandle(SQL_HANDLE_STMT)`, `SQLSetStmtAttrW(7)`, `SQLSetStmtAttrW(0,10)`. |

`BindCol`, transaction begin/commit/rollback and "acquire transaction" logging are **inlined into
RankingDB methods** (e.g. `RankingDB::LoadActivatedSeason` at RVA `0x17c40`), not standalone
functions in Db.cpp; see the strings in §4.9.

## 3. Data structures

### 3.1 Daemon object (`g_daemon` @ `0xa0b70`)

Declared size ~0x740+ bytes. Offsets used by the framework:

| offset | type | meaning |
|---|---|---|
| +0x00 | vptr | derived vtable `0x7eca0` |
| +0x08 | Console* | console media object (text/window/service) |
| +0x10 | Log* | log object (0x20+ bytes) created in `sub_292d0` |
| +0x18 | void* | extra handle (critical-section/allocator) |
| +0x20..0x27 | DWORD | daemon state (see §6.3), updated under console+0x30 CS |
| +0x28 | HANDLE | daemon stop event (`WaitForSingleObject` in timers) |
| +0x38 | ULONGLONG | `GetTickCount64()` at construction (uptime base) |
| +0x40 | DWORD | tick counter (reset in `run`) |
| +0x48 | __time64_t | daemon start time (used for log file name) |
| +0x53 | in_addr | internal IPv4 |
| +0x58 | wchar_t[20] | version string `"0.0.210.92"` (written by `sub_2a100`, qword index +0xb) |
| +0x5e | wchar_t[0x104] | config file / config directory (byte offset 0x2f0) |
| +0xe0 | uint32 | configured internal-IP network mask (OR-ed with adapter addresses) |
| +0xe1 | uint32 | configured public-IP network mask |
| +0xe2 | byte | "use internal-IP configuration" flag |
| +0x29c | wchar_t[20] | public address string |
| +0x2a4/0x2ac/0x2b4 | qwords | reserved address slots |
| +0x2c4 | in_addr | public IPv4 (`*(in_addr*)(daemon+0x2c4)`) |
| +0x2c8 | wchar_t[20] | internal address string (written as qword index `+0x59` in decomp) |
| +0x718 | timer queue | global timer list |
| +0x720 | CRITICAL_SECTION* | timer queue lock |
| +0x728 | RankingDaemonConfig* | config object (section values at +0x10,+0x18,+0x30,+0x38,+0x50) |
| +0x848 | PerfCounterSet* | perf instance wrapper |
| +0x850 | LogFile* | file log media |

### 3.2 Daemon vtable (base `0x8a710`, derived `RankingDaemon` `0x7eca0`)

Slots used by the base (from `sub_296C0`, `sub_294B0`, `sub_295D0`) and their derived targets:

| slot | base meaning (inferred) | derived target @0x7eca0 |
|---|---|---|
| +0x00 | destructor | sub_156d0 |
| +0x08 | `GetServiceName()` → `"BnS ranking"` | sub_15270 (returns string @`0x7cbf0`) |
| +0x10 | `GetLogTag()` → `"rankingd"` | sub_15250 (returns string @`0x7cbb8`) |
| +0x18 | `GetName()` → `"RankingDaemon"` | sub_15260 (returns string @`0x7cbd0`) |
| +0x20 | `GetDescription()` → `"Blade&Soul Ranking Daemon"` | sub_15280 (returns string @`0x7cc10`) |
| +0x28 | `getTimerInterval()` → 1000 (ms) | sub_15900 |
| +0x30 | `getTimerMaxTime()` → 30 (s) | sub_15910 |
| +0x38 | `getWorkerThreadCount()` → 0 | sub_157f0 |
| +0x40 | `bool initLog()` | `RankingDaemon::initLog` |
| +0x48 | `void setStatus(int)` (logs/console update) | sub_53f60 |
| +0x50 | `bool initialize()` | `RankingDaemon::initialize` |
| +0x58 | `bool initNetwork()` | `RankingDaemon::initNetwork` |
| +0x60 | `bool onStart()` | `RankingDaemon::onStart` |
| +0x68 | `void shutdown()` | `RankingDaemon::shutdown` |
| +0x70 | `bool reload(file,param)` | `RankingDaemon::reload` |
| +0x78 | `bool cooldown()` | `RankingDaemon::cooldown` |

The base vtable at `0x8a710` has a single "pure virtual called" stub `sub_5bb60` in slots +8..+0x70,
confirming these are all abstract.

### 3.3 Log object (vtable `0x8acf0`)

| offset | meaning |
|---|---|
| +0x00 | vptr |
| +0x08 | (worker thread / handle) |
| +0x10 | current time (copied from log owner) |
| +0x20 | owner (console) |
| +0x28 | `enabled` byte; +0x30 `running` byte; +0x31 `flushRequested`; +0x38 event handle |
| +0x40..0x88 | 9 registered media pointers |
| +0x88 | media count (max 9, `0x3c` is a different cap in `init`) |
| +0x90..0xe8 | 12 per-level list heads (8 bytes each, starting at +0x90 with stride 8) |
| +0xf0..0x11c | 12 per-level media counters (`>0` means "log this level") |

`LogMedia` base: +8 = index, +0x10 CRITICAL_SECTION, +0x20 per-level next pointers,
+0x70..0x7b = 12 one-byte "supports level" flags, +0x80/+0xa8/+0xb0 queue CS/head/tail.

### 3.4 LogBuffer (TLS, vtable `0x8ef20` root; size 0x8e+0x7b8*2+…)

| offset | meaning |
|---|---|
| +0x00 | vptr; +0x08 refcount; +0x0c tag |
| +0x10 | history pointer (RefCntObject base) |
| +0x50 | packed SYSTEMTIME (two qwords: year/month/day/dow, hour/min/sec/ms) |
| +0x68 | SYSTEMTIME (16 bytes, used by text console; `GetLocalTime` writes here) |
| +0x78 | level (int) |
| +0x80 | source file name (`wchar_t*`) |
| +0x88 | line number (int; assembly `mov [rbx+0x88],r9d` in `sub_39b60`) |
| +0x8c | flag byte |
| +0x8e | formatted message `wchar_t[0x7b8]` (1958 wchar) |

### 3.5 LogFile media (vtable `0x8dee8`)

+0x08 index (-1); +0x10 CRITICAL_SECTION; +0x70 flags (12×1 enabled); +0xb8 buffer size (default 8000);
+0xbc capacity (doubling); +0xc0 used bytes; +0xc8 (buffer pointer is a qword at byte 200); +0xd0 base
filename (allocated); +0xd8 code page; +0xdc rotation mode (2 = hourly); +0xe0 file-instance counter;
+0xe8 next rotation time; +0xf0 rotation interval seconds; +0xf8 last generated file name;
+0x300 last filename copy.

### 3.6 RefCntObject

| offset | meaning |
|---|---|
| +0x00 | vptr (slot +8 = destructor `(obj,file,line)`) |
| +0x08 | tag (DWORD; high half comes from caller often) |
| +0x0c | reference count (int) |
| +0x10 | refcnt-history descriptor (`RefCntHistory*` in derived objects) |

History entry (0x20 bytes): +0 time (time64), +8 source file (wchar_t*), +0x10 line (int),
+0x14 thread id (DWORD), +0x18 ref (short), +0x1a op (1=addref,2=delref).

### 3.7 AlertSender

Globals: `0x41180` vtable `0x8aae8`; +8 old exception filter; +0x10 current directory;
+0x218 flags; +0x21c dump type; +0x220 enabled; +0x56 sockaddr_in (port at +0x58);
socket +0x30, WSA event +0x38, thread handle +0x40; queue CS +0x170, head/tail/count +0x198/0x1a0/0x1a8;
max queue length `0x411d0` (1000), event `0x411c0`, prefix strings `0x411e8`/`0x4126a`.

### 3.8 CrashHandler (global @ `0xa0b90`)

+8 old filter; +0x10 cwd; +0x218 report flags (1=registers,2=callstack,4=dumps);
+0x21c MINIDUMP_TYPE flags; +0x220 enabled. Fatal dir string @ `0xa05b0`, basename @ `0xa07c0`.

dbghelp API table (16-byte stride starting at `0xa0?` — see `sub_2f640`): +0 options,
+2 (word) options, +4 hModule, +8 SymInitialize, +0xc SymCleanup, +0x10 StackWalk64,
+0x14 SymFunctionTableAccess64, +0x18 SymGetModuleBase64, +0x1c SymGetSymFromAddr64,
+0x20 SymGetLineFromAddr64, +0x24 SymGetOptions, +0x28 SymSetOptions, +0x2c MiniDumpWriteDump.

### 3.9 Perf API table and provider

Globals `0xa1368` (advapi32 HMODULE), `0xa1370..0xa13c8` = 12 function pointers in this order:
`PerfStartProviderEx, PerfStopProvider, PerfSetCounterSetInfo, PerfCreateInstance, PerfDeleteInstance,
PerfSetULongCounterValue, PerfSetULongLongCounterValue, PerfSetCounterRefValue,
PerfIncrementULongCounterValue, PerfIncrementULongLongCounterValue, PerfDecrementULongCounterValue,
PerfDecrementULongLongCounterValue`. Provider handle `0xa1360`, enabled flag `0xa0bb1`.
Provider GUID @ `0x9f160` = `{37C2A0FB-1E4E-49E4-A3C3-634F807042DE}`; counter-set GUID
@ `0x9f150` = `{488D65D1-BF0E-4563-B109-B09A134826E1}`; instance name format `ranking_%d` (PID).

### 3.10 PipeConsole object

Size >0x10a88. +0x08 thread; +0x10 time; +0x20 owner; +0x28 running flag; +0x30 CS;
+0x38 event; +0x60 frozen-thread list head, +0x278 tail; +0x490 second list head, +0x6a8 tail;
+0x8c0 frozen-thread detector enabled; +0x8c4 max frozen count; +0x8c8 command-queue head;
+0x8f0 command thread flag; +0x9c8.. first pipe handle / overlapped; pipe records stride 0x4038;
+0xa88 four pipe events; +0x2038 reply buffer (0x1000 wchar); +0x2c reply byte length;
+0x29e0 write buffer (0x2000 bytes).

### 3.11 Db structures

`DbEnv`: global @ `0xa0c58`: +0 DSN string (wchar_t*), +8 CS, +0x30 free transaction list head.
ODBC env handle @ `0xa0c48`. Per-DB-id array @ `0xa0c50` (41 ids, 0..0x28), each 0x38-byte
`DbConnection`: +0 id, +8 DBC handle, +0x10 STMT handle, +0x18 bound-column flag, +0x19 prepared flag,
+0x20 circular list links, +0x30 statement list head. `DbTransaction` (0x28 bytes): +0 db id,
+4 STMT handle, +8/+0x10 list links, +0x18 bound-column flag, +0x19 prepared flag, +0x20 next.

## 4. Externally visible behaviour

### 4.1 Command line (verbatim) and run modes

`main` (`sub_28C80`, `Memory.cpp`) checks `--version` **first**, over all arguments:

```
<name>\n
Blade&amp;Soul Ranking Daemon\n
RankingDaemon service 0.0.210.92 / PlatformBinary server 0.0.210.359\n
```
(format `L"%s %s %s / PlatformBinary server %s\n"`; the first `%s` is `GetName()` =
`"RankingDaemon"`, the second is the literal `L"service"`, the third is the daemon version
`"0.0.210.92"` at daemon+0x58), then `exit(0)`.

If a console window exists, the options are scanned case-insensitively (`_wcsicmp`):

* `--help` → `printUsage()` then `exit(1)`.
* `--text` → run mode 1.
* `--window` → run mode 2 (also the default).
* `--install [<postfix>] [<confdir>]` → `sub_3a300(argv[i+1], argv[i+2])`, `exit(0)`.
* `--uninstall [<postfix>]` → `sub_3a580(argv[i+1])`, `exit(0)`.
* `--conf<path>` (prefix match with `_wcsnicmp`, then skip `len("--conf")+1` wchar, i.e. `--conf=...`)
  → stored as the daemon config path (`daemon+0x2f0`).
* anything else → `printUsage()`/`exit(1)`.
* `--window-exitcmd` is **listed in the usage text but has no case in the parser** — verified by the
  assembly of `sub_28C80` (`28f50`–`2904d`). It would be rejected as an unknown option.
  UNVERIFIED: whether an older build used it for the window-console exit command.

`printUsage()` (RVA `0x28a20`) writes exactly:

```
Usage: %s [<option>]\n
      %s\n        : this screen.\n          (for --help)
      %s\n        : version.\n              (for --version)
      %s\n        : window console mode. DEFAULT\n   (for --window)
      %s\n        : window console mode and exit cmd\n  (for --window-exitcmd)
      %s\n        : text console mode.\n    (for --text)
      %s [<postfix>] [<confdir>]\n
        : install service [with service name <postfix>] [with config dir <confdir>].\n
      %s [<postfix>]\n
        : uninstall service [with service name <postfix>].\n
```
where `%s` is the option literal; the printf format strings are
`L"Usage: %s [<option>]\n"`, `L"      %s\n"`, `L"        : this screen.\n"`, etc. (see §2).

Run modes: `0` = Windows service (no console window), `1` = text console (0x8c8-byte console object),
`2` = window console (0x118-byte console object). Selection: no console window → 0; otherwise `2`
unless overridden. In service mode the CLI is not parsed at all.

### 4.2 Startup / shutdown log lines (all verified against real logs)

`Daemon::run` (`sub_296C0`) emits, with tag = daemon tag `[rankingd]`, function-name argument:

| source line | level | format string / real example |
|---|---|---|
| `Daemon.cpp:...` | 0 | `L"[%s], starting, daemon: %s, version: %s"` (console-media variant) |
| `Daemon.cpp:483` | 1 (debug) | `L"[%s], Starting, daemon: %s, version: %s, desc: %s"` → `2026/08/25-06:54:58.521,Daemon.cpp,483,(debug),[rankingd], Starting, daemon: Blade&Soul Ranking Daemon, version: 0.0.210.92, desc: Blade&Soul Ranking Daemon` |
| `Daemon.cpp:484` | 1 (debug) | `L"[%s], Network Configuration, daemon: %s, hostname: %s, public: %s, internal: %s"` → `... hostname: WIN-TCL813L8OKK, public: 0.0.0.0, internal: 192.168.88.240` |
| `Daemon.cpp:530` (`0x212`) | 1 | `L"[%s], start, daemon: %s, version: %s, loading time: %I64d"` → `..., loading time: 5203` (ms since `GetTickCount64` base) |
| `Daemon.cpp:558` | 1 (console media) | `L"[%s], start, daemon: %s, version: %s"` |
| `Daemon.cpp:571` (`0x21a`) | 1 | `L"[%s], stop, daemon: %s, version: %s"` |
| `Daemon.cpp:578` (console media) | 1 | `L"[%s], stopping, daemon: %s, version: %s"` |
| `Daemon.cpp:650` (console media) | 1 | `L"[%s], stopped, daemon: %s, version: %s"` |
| `Daemon.cpp:...` | 0 | `L"[%s], log initialize failed, daemon: %s"`, `L"[%s], initialize error, daemon: %s"`, `L"[%s], network initialize error, daemon: %s"`, `L"[%s], onStart fail, daemon: %s"` |
| `Daemon.cpp:992` (`0x3e0`) | 1 | `L"[%s], no wait; wait interval is less than threshold, wait: %d, threshold: %d"` (seen with negative `wait` and `threshold: 0`) |
| `Daemon.cpp:0x16a` (=362) | 0 | `L"[%s], reload failed; not running"` |
| `Daemon.cpp:399` | 0 | `L"[%s], cooldown failed; not running"` |
| `Daemon.cpp:0x1ab` | 0 | `L"[%s], service control dispatcher faild, daemon: %s, code: %s"` |

Network addresses are chosen by `sub_2a370`: adapter enumeration via `GetAdaptersAddresses`
(WSAStartup 2.2 + gethostname); private ranges get priority
(10/8 → priority 3, 172.16/12 → 2, 192.168/16 → 1), link-local 169.254/16, loopback 127/8 and
multiclass 224/4+ are rejected; a configured mask (daemon+0xe0/+0xe1) can pin an address.
If no internal address, the public one is reused and a level-0 line is printed.

State transitions call vtable `+0x48` with 3 (STARTING), 4 (RUNNING), 2 (STOPPING), 1 (STOPPED),
7 (COOLDOWNING), 8 (COOLDOWNEND), 9 (RELOADING) and the console's `SetState` with the same value.
Reload via the manage channel logs `RankingDaemon.cpp,903,(debug),[rankingd], RankingDaemon::reload; reload(reload-req) success`.

Timers: `timer-interval` (config, ms, default 1000) and `timer-max-time` (sec, default 30) feed
`FUN_7ff6bf9d8400(timer, interval, workerCount*(1000/interval)+1)`; `timerLoopSimple` wakes every
600 seconds (10 min), `timerLoop` uses `WaitForSingleObject` with the computed deadline and
signals shutdown after 2 missed 10-minute ticks.

### 4.3 Log formats, file naming and rotation

Per-line composition (`sub_342f0`/`sub_34560`):

```
timestamp  +  <basename>.<ext> + "," + <line> + "," + "(<level>)," + <message> + "\r\n\0"
```

Exact format strings:

* timestamp: `L"%04d/%02d/%02d-%02d:%02d:%02d.%03d%s%s"` with args
  (year, month, day, hour, minute, second, millisecond, `L","`, `L""`), sourced from the packed
  SYSTEMTIME; the two trailing `%s` are a comma and an empty string (verified in the assembly at
  `0x34381`/`0x3438d`). Example prefix: `2026/08/25-06:54:58.521,`.
* file: `L"%s%s,"` applied to the filename+extension from `_wsplitpath_s` → `Daemon.cpp,`.
* line: `L"%d,"`.
* level: `L"(%s),"` with the string table at `0x9e280`; level 12 → empty.
* message: the already-formatted text from LogBuffer+0x8e (up to 0x7b8 wchar).
* terminator written byte-by-byte: `0x0d`, `0x0a`, `0x00` (CRLF + NUL).

Real line: `2026/08/25-06:54:58.521,Daemon.cpp,483,(debug),[rankingd], Starting, ...`.
`[rankingd]` is part of the message format, not a separate column.

File name base (from `sub_338a0`, log start time = daemon+0x48, PID = `GetCurrentProcessId`):

```
L"%s(%04d%02d%02d-%02d%02d%02d,%05d)"  →  "rankingd(20260825-065458,17564)"
```

then per write (`sub_33bb0`) the current rotation time (`tm_year..tm_hour`, `tm_min` snapped to
0) appends one of:

* rotation mode 0 → `L"%04d%02d%02d-%02d_%02d"` (quarter-hour, 15-min buckets),
* mode 1 → same format with 30-min buckets,
* mode 2 (default) → `L"%04d%02d%02d-%02d"` → `20260825-06`,
* mode 4 → `L"%04d%02d%02d-%02d%02d%02d"`.

Finally `L".log"` (or `L"_%03d.log"` with instance counter when the previous file could not be
created). Complete example: `rankingd(20260825-065458,17564)20260825-06.log`.
Rotation intervals (`sub_338a0`): mode0 = 900 s, mode1 = 0x708 (1800 s), mode2 = 0xe10 (3600 s),
mode3 = 60 s. Rotation happens when `nextBoundary <= time(NULL)`; the file name shows the hour
of the current rotation period, i.e. a **new file at each hour boundary** (`tm_min=tm_sec=0`).
If `CreateFileW` fails, up to 100 retries with `Sleep(100)`; on failure increment `_%03d` suffix
and log `L"[log], file create error, fname:%s, error:%d, trycount:%d"` via Assert. Write is
`CreateFileW(GENERIC_WRITE, FILE_SHARE_READ|WRITE, CREATE_ALWAYS=4, FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN(0x80))`,
`SetFilePointer(...,FILE_END)`, `WriteFile` of the whole accumulated buffer, `CloseHandle`.
Directory creation is recursive via `_wsplitpath_s`/`CreateDirectoryW`, ignoring `ERROR_ALREADY_EXISTS(0xb7)`.

Media: `RankingDaemon::initLog` registers the **console media first**, then the **file media**.
LogFile enables all 12 level flags. Console level flags are a static int table at `0x692f8` =
`[2,3,5,4,0,0,0,0,0,0,0,0]` for levels 0..3 — the values are colour IDs (level 0 error=2,
level 1 debug=3, level 2 trace=5, level 3 notice=4). Console output uses the bsConsole interface
`vtable+0x68` (write text) and `+0x70` (write log record); colours are supplied by bsConsole from
the level. No other colour constants are present in the exe.

### 4.4 Alerts

Alerts are **not e-mail**. `AlertSender` opens a raw TCP socket to the address in its own
`sockaddr_in` (configured elsewhere; the only config string found is `alert-sender`, but its load
site is not in the supplied files — UNVERIFIED where the host/port come from).
Outgoing record layout assembled in `sub_2b240`:

```
WORD len1 ; bytes1 (global prefix string @0x411e8)
WORD len2 ; bytes2 (global string @0x4126a)
WORD lenF ; bytes of basename(file) (UTF-16)
DWORD line
WORD lenM ; bytes of vswprintf_s(fmt, ...) (UTF-16)
```

Queue: global singly linked list protected by CRITICAL_SECTION `0x412f0`, bounded by
`0x411d0` = 1000 entries, signalled with event `0x411c0`. Sender thread waits on the queue event
and the socket WSA event (1000 ms), uses `WSAEnumNetworkEvents`, `WSASend` (overlapped=0),
reconnects on FD_CLOSE with `Sleep(3000)`, tolerates WSAEWOULDBLOCK. No SMTP API, no mail headers,
no "To:" strings exist in the binary. The brief's `"%s%s,"` alert format string does **not** occur
in this binary (the only `(%s),` / `%s%s,` strings belong to logging); it is likely a different
build — UNVERIFIED.

### 4.5 Crash report and dumps

On unhandled exception (`sub_2ffb0`):

* If `*(int*)ExceptionRecord == -0x3fffff03` (STATUS_STACK_OVERFLOW), prints the three
  `OutputDebugStringW` banner lines (`***************************************`,
  `** EXCEPTION_STACK_OVERFLOW occurred **`).
* Builds `rankingd(<threadName>(<tid>),<YYYYMMDD-HHMMSS>)` where thread name comes from TLS or
  `Main`; formats with `L"%sMain(%d)"` / `L"%s%s(%d)"` then `L",%Y%m%d-%H%M%S"`.
* Creates three files in `<log-path>\fatal\` (recursively created, see `sub_2f0a0`):
  * `<base>.log` — open `GENERIC_WRITE, share 0, OPEN_ALWAYS(4), 0x80000000 (FILE_FLAG_WRITE_THROUGH)`;
  * `<base>,tiny.dmp` — only when dump flags `&2`: `MiniDumpWriteDump(...,1)` (MiniDumpNormal);
  * `<base>.dmp` — always when dumps are enabled: `MiniDumpWriteDump(..., dumpFlags)`.
* Report text (ASCII, CRLF): `Time: %s\r\n` (time from `strftime("%Y/%m/%d %H:%M:%S")`),
  `Code: %s [%08X]\r\n` (name from `sub_2f220`), `Address: %016p %s [%04X:%016I64X]\r\n`
  (module, ordinal, RVA via the PE export directory), for asserts also
  `Assert Failed: %s, %d\r\n` and `Assert Description: %S\r\n`, else `Crashed at ` +
  `%s() + %I64d byte(s)` / ` {%s, line %d}` / ` {%s, line %d + %d byte(s)}`, and for access
  violations `Access Violataion: %s 0x%Ix\r\n` (typo in original).
* If flags bit 1 set: `\r\n\r\nRegisters:\r\n` + `RAX=… RBX=… RCX=… RDX=…\r\n` … `R14=… R15=…\r\n`.
* If flags bit 2 set: `\r\n\r\nCall Stacks:\r\n`, then for each `StackWalk64(0x8664,…)` frame:
  `0x%016I64X`, `  %s`/`  %s() + %I64d byte(s)`, `\r\n\t[0x%016I64X 0x%016I64X 0x%016I64X 0x%016I64X]`,
  `\r\n\t{%s, line %d}` / ` + %d byte(s)`, `\r\n\r\n`.
* dbghelp functions loaded by name: `SymInitialize, SymCleanup, StackWalk64,
  SymFunctionTableAccess64, SymGetModuleBase64, SymGetSymFromAddr64, SymGetLineFromAddr64,
  SymGetOptions, SymSetOptions, MiniDumpWriteDump`; options set to `SymGetOptions()|0x14`.
* `Assert_FailA` raises `0xc000ffff` with `{file, line, description}`; the filter recognises it.

Dump-type mapping (config `dump-type`, written into crash handler by initLog):

| config value | `dumpFlags` at +0x21c | effect |
|---|---|---|
| < 0 | unchanged (5 from init) | dumps disabled (`flags@0x218` stays 3, no dump bit 4) |
| 0 or 1 | `0x105` = `WithDataSegs(1)|WithHandleData(4)|WithProcessThreadData(0x100)` | full `.dmp` only |
| 2 | `0x147` = adds `WithFullMemory(2)|WithIndirectlyReferencedMemory(0x40)` | full `.dmp` + `,tiny.dmp` |

### 4.6 Performance counters

Provider/counter set come from `RankingDaemon.man` (read-only reference): provider
`RankingDaemon`, GUID `{37C2A0FB-1E4E-49E4-A3C3-634F807042DE}`, counter set
`BnS.RankingDaemon` GUID `{488D65D1-BF0E-4563-B109-B09A134826E1}`, `multipleAggregate`.
Instance name `ranking_%d` (PID). All 10 manifest counters are updated every second by
`sub_15a00` via `PerfSetULongLongCounterValue(provider, instance, id, value)` reading globals:

| id | manifest name | value source (global RVA) |
|---|---|---|
| 1 | Pc Count | `0xa0b80` |
| 2 | InsertScoreJobCountPerSec | `0xa0bc0` |
| 3 | InsertScoreRemainCount | `0xa0c00` |
| 4 | InsertSkipListCountPerSec | `0xa0c40` |
| 5 | UpdateSkipListCountPerSec | `0xa0dc0` |
| 6 | DeleteSkipListCountPerSec | `0xa0e00` |
| 7 | SearchSkipListCountPerSec | `0xa0e40` |
| 8 | LookupSkipListCountPerSec | `0xa0e80` |
| 9 | LookupSkipListMaxDuration | `0xa0ec0` |
| 10 | MakeRankingListMaxDuration | `0xa0f00` |

Errors: `L"[perf-counter], cannot initialize performance counter"` (line 0x199),
`L"[perf-counter], cannot create performance counter instance, name:%s"`,
`L"[perf-counter], cannot initialize performance counter instance, name:%s"`.
Timer tag/function strings: `L"update perf timer"`, `L"UpdatePerfCounter::HandleEvent"`,
`L"[%s], %s; finish update perf counter, "` (level 1, file `UpdatePerfCounter.cpp` line 0x16).

### 4.7 Pipe console protocol

Pipe name: `L"\\\\.\\pipe\\bns_daemon_%08x"` with `GetCurrentProcessId()` → e.g.
`\\.\pipe\bns_daemon_00005408` (4 concurrent instances, `CreateNamedPipeW` flags `0x40000003`
= PIPE_ACCESS_DUPLEX|OVERLAPPED, mode 6 = PIPE_TYPE_MESSAGE|READMODE_MESSAGE, 4 max instances,
0x2000 in/out buffers, 5000 ms default timeout).

Client commands (case-insensitive, parsed with `CommandLineToArgvW`):
`state-req2`, `state-req`, `cooldown-req`, `reload-req`.

Replies (exact literals):
`state-ok %s %s`, `state-ok2 %s %s %s %s`, `cooldown-ok`, `cooldown-fail`, `reload-ok`,
`reload-fail`, `error "invalid cmd"`. State names (table `0x9e340`):
`UNKNOWN, STOPPED, STOPPING, STARTING, RUNNING, INVALID, FLUSHING, COOLDOWNING, COOLDOWNEND, RELOADING`.
When state == RUNNING, `state-ok` also contains quoted session names: format `L"\"%s:%s\" "`
(with tag/name pairs) for the session list, otherwise `L"\"%s\" "` for pending messages.
Reply buffer at console+0x2038 (0x1000 wchar), length in bytes at +0x2c.

`reload-req` / `cooldown-req` from the pipe are queued (sub_36da0) and executed by the command
thread (sub_36d00); the window console triggers the same `Daemon::reload`/`cooldown` methods
directly. Logging: `[pipe-console], cannot start pipe command process thread, error:%d`,
`[pipe-console], cannot start pipe thread, error:%d`, `... WaitForMultipleObject error...`,
`... connect failed...`, `... cannot initialize pipe; create event failed...`,
`... create named pipe failed...`, `... ConnectNamedPipe failed...`,
`... disconnect named pipe failed...`, `... invalid pipe state, state:%d`,
`[pipe-console], invalid request, cmd:%s`.

### 4.8 Window and service consoles

`WindowConsole::open` loads `bsConsole_sv64.dll`, resolves `GetInterfaceVersion`,
`CreateConsoleWindow`, `DestroyConsoleWindow` via `GetProcAddress`, calls `CreateConsoleWindow(hModule)`
to obtain an interface pointer, then calls its **vtable slot 0** with (in order):
`this=console, 0, daemonName1, daemonName2, 0, stopCallback(sub_9590),
&reloadEnabledFlag(+0xe8), &cooldownEnabledFlag(+0xf8), 0, &menuCallbacks(+0x108)`.
Menu callbacks at +0xe8..+0x110: reload enabled (=1), `sub_95c0` (reload), cooldown enabled (=1),
`sub_95f0` (cooldown), `sub_5450` (state callbacks at +0x108/+0x110). Window output uses
interface vtable slots `+0x68` (print text, with `10000` argument), `+0x70` (write log record).
`GetInterfaceVersion` is retrieved but **not checked** in this build (UNVERIFIED why).
After creating the window the process calls `FreeConsole()`.

Service glue (`WinServiceConsole.cpp`):
* `ServiceMain`: `GetCommandLineW`/`CommandLineToArgvW`, scans for `--conf` and copies
  `argv[i]+7` to daemon config path; `RegisterServiceCtrlHandlerW(serviceName, sub_9cc0)`;
  `SERVICE_STATUS` with `dwServiceType=0x10` (SERVICE_WIN32_OWN_PROCESS), `dwCurrentState=2`
  (START_PENDING), then reports 4 (RUNNING, via `sub_9dd0`) on success or 1 (STOPPED) on failure;
  calls `Daemon::start`. Error strings: `L"RegisterServiceCtrlHandler failed"`,
  `L"SetServiceStatus failed"`, `L"reportStatusToSCManager(SERVICE_START_PENDING) failed"`,
  `L"Daemon Start failed"`.
* Control handler: `SERVICE_CONTROL_STOP`(1) → `SetEvent(daemon+0x28)`; others → report current
  status; also `SERVICE_CONTROL_PARAMCHANGE`-style reload/cooldown messages are routed through
  the daemon state machine (see `sub_3a060`).
* `--install`: uses `GetServiceName()` (`"BnS ranking"`, vtable +8) + postfix as service name and
  `GetDescription()` (`"Blade&Soul Ranking Daemon"`, vtable +0x20) + postfix as display name;
  `OpenSCManagerW(0,0,0xf003f)`; `CreateServiceW(hSCM, name, display, 0xf01ff,
  SERVICE_WIN32_OWN_PROCESS(0x10), SERVICE_DEMAND_START(3), SERVICE_ERROR_NORMAL(1),
  L"\"<full exe path>\" \"--conf=<confdir>\"", 0,0,L"",0,0)`.
  Messages: `L"OpenSCManager failed - %s\n"`, `L"CreateService failed - %s\n"`,
  `L"[%s] was registered.\n"`, `L"Unable to register [%s] - %s\n"`.
* `--uninstall`: `OpenServiceW`, `ControlService(SERVICE_CONTROL_STOP)`, `Sleep(1000)`,
  poll `QueryServiceStatus` while state==3, `DeleteService`. Messages `L"Stopping [%s]..."`,
  `L"\n[%s] was stopped.\n"`, `L"\nFailed to stop [%s].\n"`, `L"[%s] was unregistered.\n"`,
  `L"OpenService failed - %s\n"`, `L"DeleteService failed - %s\n"`.

### 4.9 ODBC wrapper: exact strings and semantics

Common diagnostic loop (`sub_2a30`): `SQLGetDiagRecW(type, handle, recNo, state, nativeError, msg, ...)`
while return != 100 (NO_DATA) and != -1; logs (level 0, file `source\Db.cpp`, line 0xba):

```
L"%s: [%d] %s, %s"   (context format, native error, SQLSTATE, message)
```

Other verbatim strings: `L"Invalid DB ID, %d, %p"`, `L"SQLAllocHandle(SQL_HANDLE_ENV)"`,
`L"SQLSetEnvAttr(SQL_ATTR_ODBC_VERSION, %d)"`, `L"SQLAllocHandle(SQL_HANDLE_DBC, %p)"`,
`L"SQLDriverConnect()"`, `L"SQLAllocHandle(SQL_HANDLE_STMT, %p)"`,
`L"SQLPrepare(%s)"`, `L"SQLBindParameter(%d, %d, %d, %d, %d, %d, %p, %d, %p)"`,
`L"SQLExecute()"`, `L"SQLFetch()"`, `L"SQLBindCol(%d, %d, %d, %p, %p)"`,
`L"DbTransaction::BindCol(), Not initialized"`, `L"DbTransaction::Prepare(), Not initialized"`,
`L"DbTransaction::Prepare(), Already called"`, `L"DbTransaction::BindParam(), Not initialized"`,
`L"DbTransaction::BindParam(), Not prepared"`, `L"DbTransaction::Execute(), Not initialized"`,
`L"DbTransaction::Fetch(), Not initialized"`,
`L"DbConnection::connect(%p), Environment is not initialized"`,
`L"DbConnection::initStatement(), Connection is not initialized"`.
RankingDB callers add `[%s], %s; failed to acquire transaction, dbId:%d` and
`[%s], %s; failed to prepare sql, query:%s` / `... failed to execute stored procedure, dbRetValue:%d`.

Return-code convention: most methods return `1` on success (including SQL_SUCCESS_WITH_INFO=1),
`0` on failure; `Fetch` returns `1` = SQL_SUCCESS, `0` = SQL_NO_DATA, `0xffffffff` = error.
`SQLSetStmtAttrW(stmt, SQL_ATTR_CURSOR_TYPE=7, ...)`, `SQLSetStmtAttrW(stmt, attr=0, 10)`.

`cert-file` handling (`RankingDaemon::initialize`, RVA `0x15e10`): `fopen_s(&f, path, "rb")`,
`fread(buf,1,1000,f)`, `fclose`, then `MultiByteToWideChar(CP_ACP,0,buf,-1,wbuf,0x3ff)`.
The resulting wide string is the ODBC connection string passed to `SQLDriverConnectW` (via
`DbEnv::init`/`DbConnection::connect`). It is plain text, not encrypted; the file referenced in
the live config is `D:\service\DBConfig\RankingDaemon.cfg` (not read — outside permitted scope).

### 4.10 Configuration printing (XML)

`sub_31e50` (called from `RankingDaemon::initLog` before any file media is registered) resolves the
config path: if it is a bare file spec and non-empty, appends `\rankingd.config.xml` with
`L"%s\\%s"`; otherwise uses the path as given. Then loads `XmlReader_sv64.dll`, checks
`GetInterfaceVersion() == L"13"`, calls `CreateXmlReader()` → `reader`, invokes reader vtable[0]
`Initialize(0,0,0)`; calls `CreateXmlConfigReader()` → `configReader`, invokes:

```
configReader->vtable[+8 ](configReader, L"\uFFFF\uFFFF\uFFFF\uFFFF", 0x1e,
                          errorCallback(sub_32220), 0x78);   // initialise / set logging callback
configReader->vtable[+0x28](configReader, configPath, outputConfigStruct, 0)
                                                              // decode XML into config struct
configReader->vtable[+0x30](configReader)   // GetLastError() for diagnostics
```

Error strings: `L"[config], cannot load xml reader library, file: %s"`,
`L"[config], xml reader check version failed, file: %s, required: %s, loaded: %s, platform binary:%d"`
(required `L"13"`, platform binary `L"0.0.210.359"`, Sleep(5000)),
`L"[config], xml reader library initialize failed."`, `L"[config], cannot create xml config, file: %s"`,
`L"[config], xml config library initialize failed, file: %s, error: %s"`,
`L"[config], cannot load config, file: %s, error: %s"`.
`EncodeToConfigPacket`/`DecodeFromConfigPacket` are resolved with `GetProcAddress` but **not called**
in `sub_31e50`; the returned config is the decoded packet written directly into the config object.

`DaemonConfig::printAll` (`sub_32240`) uses the descriptor table at `0x9f768` (5 qwords/entry:
name, type, value offset, section name, size) and prints at level 1 (debug) with tag `[config]`:

```
L"[%s], ==== %s ===="        (line 132)
L"[%s], %s : %d"            (line 141 = 0x8d, type 1)
L"[%s], %s : %I64d"         (line 142 = 0x8e, type 2)
L"[%s], %s : %f"            (line 143 = 0x8f, type 3)
L"[%s], %s : %s"            (type 4 → line 144 = 0x90, type 5/IP → 148 = 0x94,
                             types 6/7 → 156 = 0x9c, type 8 → 164 = 0xa4)
```

The descriptor table at `0x9f768` stores 5 qwords per option: name pointer, type, value offset,
section name pointer, byte size; a zero name with a non-zero section name is a section header.

The real startup log shows the exact sections/values (root-path, data-path, log-path, config-path,
transaction-log-path, cert-file, worker-thread, max-world, dump-type, timer-interval,
timer-max-time, world-listen-port, infogate-listen-port, manage-listen-port, service-world-id,
max-ranking-list-count-per-contents, max-ranking-count, max-search-count-one-time,
pc-list-hash-count, ranking-list-update-period, accumulate-season-interim-score-period,
skip-list-ex-max-level, skip-list-ex-prob, skip-list-ex-max-node-count). Types from the live
config XML: paths and `cert-file` are strings (required); all numeric options are ints; the code
table marks `service-world-id`, `pc-list-hash-count` and `ranking-list-update-period` as type
`0x100000001` (int with a high-bit flag, probably "required"). Defaults are supplied by the XML
reader's descriptor/initial values; the config struct is zero-initialised before decode, so absent
options become 0 — UNVERIFIED which options the DLL substitutes with non-zero defaults.

## 5. Algorithms

### main / CLI (`sub_28C80`)

```
GetSystemInfo -> page size, CPU count, allocation granularity into globals
if (!g_memMgr0) g_memMgr0 = MemoryManager::create(0) else CRASH
if (!g_memMgr2) g_memMgr2 = MemoryManager::create(2) else CRASH
assert(g_daemon != 0)                         // constructed by static initialiser sub_29080
for each argv[i]: if --version -> print version banner; daemon->Release(); exit(0)
GetModuleFileNameW(GetDirectory); PathRemoveFileSpecW; PathAddBackslashW
strcpy/default-format daemon->configPath <- exeDir
if (GetConsoleWindow() == 0) runMode = 0 (service) else runMode = 2 (window)
if (console exists) for each argv[i]:
    --help -> printUsage (exit 1)
    --text/--window -> runMode = 1/2
    --install -> install(argv[i+1], argv[i+2]); exit(0)
    --uninstall -> uninstall(argv[i+1]); exit(0)
    --conf... -> daemon->configPath <- argv[i]+len("--conf")+1
    else -> printUsage (exit 1)
console = createConsole(); Daemon::start(console, runMode != 0); return
```

### Daemon::start / run (`sub_292d0`, `sub_296C0`)

```
log = new Log; log->Init(); g_daemon->log = log
console = createConsole(); g_daemon->console = console
if (!console->Open()) { log "[%s], cannot open console..."; fail }
if (asService) return StartServiceCtrlDispatcherW(...)
srand(time(NULL)); event = CreateEventW(auto,false,false)
console->SetTitle("%s %s", daemonTag/name)
state=3 STARTING; notify console+state
log console "starting, daemon..., version..."
if (!initLog()) { log "log initialize failed"; goto fail }
selectNetworkAddresses()                    // GetAdaptersInfo equivalent
log(1,"Starting,..."), log(1,"Network Configuration,...")
if (!initialize()) { log "initialize error"; goto fail }
reset tick counters
interval = getTimerInterval(); worker = getWorkerThreadCount()
timerQueue = new TimerQueue; InitCriticalSection; schedule first tick
timerLock = critical section
if (!networkReady || !initNetwork() || !onStart()) { log "onStart fail"; goto fail }
state=4 RUNNING; notify; log(1,"start, ... loading time: %I64d")
console "start,..."
if (interval == 0) timerLoopSimple() else timerLoop()
log(1,"stop,..."), console "stopping,..."
state=2 STOPPING; notify
shutdown(); flush log; delete timers, locks, media, log, console
state=1 STOPPED; notify; console "stopped,..."; return console->Release()
fail: if (a service console has a shutdown flag) set it + SetEvent(console+0x38); return false
```

### Reload / cooldown

```
if state != RUNNING: log level0 "reload failed; not running"/"cooldown failed..."; return false
old = state; state = RELOADING(9)/COOLDOWNING(7); under console+0x30 CS set console+0x58;
console->SetState(newState)
ok = daemon->vtable[+0x70](args) / vtable[+0x78]()
if ok: state = RUNNING(4)/COOLDOWNEND(8); update console; console->SetState(...)
return ok
```

### Network address selection (`sub_2a370`)

Enumerate adapters; classify addresses by (network byte order) masks:
`a&0xff000000==0x0a000000` → class 3 (10/8); `(a&0xfff00000)+0x53f00000<0xf0001` → class 2
(172.16/12); `a&0xffff0000==0xc0a80000` → class 1 (192.168/16). Skip 169.254/16, 127/8,
224/4 and 240/4. Prefer the highest class for the internal address (config masks can override).
If no internal address: use public, log `"internal address is not found; set public address"`;
if that is also empty log `"public address is not found"`. Store `in_addr` at +0x2c4/+0x53 and
copy textual forms via `inet_ntoa` + `MultiByteToWideChar` + `wcsncpy` into +0x29c/+0x59.

### Logging

```
LogWrite(level,file,line,fmt,...):
  if !log || !log->enabled || log->count[level] <= 0: return
  b = LogBuffer::acquire()                // TLS pool
  b->level=level; b->file=file; b->line=line; b->flag=0
  _vswprintf_c_l(b->text, 0x7b8, fmt, ..., va)
  Log::dispatch(b)                        // each media's virtual +0x28
  RefCnt_Release(b, "source\\Log.cpp", 0xd2)

Log::dispatch walks media for the level; if any returned 0 -> SetEvent(flushEvent)
Log media queue -> log thread every 1 s -> media->WriteLog(list) -> LogFile::Write
LogFile::Write builds the line (§4.3), doubles buffer if needed, appends CRLF+NUL,
and flushes when now >= nextBoundary or on shutdown.
```

### Alerts

```
enqueue(file,line,fmt,...):
  if !enabled or maxCount==0: return
  FormatMessageW for error path (LogWriteA), else build record as in §4.4
  allocate record from g_heap; lock CS; append; if count < 1000 { signal event } else free record
senderThread:
  while running:
    WaitForMultipleObjects(2, {queueEvent, socketEvent}, false, 1000)
    if queue signaled: ResetEvent, detach queue, sendQueued()
    if socket signaled: WSAEnumNetworkEvents; on close/error: drop excess, Sleep(3000),
                        recreate socket, connect(); on FD_WRITE: sendQueued()
sendQueued: WSASend per record; advance offset; free record when fully sent
```

### RefCnt

```
AddRef(obj,file,line): assert ref>=1; LOCK; r=ref++; UNLOCK; history(op=1,newRef=r+1); return r+1
Release(obj,file,line): assert ref>=1; LOCK; r=ref--; UNLOCK; history(op=2,newRef=r-1);
                        if r-1 == 0: obj->vtable[+8](obj,file,line)   // destructor
```

### Crash filter

```
EnterCriticalSection(g_crashCS); restore previous filter; Log::signalFlush()
if stack overflow: debug banners
build base name from thread name + timestamp; create fatal dirs
if dumps enabled:
    if dumpFlags & 2: CreateFile(base+",tiny.dmp"), MiniDumpWriteDump(type=1)
    CreateFile(base+".dmp"), MiniDumpWriteDump(type=dumpFlags)
CreateFile(base+".log", WRITE_THROUGH)
write Time/Code/Address/assert/crash-site text; registers if flags&1; call stacks if flags&2
SymCleanup, FreeLibrary, LeaveCriticalSection; return 0
```

### Perf init / update

```
loadPerfApi(): LoadLibrary("advapi32.dll"), resolve 12 functions, return true
initPerfProvider(): PerfStartProviderEx(guid=0x9f160, PROV_FLAGS=0x28, &provider, &g_providerHandle);
                    PerfSetCounterSetInfo(handle, guid@0x9fc10, id@0x9f178)
update(): for id=1..10: PerfSetULongLongCounterValue(handle, instance, id, g_counterValues[id])
HandleEvent(): if daemon state in {1,2,7,8}: finish update log; else update(); re-arm 1000 ms timer
```

### Pipe console

```
start(): for i=0..3: CreateEvent(manual=true,initial=true);
         CreateNamedPipe(pipeName, PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED,
             PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE, 4, 0x2000, 0x2000, 5000, 0);
         ConnectNamedPipe(pipe, overlapped)
         start thread(commandQueue) and thread(pipeIO)
pipeIO: while running:
  WaitForMultipleObjects(4, events, false, 1000)
  if index<4: switch state: 0=connect(overlapped result), 1=ReadFile(0x2000), 2=process cmd+WriteFile
  else: GetOverlappedResult; increment state
parseCommand(argv): choose state-req2/state-req/cooldown-req/reload-req, else reply error
state reply: build quoted list of sessions if RUNNING; format state-ok(stateName, list)
every 5 s: frozen-thread detector; if any frozen >= threshold log and queue; if count>=max assert
```

### ODBC connect/query

```
DbEnv::init(dsn): assert; if env handle==0 open(); alloc 0x38-byte wrapper; copy dsn
open(): SQLAllocHandle(ENV) -> check; SQLSetEnvAttr(ODBC3)
acquireTransaction(dbId): pop free list of that db (or allocate 0x28 bytes)
  connect(): if not connected: SQLAllocHandle(DBC), SQLDriverConnectW(dbc,0,connectionString,-3,...)
             on failure: diag + SQLFreeHandle(DBC)
  initStatement(): SQLAllocHandle(STMT,dbc); SQLSetStmtAttr(CURSOR_TYPE=7); attr0=10
Prepare(sql): require stmt; require !prepared; SQLPrepareW(stmt,sql,-3); prepared=1
BindParam(...): require prepared; SQLBindParameter(...)
Execute(): require stmt && prepared; SQLExecute()
Fetch(): require stmt; SQLFetch(); return 1/0/-1
BindCol(...) [inlined in RankingDB]: SQLBindCol(...)
release(): SQLFreeStmt(RESET/UNBIND/RESET_PARAMS); return to circular free list
```

## 6. Constants, enums, result codes, strings

* **Levels** (table `0x9e280`, printed as `"(%s),"`): 0 `error`, 1 `debug`, 2 `trace`, 3 `notice`,
  4 `resource`, 5 `archive`, 6–11 `undef`, 12 = no level tag.
* **Daemon states** (table `0x9e340`): 0 UNKNOWN, 1 STOPPED, 2 STOPPING, 3 STARTING, 4 RUNNING,
  5 INVALID, 6 FLUSHING, 7 COOLDOWNING, 8 COOLDOWNEND, 9 RELOADING.
* **Run modes** (`g_runMode@0xa0588`): 0 service, 1 text console, 2 window console (default).
* **Timestamp formats**: log line `L"%04d/%02d/%02d-%02d:%02d:%02d.%03d%s%s"` (ASCII copy
  `"%Y/%m/%d %H:%M:%S"` at `0x8cc70` used by the crash report), ref-history
  `L"%04d/%02d/%02d-%02d:%02d:%02d%s%s"`.
* **File-name formats**: `L"%s(%04d%02d%02d-%02d%02d%02d,%05d)"`,
  `L"%04d%02d%02d-%02d_%02d"`, `L"%04d%02d%02d-%02d"`, `L"%04d%02d%02d-%02d%02d%02d"`,
  `L"_%03d.log"`, `L".log"`, `L"%s\\%s"`, `L"fatal\\"`, `L".\\log\\"`,
  `L"%Y%m%d-%H%M%S"`, `L",%d),"`, `L"%s("`, `L",%Y%m%d-%H%M%S"`, `L",tiny.dmp"`, `L".dmp"`.
* **Pipe** constants: `\\.\pipe\bns_daemon_%08x`, 4 instances, 0x2000 buffers, timeout 5000 ms,
  PIPE_ACCESS_DUPLEX|OVERLAPPED (0x40000003), PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE (6).
* **MemoryManager** section IDs 0 and 2 created at startup; page-pool minimum 0x400, arena
  grows to >=0x1000; log-buffer pool starts 0x400 doubling until 0x1000; max 0x200 cached buffers.
* **Assert strings** (all at level 0 with `== CRASH ==` prefix): `ASSERT CRASH`,
  `[daemon], invalid run mode`, `[memory], already initialized memory manager, section: %d`,
  `[memory], do not use this function`, `[memory], DO NOT USE THIS NEW OPERATOR`,
  `[memory], DO NOT USE THIS DEL OPERATOR`, `DO NOT USE DELETE on RefCntObject...`,
  `destructring with not zero reference count...`, `cannot add/remove reference count...`,
  `[console], already opened`, `[LogBuffer], _list는 NULL이지만 _count(%d)는 0이 아닙니다.`
  (Korean text in original).
* **Version**: file version resource `"0.0.210.92"` (daemon version in logs); hardcoded framework
  version `"0.0.210.359"`. PE build path visible in strings:
  `E:\DailyBuild01\RankingDaemon-GARENA-0.0.210\depot\Branch\210GRN\...`.
* **Service**: `SERVICE_WIN32_OWN_PROCESS` (0x10), `SERVICE_DEMAND_START` (3),
  `SERVICE_ERROR_NORMAL` (1), SCM access `0xf003f`, service access `0xf01ff`.

## 7. Interfaces used from / provided to other subsystems

Provided:
* `LogWrite(level,file,line,fmt,tag,func,...)` — called by every subsystem; tag/function and values
  are stack args at `[rsp+0x20]`/`[rsp+0x28]`/`[rsp+0x30...]` (see AGENT_BRIEF).
* `Assert_FailW/Assert_FailA`, `RefCnt_AddRef/Release(obj,file,line)`.
* `Daemon::reload/cooldown`, daemon state and stop event (daemon+0x28) used by all channels.
* `Db::acquireTransaction/releaseTransaction`, `DbTransaction::{Prepare,BindParam,BindCol,Execute,Fetch}`.
* Named-pipe management protocol (§4.7) for external management tools.
* `bsConsole_sv64.dll` interface callbacks (stop, reload, cooldown, state).

Used:
* `XmlReader_sv64.dll` (version `13`) for config decoding; `bsConsole_sv64.dll` for the window;
  `dbghelp.dll` for crash dumps; `advapi32.dll` for perf counters; `ODBC32.dll` for SQL;
  `IPHLPAPI.DLL`/`WS2_32.dll` for adapter enumeration.
* Microsoft CRT: `vswprintf_s`, `_vswprintf_c_l`, `wcsftime`, `swprintf_s`, `CommandLineToArgvW`.
* Live reference files (read-only): `rankingd.config.xml` (all option values), `RankingDaemon.man`
  (GUIDs and counter names).

## 8. Open questions / UNVERIFIED

1. `UNVERIFIED: RefCntObject.h.c` is listed in the brief but not present in `decomp\`; the layout was
   recovered from `DataReaderLib_StlMemory.h.c` and `RefCntObject.cpp.c` instead.
2. `UNVERIFIED: --window-exitcmd` has no dispatch case in `main`; its purpose in this build is unknown.
3. `UNVERIFIED: GetInterfaceVersion` of `bsConsole_sv64.dll` is retrieved but never compared in
   `WindowConsole::open`; whether the DLL itself enforces it is unknown.
4. `UNVERIFIED: the configuration of AlertSender (host, port, prefix strings at 0x411e8/0x4126a)`
   is not in the supplied decompilation; only the string `alert-sender` exists and its load site was
   not found. The brief's `"%s%s,"` format is absent in this binary.
5. `UNVERIFIED: EncodeToConfigPacket/DecodeFromConfigPacket` exports are resolved but not called in
   `sub_31e50`; a reload path may call them (not in the supplied files).
6. `UNVERIFIED: non-zero defaults injected by XmlReader_sv64.dll for absent config options` — the
   executable only zero-initialises the struct before decode.
7. `UNVERIFIED: exact semantics of the console flag table [2,3,5,4,…]` — assumed to be bsConsole
   colour indices because the values are passed to the window media; no colour enum is present.
8. `UNVERIFIED: the second/third arguments of Daemon vtable +0x48 (setStatus)` — they are updated by
   log/console update code but their derived implementation `sub_53f60` was not fully traced.
9. `UNVERIFIED: DbTransaction::BindCol and explicit commit/rollback` exist only as inlined code in
   RankingDB methods (outside this area); only the format strings and ODBC imports were confirmed.
10. `UNVERIFIED: the "(error)" level is never emitted in the sampled logs`; the level→name mapping
    comes from the executable's own pointer table, not from an observed log line.

## 9. Reconstruction checklist

1. Implement `main` with exactly the option precedence above; default config path = exe dir; default
   run mode from `GetConsoleWindow()`.
2. Define the `Daemon` abstract class with the vtable slots of §3.2, the state machine, the stop
   event, and `run()` reproducing every log line and state change in order.
3. Reimplement `Log` with 9 media slots, 12 level counters and the TLS `LogBuffer` (0x7b8-char
   message); reproduce the exact line assembly of §4.3 and hourly rotation with the file-name
   formats of §4.3.
4. Add `XmlReader_sv64.dll` dynamic loading with the exact call order of §4.10 and version check `13`.
5. Add `AlertSender` as a TCP queue worker with the length-prefixed record format of §4.4; decide
   configuration source (see open question 4).
6. Add `MemoryManager`/page pools/`RefCntObject` with the trap operators and history debug facility.
7. Add the crash handler with `fatal\` directory creation, all report format strings (including the
   `Access Violataion` typo), and dump-type mapping of §4.5.
8. Add `UpdatePerfCounter` with advapi32 dynamic loading, provider/counter GUIDs from the manifest,
   `ranking_%d` instance and 10 one-second counters.
9. Add the 4-instance named pipe console with the exact command/reply tokens of §4.7 and the
   frozen-thread watchdog.
10. Add window console via `bsConsole_sv64.dll` with the 10-argument vtable[0] call and service
    install/uninstall/status code from §4.8.
11. Add the ODBC wrapper with `SQLDriverConnectW` using the plain-text `cert-file` string, the
    diagnostic loop `"%s: [%d] %s, %s"`, and the exact return-code convention of §4.9.
