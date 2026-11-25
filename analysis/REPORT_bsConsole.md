# REPORT bsConsole_sv64.dll — `D:\service\RankingDaemon\bin\bsConsole_sv64.dll`

NCSoft/Bloodlust "BnS Console Library" 0,0,210,359, x64 / VS2010, 121856 bytes,
image base 0x180000000.  Read-only analysis; nothing in `D:\service\` was touched.
All RVAs below are for this DLL unless prefixed `EXE:` (RankingDaemon.exe, image
base 0x7ff6bf9a0000).  Function addresses in Ghidra pseudo-C are VAs: subtract
0x180000000 (DLL) or 0x7ff6bf9a0000 (EXE) to obtain the RVAs used here.

## 1. Summary

`bsConsole_sv64.dll` is a **GUI console library** with only three exports, but it
implements a full Win32 window hierarchy ("BnS Console") rather than a plain
text console:

* `GetInterfaceVersion()` returns a pointer to the wide string `L"1"`.
* `CreateConsoleWindow(HMODULE)` allocates a **0x18-byte** wrapper object:
  `[+0]=vtable @0x184D0`, `[+8]=HMODULE supplied by caller`, `[+0x10]=NULL`.
  It does **not** create any window.  The caller must then call **vtable slot 0**
  (RVA 0x10F0) to allocate the real **0x1380-byte** window object, load settings
  from the registry and store the host callbacks.  The real window HWNDs are
  created lazily only when vtable slot 2 (RVA 0x1240, "Show/Run") is invoked.
* `DestroyConsoleWindow(p)` only frees that 0x18-byte wrapper and destroys the
  DLL's private process heap; it never calls a destructor.  The host therefore
  calls vtable slot 1 (0x11B0) first: that saves settings, destroys all HWNDs,
  frees children and the 0x1380 object.

The exported interface vtable at RVA **0x184D0 has 17 slots (0..16)**.  The host
(`WindowConsole.cpp`) uses slots 0,1,2,4,11,12,13,14 (and 5 via a second
indirection).  There is **no command-input callback and no pipe** in the DLL: the
daemon's management commands travel over the separately implemented named pipe
`\\.\pipe\bns_daemon_%08x` (`PipeConsole.cpp`).  The DLL's "Connect" button/
CONN_HOST/CONN_PORT settings belong to an optional network-log feature; this
build imports **no Winsock and no CreateFile/ReadFile/WriteFile**, so that feature
has no transport in this DLL (`UNVERIFIED: intended transport`).

The host's `LogMedia` implementation formats a log record (time, level, message,
max 0x7b8 wcharacters), posts it to the DLL via interface slot 14, and the DLL
renders it in a custom double-buffered `DrawTextW` log view with a circular
scrollback of `LOG_COUNT` lines (default **100000**) and per-level colours read
from `HKCU\Software\Bloodlust\<title>`.

## 2. Functions

### 2.1 Exports

| RVA | Inferred C++ signature (Windows x64 ABI) | Purpose |
|---|---|---|
| 0x1010 | `const wchar_t* GetInterfaceVersion(void)` | returns `&L"1"` (the pointer at 0x184C8). No arguments. |
| 0x1020 | `IConsole* CreateConsoleWindow(HMODULE hMod)` | `rcx = hMod`; lazily creates private heap `DAT_1D778` via `HeapCreate(0,0,0)`, `HeapAlloc(heap,0,0x18)`, stores vtable 0x184D0 at `[+0]`, hMod at `[+8]`, 0 at `[+0x10]`; returns pointer or NULL on allocation failure. |
| 0x1080 | `void DestroyConsoleWindow(IConsole* p)` | `if(p) HeapFree(heap,0,p); if(heap){HeapDestroy(heap); heap=NULL;}`. No vtable call, no inner-object free. |

### 2.2 Exported-interface methods (vtable 0x184D0; full table in §3.1)

| RVA | Signature | Purpose |
|---|---|---|
| 0x10F0 | `bool Create(IConsole*, HINSTANCE hInst /*unused, host passes 0*/, const wchar_t* title, const wchar_t* className /*unused*/, void* /*0*/, void(*exitFn)(void), bool* pReloadEnabled, bool* pShutdownEnabled, void* /*0*/, void* hook)` | allocates 0x1380 window object; calls 0x1510 ctor with `title`; initialises it via 0x1930 with the six remaining parameters; returns **1 unconditionally** (even on HeapAlloc failure). |
| 0x11B0 | `void Destroy(IConsole*)` | saves registry settings (0x23F0), walks child windows calling their virtual destructor, `DestroyWindow(main)`, calls inner object's vtable slot 0 (0x1740), `HeapFree(0x1380)`, 0xAE10 global cleanup. Tolerates `inner==NULL`. |
| 0x1240 | `void ShowRun(IConsole*)` | `main->vtbl[6]` (0x1870) fills a CREATESTRUCT, `0xA630(main,NULL,&cs)` creates the main HWND, `ShowWindow(hwnd,SW_SHOW(5))`, `0xAEE0()` runs `GetMessageW/TranslateAcceleratorW/IsDialogMessageW/DispatchMessageW` loop. |
| 0x1290 | `HWND GetHwnd(IConsole*)` | returns `main->hwnd` (`main+0x10`). |
| 0x12A0 | `void SetTitle(IConsole*, const wchar_t*)` | tail-calls 0x1B10: copies string to `main+0x48`, `SetWindowTextW(hwnd, s ? s : L"BnS Console")`. |
| 0x12B0 | `void SetConnected(IConsole*, bool)` | if tool window exists, sets `tool+0x78` and button text `L"Close"` (true) / `L"Connect"` (false). |
| 0x1310 | `void SetConnectEnabled(IConsole*, bool)` | → 0x70E0: enable "Connect/Close" button, show `connected./closed./connecting.../closing...` for 3 s. |
| 0x1320 | `void SetReloadEnabled(IConsole*, bool)` | → 0x71B0: enable Reload button, show `reloading done./reloading...` for 3 s. |
| 0x1330 | `void SetShutdownEnabled(IConsole*, bool)` | → 0x7260: enable Shutdown button, show `shutdown done./shutdowning...` for 3 s. |
| 0x1340 | `void Connect(IConsole*)` | if tool connected and `tool+0x78==0`, `SendMessageW(main,WM_COMMAND,0xCF,(LPARAM)btn)`. |
| 0x1380 | `void Disconnect(IConsole*)` | same but when `tool+0x78!=0`. |
| 0x13C0 | `void SetStateText(IConsole*, const wchar_t*)` | `SendMessageW(statusbar,0x40B /*SB_SETTEXT*/,0,(LPARAM)s)` — status part 0 (host uses this for RUNNING/STOPPED/... strings). |
| 0x13F0 | `void SetBusyText(IConsole*, const wchar_t* s, UINT timeoutMs)` | `SendMessageW(statusbar,0x40B,1,(LPARAM)s)`; if `timeoutMs>0`, `SetTimer(main,0x3EA,timeoutMs,NULL)`. |
| 0x1450 | `void ShowMessage(IConsole*, const wchar_t* s, UINT timeoutMs)` | `SendMessageW(statusbar,0x40B,2,(LPARAM)s)`; if `timeoutMs>0`, `SetTimer(main,0x3EB,timeoutMs,NULL)`. |
| 0x14B0 | `void EnqueueLogRecord(IConsole*, LogRecord* r)` | → 0x33F0: under `logWindow+0x88` critical section, check `r->vtbl[2]()` in 1..5 and `r->vtbl[0]()` true, then append `r` to circular queue at `logWindow+0xB0..0xC8`. |
| 0x14C0 | `void SetCounters(IConsole*, int,int,int,int,int,int)` | → 0x34F0: stores six ints at `logWindow+0xF0/0xF4/0xF8/0xFC/0x100/0x104` under the same CS, then `PostMessageW(main,0x402,0,0)` (status-bar refresh). |
| 0x10C0 | `IConsole* ResetAndDestroy(IConsole*)` | re-writes vtable 0x184D0 then tail-calls slot 1 (0x11B0); **no observed caller** — see §8. |

### 2.3 Important internal functions (selected)

| RVA | Signature / purpose |
|---|---|
| 0x10C0, 0x28E0 | window-object constructors (0x28E0 creates child windows). |
| 0x1510 | `CConsoleWindow* ctor(obj, const wchar_t* title)` — vtable 0x19950; copies title to `+0x40`; creates three child objects (0x2D50, 0x6A10, 0x50-byte) and links them at `+0x26C/+0x26D/+0x26E`; `InitializeCriticalSection`; two buffers sized 40000. |
| 0x1740 / 0x1760 | destructor: free title, walk children calling virtual dtor, free each with the private heap. |
| 0x1810 | returns descriptor `&DAT_1D140` (style=1, `LoadIcon(NULL,IDI_APPLICATION)`, `LoadCursor(NULL,IDC_ARROW)`, brush `(HBRUSH)6`) with once-only init. |
| 0x1870 | `bool GetCreateParams(main, CREATESTRUCT* out)` — class name `main+0x48 ? : L"BnS Console"`, style `0x02CF0000`, menu id `0x10001`, x/y/w/h from `main+0x60..0x6C`, font `main+0xF0`. |
| 0x1500 | returns class name `L"BnS Console:Main"`. |
| 0x18C0 | `GetClientRect(main)+window frame height of the logview` helper. |
| 0x1930 | `void Init(obj, unused, exitFn, bool* reloadFlag, bool* shutdownFlag, unused2, hook)` — defaults, registry load, callbacks, `LoadAcceleratorsW(h,MAKEINTRESOURCE(40000))`. |
| 0x1A90 | font setter: `DeleteObject(old)`, `CreateFontIndirectW(main+0xF0)`, `WM_SETFONT(0x30)` to all children, `InvalidateRect`. |
| 0x1B10 | title setter (see slot 4). |
| 0x1BC0 | on window close, reads `GetWindowPlacement` and saves normal-position geometry to `main+0x60..0x6C`. |
| 0x1C50 | fills default settings at `main+0x60`: geometry `CW_USEDEFAULT,CW_USEDEFAULT,0x400,0x1E0`; `LOGVIEW_COLOR` from `GetSysColor(5)`; ERROR=0x000000FF, DEBUG=0x00000000, INFO=0x00FF0000, TRACE=0x00808080; `-MulDiv(10,LOGPIXELSY,72)` high for both `Courier New` LOGFONTs; `LOG_COUNT=100000`. |
| 0x1DF0 | loads all registry values (§4.3). |
| 0x23F0 / 0x2810 | saves all registry values / opens `HKEY_CURRENT_USER\Software\Bloodlust\<title>`. |
| 0x2C20 | main-window custom-message handler; only `0x404` is used (forwards `WM_COMMAND 0xCF` when tool connected and not connected yet). |
| 0x2C90 | timer handler for IDs `0x3E9/0x3EA/0x3EB`: `KillTimer` then `SendMessageW(statusbar,0x40B,timer-0x3E9,(LPARAM)L"")` — clears the corresponding status part. |
| 0x2990 | `WM_CLOSE` handler: jumps to `main+0x58`, the **exit callback** supplied by the host. |
| 0x2980 | `PostQuitMessage(0)` (WM_DESTROY path). |
| 0x33F0 / 0x34F0 | log record enqueue / status counters (see slots 14/15). |
| 0x35A0, 0x3D00, 0x3DD0, 0x3EC0 | circular-buffer helpers (allocate/grow/reset buffer, store record at head). |
| 0x4AA0, 0x4C50, 0x4EE0, 0x5010… | Tool-window WndProc callbacks (buttons, save, settings, reload/shutdown). |
| 0x5060…0x5C80 | LogView control callbacks; `0x5C80` writes log lines to a file. |
| 0x2D50 | `CLogWindow* ctor` (vtable `BnS Console:Log`) — creates the LogView child, initialises the critical section and circular record buffer. |
| 0x6A10 | `CToolWindow* ctor` (vtable `BnS Console:Tool`) — creates 10 child control objects with IDs 0xC9..0xD2. |
| 0x70E0/0x71B0/0x7260 | enable buttons + status messages (slots 6..8). |
| 0x7890 | LogControl menu-command handler (0xC9..0xD2). |
| 0x7A00, 0x7CB0, 0x7E40, 0x7F20, 0x8000, 0x81A0 | "Settings", "Save log...", filter toggles, Clear, reverse, scroll commands. |
| 0x8110-ish (0x8300) | "Console Setting" dialog procedure (colours/fonts/buffer). |
| 0x9000…0x91B0 | settings dialog: `ChooseColorW` (0x90F0), `ChooseFontW` (0x91B0, 0x9350), restore defaults (0x9500). |
| 0xA160 / 0xAB70 | generic WndProc dispatchers; all messages `0x400..0xBFFF` go to window-vtable slot 23 (`+0xB8`). |
| 0xA630 / 0xA740 / 0xA820 | `RegisterClassExW`+`CreateWindowExW` helpers (registration in 0xB0F0). |
| 0xAEE0 | blocking message loop (with accelerators and `IsDialogMessageW`). |
| 0xAF90 / 0xB060 | registered WndProc thunks (`GWLP_USERDATA` holds the C++ window object). |
| 0xB0F0 | `RegisterClassExW`: `cbSize=0x50`, `cbWndExtra=8`, class from `vtbl[6]`, `WNDPROC=0xAF90`, style/icon/cursor/brush from `vtbl[3]` descriptor. |
| 0x0C550…0x5BD0 | LogView implementation: painting, scrolling, font metrics. |
| 0x5670 | **LogView paint**: double-buffered offscreen bitmap, `FillRect`, per-line `SetTextColor`, `DrawTextW(...,DT_SINGLELINE)`. |
| 0x5A20 / 0x5B10 / 0x5BD0 | vertical/horizontal `SetScrollInfo` helpers. |
| 0x5C80 | save log to file (`_wfopen_s(...,L"wt")`, `WideCharToMultiByte(CP_ACP)`, `fprintf("%s\n")`). |
| 0x0AD60 | one-time global `HINSTANCE` setup (`DAT_1D750=arg1`, `DAT_1D758=hMod`) plus global list head at `DAT_1D768`. |
| 0x0AE10 | global shutdown: clears HINSTANCE globals, frees the list, destroys global objects. |
| 0x11D80 | statically linked **PCRE** matcher (used by `FILTER_TEXT`), not a WndProc. |
| 0x14FE0, 0x15340, 0x15520, 0x157E0, 0x15A20 | PCRE support routines (compile/match/study). |

### 2.4 Host-side functions (`WindowConsole.cpp`, EXE RVAs)

| RVA | Purpose |
|---|---|
| EXE:0x39740 | `WindowConsole::Open()` — `LoadLibraryW(L"bsConsole_sv64.dll")`, `GetProcAddress` ×3, `CreateConsoleWindow(hModule)`, call interface slot 0 with title `"Blade&Soul Ranking Daemon"`, className `"RankingDaemon"`, exit callback `0x39590`, two bool pointers, `0`, and `&0x35450`; then installs a LogMedia object and calls `FreeConsole()`. **The fetched `GetInterfaceVersion` address is never called.** |
| EXE:0x39A10 | `Close()` — `0x34C80(...,2000,true,true)` on the log-media, interface slot 1, `DestroyConsoleWindow`, `FreeLibrary`. |
| EXE:0x39590 | exit callback: `SetEvent(g_daemon->hShutdownEvent (offset 0x28))`, 0x9150, 0x6790, call `g_daemon->vtbl[2]()`; returns BOOL. |
| EXE:0x395C0 | toggles reload flag at `WindowConsole+0xE8`, queues `L"reload-req"` via `0x9C94B0`. |
| EXE:0x395F0 | toggles shutdown flag at `+0xF8`, calls `0x9C95D0()` (daemon shutdown). |
| EXE:0x39AE0 | `ProcessLogRecords`: for each record from the LogMedia list, if record's enabled-flag is false and a virtual getter ≠0, forwards `record+0x18` to **interface slot 14** (enqueue). |
| EXE:0x39B60 | `WriteLogRecord(level,file,line,fmt,...)`: enabled check via `int[0x692F8+level*4]`, `GetLocalTime`, fill `record+0x78=level`, `+0x80`, `+0x88`, `_vswprintf_c_l(rec+0x8e,0x7b8,fmt,...)`, then calls WindowConsole vtable slot 5 (`0x39AE0`). |
| EXE:0x39C20 | `Printf(fmt,...)`: `_vswprintf_c_l(buf,0x7b8)`, calls **interface slot 13** `(buf,10000)`. |
| EXE:0x39CC0 | calls **interface slot 12** with one int/lParam. |
| EXE:0x39AC0 | `SetState(i)`: table at EXE:0x9E340 maps `i` to `UNKNOWN/STOPPED/STOPPING/STARTING/RUNNING/INVALID/FLUSHING/COOLDOWNING/COOLDOWNED/RELOADING`, calls **interface slot 11**. |
| EXE:0x39CA0 | `SetTitle(wchar_t*)` → interface slot 4. |
| EXE:0x8F090 | WindowConsole vtable (host side); slot 6 = 0x39740 Open, slot 11 = 0x39B60 WriteLog, slot 12 = 0x39AC0 SetState, slot 13 = 0x39C20 Printf. |
| EXE:0x37xxx, pipe `\\.\pipe\bns_daemon_%08x` | `PipeConsole.cpp` implements the real management-command channel (separate from this DLL). |

## 3. Data structures

### 3.1 Exported interface vtable (RVA 0x184D0) — EXACT

| Slot | Offset | Function RVA | Signature (rcx = `this` = 0x18-byte wrapper) |
|---|---|---|---|
| 0 | 0x00 | 0x10F0 | `bool Create(this, HINSTANCE, const wchar_t*, const wchar_t*, void*, void(*)(void), bool*, bool*, void*, void*)` |
| 1 | 0x08 | 0x11B0 | `void Destroy(this)` |
| 2 | 0x10 | 0x1240 | `void ShowRun(this)` |
| 3 | 0x18 | 0x1290 | `HWND GetHwnd(this)` |
| 4 | 0x20 | 0x12A0 | `void SetTitle(this, const wchar_t*)` |
| 5 | 0x28 | 0x12B0 | `void SetConnected(this, bool)` |
| 6 | 0x30 | 0x1310 | `void EnableConnect(this, bool)` |
| 7 | 0x38 | 0x1320 | `void EnableReload(this, bool)` |
| 8 | 0x40 | 0x1330 | `void EnableShutdown(this, bool)` |
| 9 | 0x48 | 0x1340 | `void Connect(this)` |
| 10 | 0x50 | 0x1380 | `void Disconnect(this)` |
| 11 | 0x58 | 0x13C0 | `void SetStateText(this, const wchar_t*)` |
| 12 | 0x60 | 0x13F0 | `void SetBusyText(this, const wchar_t* lParam, UINT timeoutMs)` |
| 13 | 0x68 | 0x1450 | `void ShowMessage(this, const wchar_t* lParam, UINT timeoutMs)` |
| 14 | 0x70 | 0x14B0 | `void EnqueueLogRecord(this, LogRecord*)` |
| 15 | 0x78 | 0x14C0 | `void SetCounters(this, int,int,int,int,int,int)` |
| 16 | 0x80 | 0x10C0 | `IConsole* ResetAndDestroy(this)` — see §8 (no caller found) |

The next qword (0x18558) is `L"Software\Bloodlust\"`; there are no further
slots.  Slot indices are `offset/8`.

### 3.2 Export wrapper (0x18 bytes, heap-allocated from `DAT_18001D778`)

| Off | Type | Meaning |
|---|---|---|
| 0x00 | `void**` | `&vtable_184D0` |
| 0x08 | `HMODULE` | value of the `rcx` argument of `CreateConsoleWindow` (the daemon passes its DLL module handle) |
| 0x10 | `CConsoleWindow*` | inner object, NULL until slot 0 is called; later the 0x1380-byte object |

### 3.3 Inner window object, 0x1380 bytes (RVA 0x1510 ctor)

Only offsets confirmed by code are listed.

| Off | Type | Meaning / default |
|---|---|---|
| 0x00 | vtbl | 0x19950 ("main frame" window class `BnS Console:Main`); slot 3 returns class descriptor, slot 6 returns class name |
| 0x08 | `wchar_t*` | copy of the `title` argument (registry-key suffix, default fallback title for the main HWND) |
| 0x10 | `HWND` | main window |
| 0x18 | `HFONT` | main window font (from LOGFONT at +0xF0) |
| 0x20 | `CWindow*` | head of child-window linked list (`+0x28` = next, `+0x20` = parent) |
| 0x40 | `wchar_t*` | title copy used to build `"Software\Bloodlust\" + title` |
| 0x48 | `wchar_t*` | current explicit title (set by slot 4) |
| 0x50 | `void*` | slot-0 arg 5; host passes **0** |
| 0x58 | `void(*)(void)` | slot-0 arg 6 — host **exit callback** (EXE:0x39590); invoked on `WM_CLOSE` by 0x2990 |
| 0x60 | int | GEO_X (0x80000000 = CW_USEDEFAULT) |
| 0x64 | int | GEO_Y (0x80000000) |
| 0x68 | int | GEO_WIDTH (0x400) |
| 0x6C | int | GEO_HEIGHT (0x1E0) |
| 0x70 | COLORREF | LOGVIEW_COLOR (default `GetSysColor(COLOR_WINDOW)`) |
| 0x74 | COLORREF | default colour table[0] = 0xFFFFFF (white) |
| 0x78 | COLORREF | default table[1] = 0xFF00FF (magenta) |
| 0x7C | COLORREF | FONT_COLOR_ERROR = 0x000000FF (red) |
| 0x80 | COLORREF | FONT_COLOR_DEBUG = 0x00000000 (black) |
| 0x84 | COLORREF | FONT_COLOR_INFO = 0x00FF0000 (blue) |
| 0x88 | COLORREF | FONT_COLOR_TRACE = 0x00808080 (gray) |
| 0x94 | LOGFONTW | LOG_FONT (0x5C bytes, "Courier New", -10 pt) |
| 0xF0 | LOGFONTW | WINDOW_FONT (0x5C bytes, "Courier New", -10 pt) |
| 0x14C | int | LOG_COUNT = 100000 (circular scrollback length) |
| 0x150 | bool | FILTER_ERROR (true) |
| 0x151 | bool | FILTER_DEBUG (true) |
| 0x152 | bool | FILTER_TRACE (true) |
| 0x153 | bool | FILTER_REVERSE (false) |
| 0x154 | wchar_t[0x400] | FILTER_TEXT (PCRE pattern, empty by default) |
| 0x1154 | bool | CONN_AUTO (false) |
| 0x1158 | int | CONN_PORT = 0x6B7E (27518) |
| 0x115C | wchar_t[0x100] | CONN_HOST = `L"blgame"` |
| 0x1360 | `CLogWindow*` | log window object (0x2D50 ctor, 0x108 bytes, class `BnS Console:Log`) |
| 0x1368 | `CToolWindow*` | tool window object (0x6A10 ctor, 0xB0 bytes, class `BnS Console:Tool`) |
| 0x1370 | status-bar window | 0x50-byte object, class `msctls_statusbar32` (0x9F90); receives `SB_SETTEXT=0x40B` |
| 0x1378 | `void*` | slot-0 arg 10 (host passes `&EXE:0x35450`, a `ret 0` stub; consumed as if it were a vtable by 0x2D00/0x2D20 — see §8) |

The 0x88 critical section and log queue live in the **log window object**
(`main+0x1360`, built by 0x2D50): `+0x88 CRITICAL_SECTION`, `+0xB0..0xC8`
circular record array, `+0xF0..0x104` six status counters.  The Tool window
(`main+0x1368`) holds the Connect/Reload/Shutdown buttons and the two flag
pointers at `+0x40/+0x48`.

### 3.4 Window classes (descriptor + vtable)

| Vtable RVA | Class name | Style (CREATESTRUCT from slot 6/GetCreateParams) | Notes |
|---|---|---|---|
| 0x19950 | `BnS Console:Main` (0x1500) | 0x02CF0000 = WS_CLIPCHILDREN\|WS_CAPTION\|WS_SYSMENU\|WS_THICKFRAME\|WS_MINIMIZEBOX\|WS_MAXIMIZEBOX; menu 0x10001; icon `IDI_APPLICATION`, cursor `IDC_ARROW`, brush 6 | outer frame; custom msgs via slot 23 = 0x2C20; timers via slot 24 = 0x2C90 |
| 0x19A70 | `BnS Console:Log` (0x2D40) | descriptor 0x1D168 (brush 7) | log container |
| 0x19BF0 | `BnS Console:LogControl` (0x3EB0) | style 0x50000000 / 0x30000 (0x4310) | toolbar/menu; WM_COMMAND menu handler = 0x7890 (slot 22) |
| 0x19D70 | `BnS Console:LogView` (0x4A70) | style 0x50310000 / 0x10000 (0x4BB0), background `CreateSolidBrush(main+0x70)` | custom `DrawTextW` view; horizontal scrollbar |
| 0x19F10 | `BnS Console:Status` (0x5E20) | style 0x50000000, height 0x50 (0x6310) | status pane |
| 0x1A1E0 | `BnS Console:Tool` (0x6A00) | style 0x50000000, `WS_EX_CLIENTEDGE`-like 0x10200 (0x7050) | buttons Connect/Setting/Reload/Shutdown |
| 0x1A2E0 | dialog controls | — | "Console Setting" dialog (`DialogBoxParamW`) |
| 0x1A8B0 | `msctls_statusbar32` (0x9F90) | — | the 0x50-byte status-bar object at main+0x1370 |

All window objects share a common 28-slot vtable layout.  Dispatch for
`WM_COMMAND`, `WM_SIZE`, `WM_MOUSEWHEEL`, custom range `0x400..0xBFFF`, etc. is
in 0xA160/0xAB70.  The `WNDCLASSEXW` registration uses `lpfnWndProc=0xAF90`,
`cbWndExtra=8` (stores the C++ object with `SetWindowLongPtrW(hwnd,0,obj)` on
`WM_NCCREATE`).

### 3.5 Log record (host EXE `LogBuffer.cpp` + DLL queue)

| Off | Type | Meaning |
|---|---|---|
| 0x00 | vtbl | 0x38DA0 (destructor thunk) |
| 0x08 | int | size 0x10A (≈ record size in some unit) |
| 0x0C | int | refcount |
| 0x18 | `void*` | embedded interface (AddRef=0x38E50, Release=0x38E80) |
| 0x70 | 16 bytes | per-tag enabled flags |
| 0x78 | int | log level |
| 0x80, 0x88 | `void*` | tag / function-name values |
| 0x8C | bool | "enabled" flag for the DLL's enqueue check |
| 0x8E | `wchar_t[0x7B8]` | formatted message (1976 wchar max, NUL-terminated) |

## 4. Externally visible behaviour

### 4.1 ABI summary (exact, from `WindowConsole.cpp.c` assembly)

`EXE:39740` calls:

```
hMod = LoadLibraryW(L"bsConsole_sv64.dll");
pGetVer = GetProcAddress(hMod,"GetInterfaceVersion");   // NEVER CALLED
pCreate = GetProcAddress(hMod,"CreateConsoleWindow");
pDestroy= GetProcAddress(hMod,"DestroyConsoleWindow");
obj = pCreate(hMod);                                   // rcx = hMod
pObjVt = *(void***)obj;
s1 = g_daemon->vtbl[3]();  // "RankingDaemon"   (r9, arg4)
s2 = g_daemon->vtbl[3]();  // "Blade&Soul Ranking Daemon" (r8, arg3)
ok = pObjVt[0](obj, /*arg2*/0, s2, s1, /*arg5*/0,
                /*arg6*/ &EXE:0x39590 /*exit callback*/,
                /*arg7*/ &wc->enabledReload /*+0xE8*/,
                /*arg8*/ &wc->enabledShutdown /*+0xF8*/,
                /*arg9*/ 0,
                /*arg10*/ &EXE:0x35450 /*`ret 0` stub*/ );
```

So: **no title is passed to `CreateConsoleWindow`** (only the module handle);
the title is passed as **arg 3 of vtable slot 0**.  There is no parent HWND and
no out-pointer in the exports.  The "exit command" is a **function pointer**, not
the string `--window-exitcmd`; that string only appears in the daemon's help
text (EXE:0x89AC0, `UpdatePerfCounter.cpp:38`) and is not passed to this DLL.

`GetInterfaceVersion` returns `L"1"`; the daemon performs **no version check**
(it stores the pointer at `WindowConsole+0xD0` and never dereferences it).

Argument flow from slot 0 into the inner object (0x10F0 → 0x1930):

| slot-0 arg | register/stack | stored at |
|---|---|---|
| 2 (`0`) | rdx → 0xAD60(rcx=arg2, rdx=wrapper+8) | globals `DAT_1D750` (HINSTANCE override, 0), `DAT_1D758` (hMod) |
| 3 (title) | r8 → 0x1510 | `inner+0x40` (registry suffix) |
| 4 (class name) | r9 | **unused by this build** |
| 5 (`0`) | stack 1 | `inner+0x50` (host passes 0) |
| 6 (exit cb) | stack 2 | `inner+0x58` (called on WM_CLOSE) |
| 7 (`&reloadFlag`) | stack 3 | `tool+0x40` |
| 8 (`&shutdownFlag`) | stack 4 | `tool+0x48` |
| 9 (`0`) | stack 5 | `tool+0x50` |
| 10 (`&ret0 stub`) | stack 6 | `inner+0x1378` |

### 4.2 Window / UI behaviour

* Main window: class `BnS Console:Main`, title `L"BnS Console"` then overridden
  by `SetTitle(arg3)` to `L"Blade&Soul Ranking Daemon"`; default size 1024×480 at
  `CW_USEDEFAULT`, resizable, sysmenu, min/max; accelerators from resource 40000.
* Children (created lazily on Show/WM_CREATE through `0xA820`): Log container,
  toolbar, LogView, Status, Tool.  Control IDs 0xC9..0xD2; toolbar menu items
  `scroll(&a)`, `Clear`, `&ERROR`, `&DEBUG`, `&TRACE`, `re&verse`; Tool buttons
  `Connect`/`Close`, `Setting`, `Reload`, `Shutdown`; dialogs "Console Setting"
  with `Backgroud`, `ERROR`, `DEBUG`, `TRACE`, `Log Font`, `Window Font`,
  `Buffer`, `Restore Default`, `Cancel`.
* LogView paint (0x5670): create compatible bitmap of the client rect,
  `SetBkMode(TRANSPARENT)`, `FillRect` with `main+0x70` colour, then for up to
  `nPage` lines: `SetTextColor(main->colour[level])`,
  `DrawTextW(hdc, lineText + horizScrollPos*sizeof(wchar_t), -1, &rect, 0x20)`
  (`DT_SINGLELINE`); finally `BitBlt(...,SRCCOPY)` in `WM_PAINT` (0x5100) and
  `InvalidateRect`.
* Vertical scrolling: `GetScrollInfo(SB_VERT)`/`SetScrollInfo(SB_VERT)` with
  `nMax = ((writePos - readPos + LOG_COUNT) % LOG_COUNT) + (reverse?0:1)`,
  `nPage = clientHeight / lineHeight`; `SB_LINEUP/DOWN/PAGEUP/PAGEDOWN/THUMBPOS`
  handled by 0x5210; horizontal equivalent in 0x52F0/0x5BD0 with
  `nMax = longest line width`, `nPage = (clientWidth-x)/aveCharWidth`.
* Line height/average char width from `GetTextMetricsW` (0x54A0) into
  `logView+0x58/+0x5C`; mouse-wheel accumulates in global `DAT_1D840` and shifts
  the view by whole lines after 120 units (0x53F0).
* Timer `0xB` is killed at the start of each repaint (0x5670); timers
  `0x3E9/0x3EA/0x3EB` clear the three status fields after the timeout supplied
  by interface slots 11..13 (host uses 3000 ms and 10000 ms); timer `0x89`
  with 500 ms appears in the connection/status logic; timer ID 1 with 100 ms in
  the status window.
* `WM_CLOSE` → 0x2990 → host exit callback → sets the daemon shutdown event
  `g_daemon+0x28` and begins daemon shutdown; the callback returns nonzero, so
  the dispatcher lets `DefWindowProc` complete the close.

### 4.3 Registry (`ADVAPI32`)

Key: `HKEY_CURRENT_USER\Software\Bloodlust\<title>` where `<title>` is the wide
string passed as slot-0 arg 3 (`"Blade&Soul Ranking Daemon"` in this daemon).
Opened by `RegCreateKeyExW(hKey, lpSubKey, 0, NULL, 0, 0x2001F, NULL, &out, NULL)`
(0x2810); closed with `RegCloseKey`.

| Value | Type | Field | Default |
|---|---|---|---|
| `GEO_X`,`GEO_Y`,`GEO_WIDTH`,`GEO_HEIGHT` | REG_DWORD (4) | +0x60,+0x64,+0x68,+0x6C | 0x80000000,0x80000000,0x400,0x1E0 |
| `LOGVIEW_COLOR` | REG_DWORD | +0x70 | `GetSysColor(COLOR_WINDOW)` |
| `FONT_COLOR_ERROR` | REG_DWORD | +0x7C | 0x000000FF |
| `FONT_COLOR_DEBUG` | REG_DWORD | +0x80 | 0x00000000 |
| `FONT_COLOR_INFO` | REG_DWORD | +0x84 | 0x00FF0000 |
| `FONT_COLOR_TRACE` | REG_DWORD | +0x88 | 0x00808080 |
| `LOG_FONT`,`WINDOW_FONT` | REG_BINARY (3), 0x5C bytes | +0x94,+0xF0 | LOGFONTW "Courier New", height `-MulDiv(10,LOGPIXELSY,72)` |
| `LOG_COUNT` | REG_DWORD | +0x14C | 100000 |
| `FILTER_ERROR`,`FILTER_DEBUG`,`FILTER_TRACE`,`FILTER_REVERSE` | REG_DWORD → bool | +0x150..0x153 | 1,1,1,0 |
| `FILTER_TEXT` | REG_SZ (1) | +0x154 (cap 0x400 wchar) | `L""` |
| `CONN_AUTO` | REG_DWORD → bool | +0x1154 | 0 |
| `CONN_PORT` | REG_DWORD | +0x1158 | 27518 |
| `CONN_HOST` | REG_SZ | +0x115C (cap 0x100 wchar) | `L"blgame"` |

`CONN_*` are only saved when `tool+0x50 != 0` (slot-0 arg 9); the daemon passes
0, so it never persists network settings.

### 4.4 Common dialogs / file format

* `ChooseFontW` (0x91B0: `Flags=0x41`, `nFontType=0x2000`; 0x9350:
  `Flags=0x2041`, `nSizeMin=8`, `nSizeMax=10`) edits LOG_FONT and WINDOW_FONT.
* `ChooseColorW` (0x90F0, `Flags=3`, custom colours at `DAT_1D030`) edits
  background and the four level colours.
* `GetSaveFileNameW` (0x7CB0; `lStructSize=0x98`, `Flags=0x80000A`, initial dir =
  current directory) implements "save log as"; status strings `saving...` /
  `save done.` shown for 3 s.
* File writer (0x5C80): `_wfopen_s(path,L"wt")`, each record converted with
  `WideCharToMultiByte(CP_ACP,0,text,-1,buf,4000,NULL,NULL)` and written as
  `"%s\n"` — i.e. **ANSI/current code page, one line per record, LF-only**.
  Errors: `L"nothing to save."`, `L"[%d] Cannot open file '%s'"` (shown via
  status slot 2 for 10 s).

### 4.5 Threading / messages / encodings

* One critical section protects the log record queue and the six counters
  (`EnterCriticalSection(logWindow+0x88)` in 0x33F0 and 0x34F0).
* Cross-thread text writes do **not** carry the string in `PostMessageW`: the
  producer copies a refcounted record into the protected queue; only
  `PostMessageW(main,0x402,0,0)` (from 0x34F0) asks the GUI thread to refresh the
  status bar.  `WM_APP`-range custom messages are `0x400..0xBFFF` (slot 23 of
  each window class); specifically `0x402` (status refresh), `0x404`
  (connect/focus shortcut), and `0x40B` which is **`SB_SETTEXT`** sent to the
  `msctls_statusbar32` object at `main+0x1370` (`wParam` = part index 0/1/2,
  `lParam` = wide string pointer — **not** a message to the log view).
* All internal text is UTF-16LE (`wchar_t`), all GDI text APIs are the `W`
  forms.  The host formats at most `0x7B8` wcharacters per line; the log view
  stores/reads NUL-terminated wide lines and supports a horizontal scroll offset
  in wchar units.  Maximum scrollback = `LOG_COUNT` (default 100000,
  registry-overridable) circular slots.
* The DLL is SAFESEES (`DllChar=0x140`), uses /GS, a private `HeapCreate` heap for
  all its allocations, and `DisableThreadLibraryCalls`.

## 5. Algorithms (pseudocode)

```c
// ---- exports -------------------------------------------------------------
const wchar_t* GetInterfaceVersion(void) { return L"1"; }   // 0x1010

IConsole* CreateConsoleWindow(HMODULE hMod) {                // 0x1020
    if (!g_heap) g_heap = HeapCreate(0,0,0);
    IConsole* p = (IConsole*)HeapAlloc(g_heap,0,0x18);
    if (!p) return NULL;
    p->vt   = &vt_184D0;
    p->hMod = hMod;
    p->obj  = NULL;
    return p;
}

void DestroyConsoleWindow(IConsole* p) {                     // 0x1080
    if (p) HeapFree(g_heap,0,p);          // NOTE: no vtable destructor call
    if (g_heap) { HeapDestroy(g_heap); g_heap = NULL; }
}

// ---- interface slot 0 : initialize --------------------------------------
bool Init(IConsole* self, HINSTANCE hInstOverride,
          const wchar_t* title, const wchar_t* unusedClass,
          void* p5, void (*exitFn)(void),
          bool* reloadFlag, bool* shutdownFlag, void* p9, void* hook)
{                                                             // 0x10F0
    SetupGlobals(hInstOverride, self->hMod);                  // 0xAD60
    CConsoleWindow* w = HeapAlloc(g_heap,0,0x1380);
    if (w) w = CConsoleWindow_ctor(w, title);                 // 0x1510
    self->obj = w;
    InitWindow(w, p5, exitFn, reloadFlag, shutdownFlag, p9, hook); // 0x1930
    return true;                                              // even if w==NULL
}

void CConsoleWindow_ctor(CConsoleWindow* w, const wchar_t* title) { // 0x1510
    zero(w, 0x1380); w->vt = &vt_19950;
    w->title = wide_strdup(g_heap, title);        // -> +0x40
    w->children = NULL;
    w->logWin  = HeapAlloc(g_heap,0,0x108) -> CLogWindow_ctor(0x2D50);
    w->toolWin = HeapAlloc(g_heap,0,0xB0)  -> CToolWindow_ctor(0x6A10);
    w->logCtl  = HeapAlloc(g_heap,0,0x50)  -> small child (0x1510 inline);
    link_all_children(&w->children, &w->childCount);
    InitializeCriticalSection(...); reserve_two_40000_byte_arrays();
}

void InitWindow(CConsoleWindow* w, void* p5, void(*exitFn)(void),
                bool* reload, bool* shutdown, void* p9, void* hook) // 0x1930
{
    w->x=0x80000000; w->y=0x80000000; w->w=0x400; w->h=0x1E0;
    w->filters = 0x01010100;  // ERROR,DEBUG,TRACE on; REVERSE off
    w->filterText = L"";
    w->connAuto=false; w->connPort=27518; w->connHost=L"blgame";
    SetDefaults(w, &w->x);    // 0x1C50 (colours + fonts + LOG_COUNT)
    LoadRegistry(w);          // 0x1DF0 (only overwrites values present)
    w->callback1 = p5;        // +0x50  (host: 0)
    w->exitCallback = exitFn; // +0x58
    w->tool->reloadEnabledPtr = reload;   // tool+0x40
    w->tool->shutdownEnabledPtr = shutdown;// tool+0x48
    w->tool->p9 = p9;                      // tool+0x50 (host: 0)
    w->hook = hook;                        // +0x1378
    if (p9 && *(void**)(p9+0x10)) g_marker=0x50;
    g_hAccel = LoadAcceleratorsW(hInst,MAKEINTRESOURCE(40000));
}

// ---- interface slot 2 : create HWND and run loop --------------------------
void ShowRun(IConsole* self) {                                // 0x1240
    CConsoleWindow* w = self->obj;
    CREATESTRUCT cs; w->vt->GetCreateParams(w,&cs);           // 0x1870
    RegisterWindowClassIfNeeded(w);                           // 0xB0F0
    CreateWindowExW(cs.dwExStyle, cs.lpszClass, cs.lpszName, cs.style,
                    cs.x,cs.y,cs.cx,cs.cy, NULL, cs.hMenu, NULL, &w);
    ShowWindow(w->hwnd, SW_SHOW);
    MessageLoop();                                            // 0xAEE0
}

// ---- slot 1 : destroy ----------------------------------------------------
void Destroy(IConsole* self) {                                // 0x11B0
    if (!self->obj) { GlobalCleanup(); return; }
    SaveRegistry(self->obj);                                  // 0x23F0
    for (child = obj->children; child; child = child->next) child->vt[0](child,1);
    DestroyWindow(obj->hwnd);
    obj->vt[0](obj);                                          // 0x1740
    HeapFree(g_heap,0,obj); self->obj = NULL;
    GlobalCleanup();                                          // 0xAE10
}

// ---- slot 14 : enqueue a log record from any thread ----------------------
void EnqueueLogRecord(CLogWindow* log, LogRecord* r) {        // 0x33F0
    if (!r) return;
    int level = r->iface->vt[2](r->iface);                    // level query
    if (level < 1 || level > 5) return;                       // unsigned "level-1<5"
    if (!r->iface->vt[0](r->iface)) return;                   // enabled flag
    EnterCriticalSection(&log->cs);                           // log+0x88
    p = &log->queueWrite;                                     // +0xB8
    if (p >= log->queueBegin && p <= log->queueEnd) {         // in-ring fast path
        if (p == log->queueEnd) GrowOrWrap(log);              // 0x3D00
        *p = r;
    } else {
        if (p == log->queueEnd) GrowOrWrap(log);
        *p = r;                                               // re-mapped slot
    }
    log->queueWrite++;
    LeaveCriticalSection(&log->cs);
}

// ---- slot 15 + 0x34F0 : counters / status refresh ------------------------
void SetCounters(log, int a..f) {
    EnterCriticalSection(&log->cs);
    log->f0=a; log->f4=b; log->f8=c; log->fc=d; log->100=e; log->104=f;
    LeaveCriticalSection(&log->cs);
    PostMessageW(mainHwnd, 0x402, 0, 0);
}

// ---- timer callback (main frame slot 24) --------------------------------
void OnTimer(main, UINT id) {                                 // 0x2C90
    if (id==0x3E9 || id==0x3EA || id==0x3EB) {
        KillTimer(mainHwnd,id);
        SendMessageW(logviewHwnd,0x40B, id-0x3E9, (LPARAM)L"");
    }
}

// ---- logview paint ------------------------------------------------------
void PaintLogView(CLogView* v) {                              // 0x5670
    KillTimer(v->hwnd, 0xB);
    GetClientRect(v->hwnd,&rc);
    hbm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    hdcMem = CreateCompatibleDC(hdc); SetBkMode(hdcMem,TRANSPARENT);
    SelectObject(hdcMem,hbm); if(v->font) SelectObject(hdcMem,v->font);
    GetScrollInfo(hwnd,SB_VERT,&siV); GetScrollInfo(hwnd,SB_HORZ,&siH);
    count = number_of_lines_to_draw(readPos,writePos,siV.nPos,pageLines);
    FillRect(hdcMem,&rc, v->brush ? : GetSysColorBrush(COLOR_WINDOW));
    for (i=0;i<count;i++) {
        r = ring[(readPos + i + siV.nPos % LOG_COUNT) % LOG_COUNT];
        if (siH.nPos < wcslen(r->text)) {
            rect.top = y; rect.bottom = y + v->lineHeight;
            SetTextColor(hdcMem, *((COLORREF*)(main+0x74) + level_to_colour(r)));
            DrawTextW(hdcMem, r->text + siH.nPos, -1, &rect, 0x20 /*DT_SINGLELINE*/);
        }
        y += v->lineHeight;
    }
    SelectObject(hdcMem,old...); DeleteDC(hdcMem); ReleaseDC(...);
    InvalidateRect(hwnd,NULL,FALSE);
}

// ---- save log -----------------------------------------------------------
void SaveLog(CLogView* v, const wchar_t* path) {              // 0x5C80
    n = writePos - readPos + 1;
    if (!ring[readPos] || n<1) { status(L"nothing to save.",10s); return; }
    if (_wfopen_s(&f,path,L"wt")) { status(format(L"[%d] Cannot open file '%s'"),10s); return; }
    for (i=0;i<n;i++) { line = ring[(readPos+i)%LOG_COUNT]->text;
        WideCharToMultiByte(CP_ACP,0,line,-1,ansi,4000,NULL,NULL);
        fprintf(f,"%s\n",ansi); }
    fclose(f);
}
```

Generic WndProc dispatch (0xA160) is worth reproducing verbatim in spirit:

```c
LRESULT WndProc(hwnd,msg,wparam,lparam) {
    obj = (msg==WM_NCCREATE) ? CREATESTRUCT->lpCreateParams : GetWindowLongPtr(hwnd,0);
    if (msg==WM_NCCREATE) SetWindowLongPtr(hwnd,0,obj);
    handled = obj->vt[0xA160/8](obj,msg,wparam,lparam,&result); // virtual Dispatch
    if (msg==WM_NCDESTROY) { SetWindowLongPtr(hwnd,0,0); obj=NULL; }
    return handled ? result : DefWindowProcW(...);
}
// virtual Dispatch for normal windows:
if (msg-0x400 < 0x7C00) return obj->vt[23](obj,msg,wparam), true;   // custom msgs
switch(msg) { WM_CREATE: vt[8]; WM_DESTROY: vt[7]; WM_SIZE: vt[12];
              WM_MOVE: vt[13]; WM_CLOSE: handled = !vt[10](obj);
              WM_COMMAND: vt[21](obj,LOWORD(wp)) / vt[22](obj,LOWORD(wp),HIWORD(wp));
              WM_MOUSEWHEEL: vt[18]; ... }
```

## 6. Constants, enums, result codes, strings

* Version string: `L"1"` @0x184C8; `GetInterfaceVersion` returns a pointer to it.
* Export RVAs: 0x1010 / 0x1020 / 0x1080 (ordinals 3 / 1 / 2).
* Message IDs: `0x402` refresh status, `0x404` connect/focus shortcut, `0x40B`
  status text (`wParam` 0=state, 1=busy, 2=message); custom range
  `0x400..0xBFFF`; `WM_COMMAND` IDs 0xC9..0xD2 (toolbar/menu), 0x9C41..0x9C49
  (accelerators).
* Timers: 0x3E9/0x3EA/0x3EB (status clear, 3 s/10 s used by host), 0x89 (500 ms
  connection/status), 0xB (logview refresh), 1 (status, 100 ms).
* `SetTimer` IDs 0x3EA/0x3EB are used by host slot 12/13 with 3000/10000 ms.
* Window class names: `BnS Console:Main`, `BnS Console:Log`,
  `BnS Console:LogControl`, `BnS Console:LogView`, `BnS Console:Status`,
  `BnS Console:Tool`; dialog classes `Console Setting`, `button`, `static`,
  `msctls_statusbar32`.
* Status-text table (EXE:0x9E340, index → string):
  0 UNKNOWN, 1 STOPPED, 2 STOPPING, 3 STARTING, 4 RUNNING, 5 INVALID,
  6 FLUSHING, 7 COOLDOWNING, 8 COOLDOWNED, 9 RELOADING.
* Other status strings: `connected.`, `closed.`, `closing...`, `connecting...`,
  `reloading done.`, `reloading...`, `shutdown done.`, `shutdowning...`,
  `save done.`, `saving...`, `nothing to save.`, `[%d] Cannot open file '%s'`.
* File-version resources: FileDescription/ProductName/InternalName =
  "BnS Console Library"; version `0, 0, 210, 359`; company copyright
  "Copyright (C) 2009 - 2010, Bloodlust, NCSoft"; PDB path mentions
  `ConsoleLib\lib\bsConsole_sv64.pdb`.
* Icons/cursors: `LoadIconW(NULL,(LPCWSTR)0x7F00)` = `IDI_APPLICATION`,
  `LoadCursorW(NULL,(LPCWSTR)0x7F00)` = `IDC_ARROW`.
* Main window style `0x02CF0000`, menu/accelerator resources 0x10001 / 0x9C40
  (40001 / 40000), `LOGPIXELSY = 0x5A (90)`, default point size 10,
  `LOG_COUNT = 100000`, default `CONN_PORT = 27518`.
* Host log-level → console-colour lookup table at EXE:0x692F8:
  `{2,3,5,4,0,0,...}` (values for levels 0..3; zero disables the level).

## 7. Interfaces used from / provided to other subsystems

**Provided to the daemon**

* Three exports and the 17-slot interface vtable documented in §3.1.
* A `LogMedia`-compatible sink: EXE:0x39B60 formats each log record and calls
  EXE:0x39AE0, which forwards records to interface slot 14.  Levels 1..5 are
  accepted by the DLL; the host's enable table is `{2,3,5,4}` for levels
  0(trace),1(debug),2(warn?),3(notice), other levels suppressed.
* State/text notifications through slots 11/12/13 and enable flags through
  slots 6..8.  The daemon's `SetState()` maps 10 states via EXE:0x9E340.
* Exit handler: slot-0 arg 6 = EXE:0x39590, invoked on `WM_CLOSE`; it sets the
  daemon's shutdown event `DAT_7FF6BFA40B70+0x28`, then triggers daemon stop.
  There is **no** command-string callback from the DLL to the daemon.

**Used from other subsystems**

* `LoadLibraryW/GetProcAddress/FreeLibrary` in the host — the DLL is loaded
  only in window-console run mode (`DaemonConfig::runMode==2`), selected by
  `--window` on the command line (`Memory.cpp:108`).  `--window-exitcmd` is
  documented in help but not parsed specially.
* Management-command channel is the **named pipe** `\\.\pipe\bns_daemon_%08x`
  (PID) created in `PipeConsole.cpp:850` with `CreateNamedPipeW(...,PIPE_TYPE_MESSAGE|...,
  6,4,0x2000,0x2000,5000,...)`; commands include `reload-req` and `shutdown`.
  WindowConsole's reload/shutdown helpers (EXE:0x395C0/0x395F0) enqueue into
  that same command queue.  This is outside `bsConsole_sv64.dll`.
* Registration persistence: HKCU\Software\Bloodlust\<title> (§4.3).
* No Winsock/file-I/O APIs are imported by the DLL; the log file writer uses
  `MSVCR100!_wfopen_s/fprintf`, and the network-log "Connect" controls only
  manipulate UI state in this build.

## 8. Open questions / UNVERIFIED

1. **UNVERIFIED: purpose of slot 16 (0x10C0).** It re-writes the interface
   vtable and tail-calls slot 1; no xref to RVA 0x18550 was found in .text.  It
   may be a leftover constructor/destructor and could simply be omitted, but a
   binary-compatible reconstruction should keep a 17-slot vtable with this entry.
2. **UNVERIFIED: class-name argument (slot-0 arg4).** The daemon passes
   `L"RankingDaemon"`, but 0x10F0 never reads `r9`; it is discarded.  It may be a
   remnant of a different DLL interface version (the host never calls
   `GetInterfaceVersion`).
3. **UNVERIFIED: `hook` (slot-0 arg10 / `main+0x1378`).** The host passes the
   address of a `ret 0` stub (EXE:0x35450).  The DLL stores it as if it were a
   vtable pointer and 0x2D00/0x2D20 call `**(p+8)` / `*p`.  No code path in the
   daemon's normal window session was found that reaches those two methods; a
   faithful reconstruction should store the value but avoid dereferencing it
   unless a caller actually does.
4. **UNVERIFIED: exact transport for the Tool window's "Connect" feature.**
   `CONN_HOST/CONN_PORT/CONN_AUTO` and strings `connected/closed` are present,
   but the DLL imports no socket APIs.  It may have been compiled out or routed
   through a callback that the daemon leaves NULL (`tool+0x50`).
5. **UNVERIFIED: level→colour mapping.** 0x33F0 accepts levels 1..5 and the
   paint code indexes `main+0x74 + index*4`; the host's table
   `{2,3,5,4}` suggests a remap, but the record's virtual level getter could not
   be resolved unambiguously (Ghidra points it into code at 0x38E50).  Registry
   names strongly suggest ERROR/DEBUG/INFO/TRACE for +0x7C/+0x80/+0x84/+0x88.
6. **UNVERIFIED: exact caller of WindowConsole::Run (EXE:0x39550)**, which is
   the only path observed to call interface slot 2.  It is reached through the
   host's WindowConsole vtable slot 3; the daemon main-loop call site was not
   pinned down.
7. **UNVERIFIED: maximum line length of a stored log record.**  The host
   formats at most 0x7B8 wchars; the DLL allocates 0x800-byte buffers for some
   child controls.  The precise per-line wide-buffer capacity in the ring is
   inferred, not proven.
8. `--window-exitcmd` is only a help string; if it actually selected a legacy
   mode, that mode is not implemented in the code examined.

## 9. Reconstruction checklist

1. Export exactly three functions by name and ordinal (1 Create, 2 Destroy,
   3 GetInterfaceVersion); version = pointer to static `L"1"`.
2. Use a private heap (`HeapCreate(0,0,0)`) for wrapper + inner objects and
   children; `DestroyConsoleWindow` frees only the wrapper and destroys the heap.
3. Wrapper = 0x18 bytes, vtable with **17** entries in the exact order of §3.1;
   keep all 17 function pointers even if some are no-ops.
4. Slot 0 must accept **10 arguments** (rcx + rdx/r8/r9 + 6 stack args), store
   them exactly as in §4.1, allocate 0x1380 bytes, and return 1.
5. Implement the 0x1380 object layout of §3.3, especially +0x40 (registry key
   suffix), +0x50/+0x58 (host callbacks), +0x60..0x14C (settings), and the
   three child pointers at +0x1360/+0x1368/+0x1370.
6. Registry: `HKCU\Software\Bloodlust\<title>` with the 19 values and defaults
   in §4.3; load only present values, save all on Destroy.
7. Register the six window classes with the names/styles in §3.4,
   `WNDPROC=0xAF90`-equivalent, `cbWndExtra=8`, `IDI_APPLICATION/IDC_ARROW`.
   Create HWNDs lazily in slot 2; run `GetMessageW` loop with accelerators.
8. Custom messages: handle `0x400..0xBFFF` via a per-window virtual method;
   implement 0x402, 0x404, 0x40B (wParam 0/1/2) and timers 0x3E9..0x3EB, 0xB.
   `WM_CLOSE` must call the slot-0 exit callback.
9. LogView: circular ring of `LOG_COUNT` records, `CRITICAL_SECTION` on insert,
   double-buffered paint with `FillRect`/`SetTextColor`/`DrawTextW(DT_SINGLELINE)`,
   vertical and horizontal `SCROLLINFO`, `GetTextMetricsW` line height.
10. Implement slots 11..15 exactly (status strings, timers, enqueue, counters,
    `PostMessageW(0x402)`), plus "save log" as CP_ACP `fprintf("%s\n")` lines.
11. Dialogs: `ChooseFontW`/`ChooseColorW`/`GetSaveFileNameW` with the flags in
    §4.4 and the status strings in §6.
12. Do not implement a command-input callback or pipe: those belong to the
    daemon's `PipeConsole`, not to this DLL.
