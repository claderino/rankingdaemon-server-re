# REPORT XmlReader_sv64.dll (NCSoft `XmlReader`, x64, VS2010, statically linked libxml2 2.7.3 + Expat)

All RVAs in this report are **DLL RVAs** unless marked `host:` (image base `0x7ff6bf9a0000`).
DLL image base `0x180000000`; a `PTR_FUN_180012345` in the annotated listing therefore means RVA `0x12345`.
All host call sites were re-resolved with `python showfn.py <host rva>`; all DLL slots with
`python showfn.py --dll XmlReader_sv64 <rva>` and by reading the qwords of the v tables directly.

## 1. Summary

`XmlReader_sv64.dll` is a **general-purpose XML DOM reader** with two public object families:

* **`IXmlReader`** (`CreateXmlReader`, 0x18-byte object, vtable `0x1B9E58`, **12** slots). It reads a file
  (`slot 0x30`) or a memory buffer (`slot 0x38`) into an `XmlDocImpl` DOM, owns a wildcard file enumerator
  (`slot 0x20`), and destroys documents (`slot 0x40`). The daemon initialises it with `init(0,0,0)`
  (`host:0x312F` on the datareader path, `host:0x3B9A` on the game-list path), i.e. **libxml2 backend**;
  a non-zero flag selects the Expat backend.
* **`IXmlConfigReader`** (`CreateXmlConfigReader`, 0x58-byte object, vtable `0x0E48F8`, **8** slots). It
  consumes the `IXmlReader` and maps `<option name='..' value='..'/>` elements onto a caller-supplied
  schema, producing a flat packed config buffer (fixed fields + concatenated strings).

`GetInterfaceVersion` returns `L"13"`. Both host paths that use the version (game list host `0x3B4A`,
config reader host `0x31F5..0x3200`) require exactly that string via `_wcsicmp`. The string
`lib xmlreader %s.0` (host RVA `0x7D028`, used at `RankingDaemon.cpp.c:271`) is **only a `--version`
console print**, not a run-time check. The data-reader path (`DataManager.cpp.c`, `sub_030B0`) calls
`GetInterfaceVersion` but *discards* the result (`host:0x30F0`); there is no "32" requirement on this DLL
(the `L"32"` check in `REPORT_datareader.md` concerns the **statically linked datareader**, a different module).

Host usage, resolved (all `host:` RVAs):

| Host function | Call site | DLL call | Purpose |
|---|---|---|---|
| `DataManager::LoadData` `sub_030B0` | `host:0x312F` | `IXmlReader::vt[0](xml,0,0,0)` | init (libxml2) |
| `GameChannel::LoadGameList` `sub_03A10` | `host:0x3B9A` | `IXmlReader::vt[0](xml,0,0,0)` | init (libxml2) |
| `DataManager::LoadData` | `host:0x31D8` | `IDataReader::vt[0x30]` (exe-internal) | load tables; uses DLL slots `0x20`, `0x38` internally |
| `GameChannel::LoadGameList` `sub_03A10` | `host:0x3BCF` | `IXmlReader::vt[0x30](xml, path)` | read `game-list.config.xml` |
| `GameChannel::LoadGameList` | `host:0x3FFA` | `IXmlReader::vt[0x40](xml, doc)` | destroy DOM |
| `InfoGateChannel::LoadInfoGateList` `sub_07220` | `host:0x?` (same pattern as `sub_03A10`) | slots `0`, `0x30`, `0x40` | read `infogate-list.config.xml` |
| `Channel::LoadConfig` `sub_031E50` | `host:0x32066` | `CreateXmlConfigReader(xml)` | create config reader |
| `Channel::LoadConfig` | `host:0x320E1` | `cfg->vt[8](cfg, defs, 30, allocCb, 0x78)` | install 30-option schema |
| `Channel::LoadConfig` | `host:0x32188` | `cfg->vt[0x28](cfg, path, L"rankingd", 0)` | read `rankingd.config.xml` |
| `Channel::LoadConfig` | `host:0x320FB`/`0x321A2` | `cfg->vt[0x30](cfg)` | get last error string |
| `Channel::LoadConfig` | `host:0x321C9`/`0x32125` | `DestroyXmlConfigReader`, `DestroyXmlReader` | cleanup |

Only **five** of the twelve `IXmlReader` slots and **four** of the eight config-reader slots are used by the
daemon, but a binary-compatible replacement must retain all slot positions and object sizes. The
libxml2/Expat internals are not directly visible; only their observable effects (encoding detection,
entity decoding, comment/text skipping, line numbers) matter.

## 2. Functions

### 2.1 Exports (exact RVAs and signatures)

| Ord | RVA | Inferred signature | Behaviour |
|---|---|---|---|
| 1 | `0xA010` | `IXmlConfigReader* CreateXmlConfigReader(IXmlReader* xml)` | returns NULL if `xml==NULL`; allocates **0x58** bytes from the DLL's shared `HeapCreate(0,0,0)` (`0x1E3360`), installs vtable `0x0E48F8`, `+8 = xml`, `+0x10..+0x48 = 0`, `+0x50 = 0x0100` (word). |
| 2 | `0x9F70` | `IXmlReader* CreateXmlReader(void)` | calls `sub_08570(0)` (lib init), `operator new(0x18)`, installs vtable `0x1B9E58`, `+8 = &default_FileIO_vptr@0x1E1D18`, word `+0x10 = 0`. Returns NULL on allocation failure. |
| 3 | `0xA300` | `void* DecodeFromConfigPacket(size_t* outSize, const void* pkt, size_t strEnd, size_t strBase, const int* fieldOffsets, size_t structSize, int fieldCount, const FieldDesc* fields, void* (*alloc)(size_t))` | generic packet decoder; **not called by the daemon** (`host:0x322...`: `GetProcAddress` only, result discarded). |
| 4 | `0xA080` | `void DestroyXmlConfigReader(IXmlConfigReader** pp)` | NULL-safe; calls `cfg->vt[0x38](cfg,0)` (release strings/arrays), then `HeapFree(sharedHeap, cfg)`. Does **not** NULL the caller's pointer. |
| 5 | `0x9FB0` | `void DestroyXmlReader(IXmlReader* xml)` | NULL-safe; `sub_09250(xml)` (release document/FileIO + bookkeeping), `operator delete(xml)`, decrements global init count `0x1E3368`, destroys shared heap when count < 1. |
| 6 | `0xA0C0` | `void* EncodeToConfigPacket(size_t* outSize, const void* base, int fieldCount, const FieldDesc* fields, size_t fixedSize, const int* fieldOffsets, void* (*alloc)(size_t))` | generic packet encoder; **not called by the daemon**. |
| 7 | `0x9F60` | `const wchar_t* GetInterfaceVersion(void)` | returns pointer to `L"13"` at DLL RVA `0x1B9EB8`. |

### 2.2 `IXmlReader` vtable at `0x1B9E58` (12 slots — the datareader report's "11 slots" omitted `+0x58`)

| Slot | Func RVA | Inferred signature | Purpose |
|---|---|---|---|
| `+0x00` | `0x92F0` | `bool Init(IXmlReader*, IXmlFileIO* io, void* reserved, char backendFlag)` | stores `+0x10 = backendFlag`, `+8 = io ? io : &default_0x1E1D18`, `+0x11 = 1`; if flag==0 calls `sub_02930(reserved)` (libxml2 init), else `sub_01A80(reserved)` (Expat init). Host always calls `(xml,0,0,0)`. |
| `+0x08` | `0x93E0` | `void* SetErrorSink(IXmlReader*, void* sink)` | swaps global error-sink pointer `0x1E3260` (backend 0) / `0x1E3248` (backend 1), returns previous. |
| `+0x10` | `0x9410` | `void* GetErrorSink(IXmlReader*)` | returns the corresponding global sink. |
| `+0x18` | `0x9320` | `void Close(IXmlReader*, bool destroyHeap)` | if `+0x11`: clears `+8`, decrements backend refcount `0x1E325C`, releases FileIO (`sub_01B00()`) or libxml2 state, optionally `HeapDestroy(0x1E3360)` + `sub_08570(flags)`; sets `+0x11 = 0`. **Not a name getter** (the `vt[0x18]` calls in `ElReaderImpl.cpp.c` are on datareader-internal interfaces, see §7). |
| `+0x20` | `0x91F0` | `IXmlFileIO* GetFileIO(IXmlReader*)` | returns `xml+8`. The default object's vtable is `0x1B99C8` (`XmlReaderFileIO`), with slot `0` = `sub_08DB0(path, wildcard, flag)` = enumerate matching files. |
| `+0x28` | `0x9920` | `bool ParseWithBuilder(IXmlReader*, const wchar_t* path, IXmlSaxBuilder* sink)` | SAX path: opens file, calls `sink->vt[0]()` (begin), builds elements with `XmlSaxBuilder`, calls `sink->vt[0x10](node)` for each element. Logs `L"start parsing xml., file: %s"`, `L"element parsing error, file: %s, line: %d"`, `L"start element error, ..."`, `L"end parsing xml., file: %s"`. **Unused by the daemon.** |
| `+0x30` | `0x9620` | `XmlDocImpl* ReadFile(IXmlReader*, const wchar_t* path)` | validates path; validates 0x50-byte header via `vt[0x50]`; if header valid reads whole file with `CreateFileW/GetFileSizeEx/ReadFile` and calls `vt[0x38]` (read memory); otherwise libxml2 `xmlReadFile(path,0,0)` (global `0x1E32D8`) or Expat `sub_01E20(path)`. Errors via error sink: `L"invalid filename."`, `L"xml read by libxml failed. file: %s"`, `L"xml read by expat failed. file: %s"`. **Used by host game/infogate list loaders.** |
| `+0x38` | `0x9430` | `XmlDocImpl* ReadMemory(IXmlReader*, const void* buf, size_t len, const wchar_t* name)` | returns NULL for null/empty buffer; checks `vt[0x58]` header; libxml2 `xmlReadMemory(buf,len,0,0,0)` (global `0x1E32E0`) wrapped in `XmlDocImpl`; Expat `sub_01B80(buf,len,name)` with encoding forced to `L"UTF-8"`. Errors `L"xml read by libxml failed. file: %s"` / `L"xml read by expat failed. file: %s"`. **Used by datareader and config reader.** |
| `+0x40` | `0x98E0` | `void DestroyDoc(IXmlReader*, XmlDocImpl* doc)` | `doc->vt[0x30](doc,0)` then `HeapFree(sharedHeap,doc)`. **Used by host and config reader.** |
| `+0x48` | `0x9200` | `XmlDocImpl* NewDoc(IXmlReader*)` | HeapAlloc 0x20, vtable `0x1B9738`, fields zeroed. |
| `+0x50` | `0x9E80` | `bool CheckHeader(void* hdr)` | `hdr && sub_064F0(hdr)`. |
| `+0x58` | `0x9E10` | `bool CheckHeaderSized(void* hdr, size_t size)` | `size > 0x50`, qword@0 == `0x424C534F42584D4C` (bytes `LMXBOSLB`), byte@8 == 3, dword at `+0x0C` (qword@8 >> 32) == `size`. |

### 2.3 `IXmlConfigReader` vtable at `0x0E48F8` (8 slots)

| Slot | Func RVA | Inferred signature | Purpose |
|---|---|---|---|
| `+0x00` | `0x37A0` | `bool SetGroupedDefinitions(cfg, Def38* defs, int count, void*(*alloc)(size_t), size_t structSize)` | same as slot `8` but **0x38-byte** entries, sets `+0x50 = 1` (versioned/grouped mode). Used by the version-aware config writer; not used by the daemon. |
| `+0x08` | `0x3620` | `bool SetDefinitions(cfg, Def28* defs, int count, void*(*alloc)(size_t), size_t structSize)` | stores defs at `+0x10`, count at `+0x20`, alloc cb at `+0x40`, structSize at `+0x48`, `+0x50 = 0`; allocates `count*8` ptr-array (`+0x28`) and `count` seen-flags (`+0x30`), zeroed; pre-fills defaults for entries with `type != 2`. Logs `L"Already read completed"` / `L"Invalid parameter, def: %p, cnt: %d, create: %p, struct size: %d"`. **Used by host:0x320E1 with (defs@0x9F760, 30, allocCb, 0x78).** |
| `+0x10` | `0x848E0` | `UNVERIFIED` (small getter/helper, reachable only through generic paths) | not called by daemon. |
| `+0x18` | `0x3AC0` | `void* LoadFromMemory(cfg, size_t* outSize, const void* mem, size_t len, const wchar_t* fileName, const wchar_t* module, uint major, ..., bool createDefault, bool flags)` | common loader: optionally creates/overwrites config file, reads through `xml->vt[0x38]`, validates. |
| `+0x20` | `0x3970` | `void* Load(cfg, size_t* outSize, const wchar_t* fileName, const wchar_t* module, char flag, uint major, uint minor, char createDefault, char flags)` | real loader (called by slot `0x28`); ensures directories (`sub_04C20`), calls `sub_03CD0` (read file via FileIO) → `sub_03ED0` (validate) → `sub_05E70` (pack). |
| `+0x28` | `0x3920` | `void* LoadConfig(cfg, const wchar_t* fileName, const wchar_t* module, char flags)` | forwards to slot `0x20` with `(outSize, fileName, module, 0, -1, -1, 0, flags)`. Returns the packed buffer or NULL. **Used by host:0x32188.** |
| `+0x30` | `0x61D0` | `const wchar_t* GetError(cfg)` | returns `cfg->errorString` at `+0x38` (built by `sub_03C50` with `_vscwprintf`/`HeapReAlloc`). |
| `+0x38` | `0x3500` | `void Destruct(cfg, bool free)` | calls `sub_03530` (frees string arrays and error string) then optionally `operator delete`. Called by `DestroyXmlConfigReader` with free-flag 0 because the object lives in the shared heap. |

### 2.4 `XmlDocImpl` (0x20 bytes), vtable `0x1B9738`

| Slot | RVA | Meaning |
|---|---|---|
| `+0x00` | `0x6140` | valid/document-loaded flag (byte at `+8`) |
| `+0x08` | `0x6160` | returns `doc+0x10` (UNVERIFIED: internal pointer) |
| `+0x10` | `0x6220` | **returns root element** (`doc+0x18`) — used by host game/infogate loaders and by config validator |
| `+0x18` | `0x66A0` | estimated serialized size (0x51 header + name length + 0x78 per node) |
| `+0x20` | `0x6710` | serialize DOM to caller buffer with 0x50-byte `LMXBOSLB`/v3 header |
| `+0x28` | `0x6850` | deserialize DOM from such a buffer |
| `+0x30` | `0x65F0` | destructor; `+0x38` = deleting destructor |

### 2.5 `XmlElementImpl` — two adjacent vtables in each 0x78-byte element: `0x1B95E8` (element API, at `+0`) and `0x1B9658` (node interface, at `+8`)

Element API (`0x1B95E8`), slots used by the host:

| Slot | RVA | Meaning / host use |
|---|---|---|
| `+0x00` | `0x7580` | child element count (iterates via slot `0x08`/`0x10`) |
| `+0x08` | `0x75E0` | **first child *element*** (skips text/comment nodes by testing type==1); `host:0x3C17` |
| `+0x10` | `0x7660` | **next sibling *element***; `host:0x3E74`, `0x3EB1` |
| `+0x18` | `0x6220` | **element name** (`wchar_t*` at `+0x18`); `host:0x3C46`, `0x3E84` |
| `+0x20` | `0x6230` | **line number** (int at `+0x30`); `host:0x3E4C`, `0x3E79` |
| `+0x28` | `0x6240` | int at `+0x68` (attribute count / column count) |
| `+0x30` | `0x7780` | attribute lookup by (type,name), falls back to slot `0x40` |
| `+0x38` | `0x7760` | child by index (UNVERIFIED exact args) |
| `+0x40` | `0x76E0` | **attribute value by name**, case-insensitive `_wcsicmp` over names at `+0x58`, values at `+0x60`; returns NULL if absent; `host:0x3C6E/0x3C86/0x3C99/0x3CAC` and config validator |
| `+0x48` | `0x7820` | attribute index by name (−1 if absent) |
| `+0x50` | `0x7840` | `wchar_t*` text content (UNVERIFIED: exact path) |
| `+0x58` | `0x6250` | **returns element+8** = node interface (used as "has attributes / valid" iterator by host; `host:0x3C2C`, `0x3617`, `0x3707`) |
| `+0x60` | `0x6250` | same |
| `+0x70` | `0x6150` | int at `+0x18` (low half of name pointer — unused) |

Node interface (`0x1B9658`) slots used by host: `+0x08 = 0x6140` returns the byte flag at element `+0x10`
(host `0x3C35` tests it and breaks the walk when zero). Other slots (`0x6150/0x8560/0x6170/0x61B0/0x61F0/0x7B20/0x7BC0/...`) implement type queries, attribute enumeration and the 0x50-byte binary DOM format; unused by the daemon.

### 2.5.1 Internal functions worth knowing for a reimplementation

| RVA | Purpose |
|---|---|
| `0x92F0` | `IXmlReader::Init`, see §2.2. |
| `0x9250` | reader cleanup (document release, refcounts, FileIO release). |
| `0x9320` | reader close/reset (`+0x18` slot). |
| `0x9430`, `0x9620` | memory/file readers (share `0x9EF0` → `vt[0x58]` + `vt[0x48]` + `sub_02B80`/`sub_01B80`). |
| `0x9EF0` | `if (!vt[0x58](buf,len)) return NULL; doc = vt[0x48](); doc->vt[0x28](doc,buf,len); return doc;` |
| `0x9E10`/`0x9E80` | 0x50-byte binary-header validation. |
| `0x2B80` | wraps a libxml2 `xmlDoc` in `XmlDocImpl` (copies filename via `sub_06CE0`). |
| `0x1B80` | Expat DOM builder; `XML_SetEncoding(parser, L"UTF-8")`, handlers `sub_010F0`/`sub_01310`/`sub_014E0`. |
| `0x3C50` | error-string formatter (`_vscwprintf` + `HeapReAlloc` + `vswprintf_s`), stores at cfg `+0x38`. |
| `0x3ED0` | config XML validation: root, `module`, `major-version`, option scan, required-option check. |
| `0x4260` | option walk: `name`/`value` attributes → `sub_05D30`/`sub_05DD0` lookup → `sub_05510` conversion; logs `L"option '%s' is REQUIRED"` and `L"config:%s, value:%s is maybe obsolete"`. |
| `0x43F0` | config file rewrite (`GetTempFileNameW(L".",L"cfg______",...)`, `_wfopen_s(...,L"wt")`, writes the canonical XML of §4.3). |
| `0x4AF0` | wide format → UTF-8 (CP `0xFDE9` = UTF-8) write via `fprintf`. |
| `0x4C20` | recursive directory creation for the config path. |
| `0x50E0` | DERIVED-option resolution (`L"invalid DERIVED config, field: %s"`, `L"source config value is NULL, field: %s"`). |
| `0x5510` | value conversion dispatch by type id 1..8. |
| `0x5D30`/`0x5DD0` | option-name lookup (case-insensitive) over 0x28- / 0x38-byte definition tables. |
| `0x5E70` | packs parsed config into `[0x78-byte fixed area][string area]`. |
| `0x8DB0..0x9170` | `XmlReaderFileIO`: wildcard enumeration, ReadFile, GetFileSizeEx, close, dtor. |

`XmlReaderFileIO` vtable `0x1B99C8` (default instance at `0x1E1D18`), reachable only through
`IXmlReader::vt[0x20]`:

| Slot | RVA | Meaning |
|---|---|---|
| `+0x00` | `0x8DB0` | `Init(dir, wildcard, flag)` — `FindFirstFileW`/`FindNextFileW`, builds filename array; returns 0 on success, 2 (no file), 3 (no files/invalid), 5 (bad param). |
| `+0x08` | `0x8EF0` | `Read(buf, &cap)` — `ReadFile`, result code 0/1/3/5/6. |
| `+0x10` | `0x9060` | `GetFileSize()` — `GetFileSizeEx`, low 32 bits, `−1` on failure. |
| `+0x18` | `0x90A0` | `GetCurrentFileName()` (UNVERIFIED exact signature) — used by `sub_49F70` as the `name` argument of `IXmlReader::vt[0x38]`. |
| `+0x20` | `0x8FC0` | `OpenNext()` — `CreateFileW(GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL)`. |
| `+0x28` | `0x90D0` | `Close()` — `CloseHandle`, resets index to −1. |
| `+0x30` | `0x9170` | destructor. |

## 3. Data structures

### 3.1 `IXmlReader` object — 0x18 bytes

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | `0x1B9E58` |
| `+0x08` | `IXmlFileIO*` | default `&vptr@0x1E1D18` (vtable `0x1B99C8`), replaced by `Init` arg |
| `+0x10` | u8 | backend flag: 0 → libxml2, 1 → Expat |
| `+0x11` | u8 | initialized/valid flag |
| `+0x12..0x17` | — | padding (note `+0x18` used by config reader's `+0x51`, not by reader) |

`CreateXmlReader` zero-writes the word at `+0x10` and sets `+8`/vptr explicitly.

### 3.2 `IXmlConfigReader` object — 0x58 bytes (shared heap)

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | `0x0E48F8` |
| `+0x08` | `IXmlReader*` | reader passed to `CreateXmlConfigReader` |
| `+0x10` | `Def28*`/`Def38*` | definition table (0x28-byte entries in normal mode, 0x38 in grouped mode) |
| `+0x18` | `Def38*` | alternate definition table (grouped mode) |
| `+0x20` | int | definition count (30 for the daemon) |
| `+0x28` | `wchar_t**` | parsed string/value slots, `count*8` bytes |
| `+0x30` | u8* | "seen" flags, `count` bytes |
| `+0x38` | `wchar_t*` | last error message |
| `+0x40` | `void* (*)(size_t)` | allocator callback (host: memory-manager `Alloc(size,file,line)` via `sub_32220`) |
| `+0x48` | size_t | fixed struct prefix size (host: `0x78`) |
| `+0x50` | u8 | definition-kind flag: 0 = normal (0x28-byte defs), 1 = grouped/versioned (0x38-byte defs) |
| `+0x51` | u8 | major-version check flag (set by loader's `param_5`) |

### 3.3 Config option definition — 0x28 bytes (normal mode; host table at `0x9F760`, 30 entries)

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | int64 | byte offset in the packed config struct; `-1` marks a **group/comment header** (name empty, description = group title) |
| `+0x08` | `wchar_t*` | option name (matched case-insensitively) |
| `+0x10` | int32 | flags/bits (e.g. 1, 6, 7, 8 — controls derived-string handling) |
| `+0x14` | int32 | value type id: 0 = int32, 1 = wide string, 2 = derived string, 3 = int32, 4 = byte, 5 = u64, 6/8 = wide-string with conversion, 7 = string |
| `+0x18` | `wchar_t*` | default value (may be NULL) |
| `+0x20` | `wchar_t*` | human-readable description (used in generated XML comments) |

The 30 entries: **6 group headers** (offset = −1) and **24 options**. Exact table, read from the
host's data image at `0x9F760` (stride 0x28; `type` is the int32 at `+0x14`, `flags` the int32 at `+0x10`):

| # | Offset | Type | Flags | Option / group | Description |
|---|---|---|---|---|---|
| 0 | −1 | 0 | 0 | *(group)* | path |
| 1 | 0 | 1 | 7 | `root-path` | full root path |
| 2 | 8 | 1 | 6 | `data-path` | full data path |
| 3 | 0x18 | 1 | 7 | `log-path` | full log path |
| 4 | 0x20 | 1 | 7 | `config-path` | full config path. (game-list.xml path) |
| 5 | 0x28 | 1 | 7 | `transaction-log-path` | full transaction log directory |
| 6 | −1 | 0 | 0 | *(group)* | certification |
| 7 | 0x10 | 1 | 8 | `cert-file` | certification file path |
| 8 | −1 | 0 | 0 | *(group)* | system configuration |
| 9 | 0x30 | 0 | 1 | `worker-thread` | 0 is system recommend |
| 10 | 0x34 | 0 | 1 | `max-world` | 0 means default internal session count |
| 11 | 0x38 | 0 | 1 | `dump-type` | 0: no dump, 1: minimal dump(default), 2: full dump |
| 12 | 0x3C | 0 | 1 | `timer-interval` | interval of timer(msec) |
| 13 | 0x40 | 0 | 1 | `timer-max-time` | max time of timer(sec) |
| 14 | −1 | 0 | 0 | *(group)* | network configuration |
| 15 | 0x44 | 0 | 1 | `world-listen-port` | world listen port |
| 16 | 0x48 | 0 | 1 | `infogate-listen-port` | infogate listen port |
| 17 | 0x4C | 0 | 1 | `manage-listen-port` | management listen port |
| 18 | −1 | 0 | 0 | *(group)* | ranking service configuration |
| 19 | 0x50 | 1 | 1 | `service-world-id` | service world id |
| 20 | 0x54 | 0 | 1 | `max-ranking-list-count-per-contents` | max ranking list count per contents. 10 : default |
| 21 | 0x58 | 0 | 1 | `max-ranking-count` | max ranking count |
| 22 | 0x5C | 0 | 1 | `max-search-count-one-time` | max search count one time(default 1000) |
| 23 | −1 | 0 | 0 | *(group)* | skiplistex configuration |
| 24 | 0x60 | 0 | 1 | `skip-list-ex-max-level` | skip list ex max level |
| 25 | 0x64 | 0 | 1 | `skip-list-ex-prob` | skip list ex prob |
| 26 | 0x68 | 0 | 1 | `skip-list-ex-max-node-count` | skip list ex max node count |
| 27 | 0x6C | 1 | 1 | `pc-list-hash-count` | pc list hash count 10(default) |
| 28 | 0x70 | 1 | 1 | `ranking-list-update-period` | ranking list update period 600000msec(default) |
| 29 | 0x74 | 0 | 1 | `accumulate-season-interim-score-period` | accumulate season interim score period 600(sec) |

Compiled-in defaults exist at `+0x18` for the numeric entries (e.g. `timer-interval`, `max-world`);
`UNVERIFIED: exact numeric values of those defaults (the pointers alias a packed numeric table, not
NUL-terminated strings)`. The daemon's live file supplies all 24 options explicitly, so defaults are
not exercised on this installation.

### 3.4 Packed config buffer returned by `cfg->vt[0x28]`

`*outSize = 0x78 + Σ(stringBytes)`, allocated through the callback. Layout (all little-endian):

```
[0x0000 .. 0x0077]  fixed area; value of option N at def[N].+0x00
                    4-byte values for type 1/3; 8-byte for 2/5; 1-byte for 4;
                    pointer-sized relative offset into string area for 6/7/8
[0x0078 ..]         concatenated NUL-terminated strings:
                    UTF-16LE for types 6/7, UTF-8 for type 8 (WideCharToMultiByte(CP_UTF8))
```
`sub_05E70` writes `*(TYPE*)(dst + defOffset) = *(TYPE*)slots[i]` for numeric fields, and for string
fields stores `_Dst_00` (current string-area cursor) then copies the string. The daemon stores the returned
pointer at `g_daemon+0x728` and reads e.g. `*(wchar_t**)cfg` (root path) and `*(int*)(cfg+0x38)` (log level)
(`RankingDaemon.cpp.c:414..418`).

### 3.5 `FieldDesc` for `EncodeToConfigPacket` / `DecodeFromConfigPacket` — 0x38 bytes (7 qwords)

`+0x00` = destination offset in output struct; `+0x08` = UNVERIFIED; `+0x10` = type id (int32 at `+0x10`,
read as `param_4[2]`); `+0x18..0x38` = extra/schema data. Type switch identical to §3.4:
`1/3 → 4 bytes`, `2/5 → 8 bytes`, `4 → 1 byte`, `6/7/8 → 32-bit relative offset into string blob`.

### 3.6 `XmlElementImpl` object — 0x78 bytes

| Off | Meaning |
|---|---|
| `+0x00` | element vptr `0x1B95E8` |
| `+0x08` | node-interface vptr `0x1B9658` |
| `+0x10` | byte: valid/attributes-present flag (set by parser; host tests via `vt[0x58]()->vt[8]`) |
| `+0x18` | `wchar_t*` element name |
| `+0x20` | int node type (1 = element; other values = text/comment/CDATA) |
| `+0x28..0x50` | child/sibling links, name buffers |
| `+0x30` | int line number (host's `line:%d`) |
| `+0x48` | owner `XmlDocImpl*` |
| `+0x58` | `wchar_t**` attribute names array |
| `+0x60` | `wchar_t**` attribute values array |
| `+0x68` | int attribute count |
| `+0x70` | next-sibling / parent links (UNVERIFIED exact split) |

## 4. Externally visible behaviour

### 4.1 Version checks

* `GetInterfaceVersion() == L"13"` (case-insensitive). Required by `sub_03A10` (`host:0x3B4A`), the
  infogate loader (`InfoGateChannel.cpp.c`, same code), and `sub_031E50` (`host:0x31F5..0x3200`).
  Mismatch logs (verbatim):
  * `host:0x3B6B` `GameChannel.cpp`, line `0xB1`: `L"[gamemgr], setup game list fail, xml version mismatch, current-version:%s, load-version:%s"`
  * `host:0x321E6` `Channel.cpp`: `L"[config], xml reader check version failed, file: %s, required: %s, loaded: %s, platform binary:%d"`
* `Channel.cpp.c:272..285` (`sub_031E50`, `host:0x321E6`): the same version-mismatch path uses
  `L"[config], xml reader check version failed, file: %s, required: %s, loaded: %s, platform binary:%d"`
  with `L"0.0.210.359"` as the required-version literal and `L"XmlReader_sv64.dll"` as the file;
  `Sleep(5000)` follows every config-path failure.
* `host:0x30?` `DataManager.cpp`, line `0x106`: `L"failed to load xml reader library., module:%s"`; line `0x10F`: `L"failed to initialize xml reader., module:%s"`; both with `L"XmlReader_sv64.dll"`.

### 4.2 Game / infogate list XML (host `sub_03A10` / InfoGate equivalent)

Live `D:\service\RankingDaemon\config\game-list.config.xml` (read-only):

```xml
<?xml version='1.0' encoding='UTF-8'?>
<game-list>
    <!-- <game service-type='[1:game or 2:arena]' id='[cluster-id or arena-id + 10000]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->
    <game service-type='1' id='7801' ip-address='127.0.0.1' internal-port='20100'/>
    <game service-type='2' id='17801' ip-address='127.0.0.1' internal-port='21900'/>
    <game service-type='2' id='17802' ip-address='127.0.0.1' internal-port='22900'/>
</game-list>
```

Host walk (from `GameChannel.cpp.c:339..464`, assembly `host:0x3BCF..0x3EB7`):

```
doc = xml->vt[0x30](xml, path)               // host:0x3BCF
if (!doc) -> log "[gamemgr], setup game list fail, read xml file fail" (line 0xBE)
root = doc->vt[0x10](doc)                    // host:0x3C05
node = root ? root->vt[8](root) : 0          // host:0x3C17  (first element child)
while (node) {
    it = node->vt[0x58](node)                // host:0x3C2C  (node interface at +8)
    if (!it->vt[8](it)) break                // host:0x3C35  (valid flag)
    name = node->vt[0x18](node)              // host:0x3C46
    if (_wcsicmp(name, L"game") == 0) {
        a = node->vt[0x40](node, L"service-type")   // host:0x3C6E
        b = node->vt[0x40](node, <id literal>)      // host:0x3C86 (live XML: "id")
        c = node->vt[0x40](node, L"ip-address")     // host:0x3C99
        d = node->vt[0x40](node, L"internal-port")  // host:0x3CAC
        if all four non-empty -> store {_wtoi(a),_wtoi(b),InetAddr(c),_wtoi(d)}
        else log line 0xDB "[gamemgr], setup game list exception, invalid attribute value, line:%d"
             with node->vt[0x20](node) (host:0x3E4C)
    } else {
        line = node->vt[0x20](node)          // host:0x3E79
        name = node->vt[0x18](node)          // host:0x3E84
        log line 0xE9 "[gamemgr], setup game list exception, unknown element '%s', line:%d"
    }
    node = node->vt[0x10](node)              // host:0x3E74/0x3EB1 (next element sibling)
}
xml->vt[0x40](xml, doc)                      // host:0x3FFA
DestroyXmlReader(xml); FreeLibrary(h)        // host:0x? 
```
Notes:
* The DOM walk **skips all non-element nodes** (whitespace indentation, the `<!-- ... -->` comment,
  text) because `vt[8]`/`vt[0x10]` loop until node type == 1. This is why the commented-out example
  `<game .../>` inside `<game-list>` is harmless.
* Attribute names are matched **case-insensitively** (`_wcsicmp` in `sub_076E0`), so `SERVICE-TYPE` works.
* Attribute values are returned as **`wchar_t*`** (UTF-16LE), regardless of the file's declared encoding.
* Empty elements `<game .../>` produce an element node with four attributes; no text node is needed.
* Predefined entities (`&quot;`, `&apos;`, `&amp;`, `&gt;`, `&lt;`) are decoded by libxml2/Expat before
  the attribute getter sees them. CDATA, if present, becomes a text node and is ignored by this walk.
  Namespaces are not used by the host (attributes are matched by local name as stored by the parser;
  `UNVERIFIED: whether a prefixed attribute would match`).
* `infogate-list.config.xml` uses the identical walk with element `infogate` and attributes
  `wid`, `ip-address`, `internal-port` (literal `0x7ff6bfa0d1d8` = `L"wid"`).

### 4.3 Daemon config XML (host `sub_031E50` → config reader)

Live `D:\service\RankingDaemon\bin\rankingd.config.xml` (read-only) begins:

```xml
<?xml version='1.0' encoding='utf-8'?>
<config module='rankingd'>
	<!-- ==== path ==== -->
	<!-- [REQ] full root path -->
	<option name='root-path' value='D:\Service\RankingDaemon\'/>
	...
</config>
```

Accepted format (from `sub_03ED0`, `sub_04260`, and the canonical writer `sub_043F0`):

```
<?xml version='1.0' encoding='utf-8'?>          (writer emits '\n' after each line)
<config module='<module>' [major-version='<int>' minor-version='<int>']>
   <!-- ==== <group description> ==== -->       (only grouped/versioned mode)
   <!-- [<REQ>|<OPT>] <description> -->
   <option name='<name>' value='<value>'/>
</config>
```

* Root element must be `<config>`; its `module` attribute is compared case-insensitively with the
  caller's module string (`L"rankingd"` from `RankingDaemon::initLog`, host `0x15BC0`). Mismatch →
  error `L"invalid module name(%s), expected(%s)"`, return code 3.
* In **grouped/versioned mode** (`cfg+0x50 == 1` **and** `cfg+0x51 == 1`) the root must also carry
  `major-version`; it is parsed with `_wtoi` and compared with the caller's expected major. Mismatch →
  `L"incompatible major version(%d), expected(%d)"`, return 3; absent →
  `L"major version is not specified"`, return 3. The live config uses normal mode (slot `8`, `+0x50=0`),
  so **no version attribute is required or checked**.
* Children named `option` are scanned; `name` and `value` attributes (case-insensitive) are read.
  Unknown names log `L"config:%s, value:%s is maybe obsolete"` and are ignored. Options with type 9
  in grouped mode are group headers and are skipped in the value pass.
  A required option (`type` flag 1 in the 0x28-byte def table) that is absent →
  `L"option '%s' is REQUIRED"`, return code 2. Success → return code 1.
* The daemon enumerates the 30 definitions at `0x9F760` and prints the loaded values with
  `DaemonConfig::PrintConfig` (`sub_32240`): group headers as `L"[%s], ==== %s ===="` (line `0x84`),
  ints as `L"[%s], %s : %d"` (`0x8D`), u64 `L"... : %I64d"` (`0x8E`), double `L"... : %f"` (`0x8F`),
  strings `L"... : %s"` (`0x90`), IP `L"... : %s"` (`0x94`), path `L"... : %s"` (`0xA4`).
* Failure log (verbatim, `Channel.cpp`, host `0x321B1`): `L"[config], cannot load config, file: %s, error: %s"`.
  The first `%s` is the full path, the second is `cfg->vt[0x30](cfg)` (last-error buffer). Several earlier
  config-path errors: `L"[config], cannot load xml reader library, file: %s"`,
  `L"[config], xml reader library initialize failed."`,
  `L"[config], cannot create xml config, file: %s"`,
  `L"[config], xml config library initialize failed, file: %s, error: %s"`.
  All are followed by `Sleep(5000)`.

### 4.4 Config packet format (`EncodeToConfigPacket` / `DecodeFromConfigPacket`)

Both exports are **unused by the daemon** (only `GetProcAddress` at `host:0x32075`/`0x3207B`, results
dropped). Their observable format, derived from `sub_0A0C0`/`sub_0A300` and `sub_05E70`:

```
Encode(size_t* outSize, void* base, int n, FieldDesc fields[n], size_t fixedSize,
       int offsets[n], alloc):
    *outSize = fixedSize + sum(string bytes of all type 6/7/8 fields)
    dst = alloc(*outSize); memset(dst,0,*outSize)
    copy the contiguous string area to dst+fixedSize
    for i in 0..n-1:
        switch fields[i].type:
          1,3: *(u32*)(dst+offsets[i]) = *(u32*)(base+fields[i].offset)
          2,5: *(u64*)(dst+offsets[i]) = *(u64*)(base+fields[i].offset)
          4:   *(u8*)(dst+offsets[i])  = *(u8*)(base+fields[i].offset)
          6,7,8: *(s32*)(dst+offsets[i]) = (int)((char*)base+fields[i].offset - (char*)base)
                                            // 32-bit offset from base
    return dst
```
`Decode` is the exact inverse: `outSize = (strEnd - strBase) + structSize`, copies that many bytes from
`pkt+strBase` to `dst+structSize`, then for each field writes the value from `pkt+offsets[i]` to
`dst+fields[i].offset` (strings: `(u64)(uint)(pkt+offset) + dst` — pointer into the new buffer).
`UNVERIFIED: which caller supplies `strEnd`/`strBase` for Decode (no in-tree call sites).`

### 4.5 XML feature summary (observable behaviour)

| Feature | Behaviour |
|---|---|
| XML declaration | `<?xml version='1.0' encoding='utf-8'?>` / `'UTF-8'` both accepted (libxml2 backend); Expat backend forces UTF-8 via `XML_SetEncoding`. |
| BOM / UTF-16 | libxml2 auto-detects UTF-8 BOM and UTF-16 BOMs. `UNVERIFIED: direct test with a UTF-16 live file (none present); inherited from libxml2 2.7.3.` |
| Single quotes | Accepted by both parsers; all live files use single quotes. |
| Whitespace / indentation | Produced as text nodes; skipped by the host's element-only walk. |
| Comments | `<!-- ... -->` are comment nodes (type != 1), skipped by element walk. Config reader uses them only in generated XML. |
| Predefined entities | Decoded by parser before attribute getters; `&quot;`, `&apos;`, `&amp;`, `&gt;`, `&lt;` return the literal character. |
| Numeric entities | libxml2 expands `&#NN;` / `&#xNN;`; Expat does likewise for predefined + numeric. |
| CDATA | Becomes a text node; ignored by the host. `UNVERIFIED: whether `vt[0x50]` (text content) is ever called by the daemon — no call sites found.` |
| Namespaces | Linked parsers support them; host never queries namespace-aware APIs, so all attribute lookups are by raw name. `UNVERIFIED: prefixed attributes.` |
| Element/attribute name case | Element names compared case-insensitively (`_wcsicmp(name,L"game")`); attribute names case-insensitive (`sub_076E0`); **values** case-sensitive except booleans parsed by datareader. |
| Line numbers | int returned by element `vt[0x20]`, used in the two `[gamemgr]` error logs; 1-based parser line. |
| Malformed XML | `ReadFile` returns NULL; error sink messages: `L"start parsing xml., file: %s"`, `L"unable to open xml file."`, `L"failed to read xml., file :%s"`, `L"element parsing error, file: %s, line: %d"`, `L"start element error, file: %s, line: %d"`, `L"could not end sax handler., file: %s"`, `L"could not start sax handler."`, `L"end parsing xml., file: %s"`, `L"xml read by libxml failed. file: %s"`, `L"xml read by expat failed. file: %s"`, `L"error occurs in libxml2 (line %d) : %s"`, `L"error occurs in libxml2 : %s"`. Config reader then emits the host-level `[config], cannot load config, ...` line with `cfg->vt[0x30]()`. |
| Wildcard enumeration | `IXmlReader::vt[0x20]` → `XmlReaderFileIO` with `FindFirstFileW`/`FindNextFileW`/`FindClose` (imports in dllsurvey), used only by the datareader for `RankingRewardGroupData*.xml`. |

### 4.6 Observable results for the four live XML inputs

1. **`rankingd.config.xml`** — module `rankingd` matches, no major-version required; all 24 options are read,
   the 7 group comments ignored; packed buffer (prefix 0x78 + strings) stored at `g_daemon+0x728`;
   `sub_031E50` returns that pointer (non-NULL). All path values contain backslashes and are returned as
   UTF-16 strings without entity escaping; `root-path` = `D:\Service\RankingDaemon\`.
2. **`game-list.config.xml`** — 3 `<game>` records parsed into 12-byte entries:
   `(1,7801,inet_addr("127.0.0.1"),20100)`, `(2,17801,...,21900)`, `(2,17802,...,22900)`;
   the commented example is skipped; success log
   `L"[gamemgr], setup game list with xml complete, xml:%s"` (line `0xFD`, level 3).
3. **`infogate-list.config.xml`** — one record `(wid=10080, ip=127.0.0.1, port=22100)`; comment skipped.
4. **`RankingRewardGroupData.xml`** — read through the *datareader*, which calls `IXmlReader::vt[0x20]`
   (wildcard `RankingRewardGroupData*.xml`) and `vt[0x38]` (read each matched file into memory).
   DOM nodes are walked by the statically linked datareader; `IXmlReader::vt[0x40]` destroys each DOM.
   See `REPORT_datareader.md` §4.1 for the resulting records.

## 5. Algorithms

### `GetInterfaceVersion`
```
return L"13";
```

### `CreateXmlReader`
```
sub_08570(0)                       // global lib init: shared HeapCreate, parsers
r = operator_new(0x18)
if (!r) return NULL
r->vt   = &vtable_1B9E58
r->io   = &default_io_vptr_1E1D18
r->flag = 0                        // word at +0x10
return r
```

### `IXmlReader::Init` (`0x92F0`) — host `host:0x312F` (datareader), `host:0x3B9A` (game list)
```
this->flag = arg4
this->io   = arg2 ? arg2 : &default_io_vptr_1E1D18
this->valid = 1
if (arg4 == 0) sub_02930(arg3)      // libxml2 init
else           sub_01A80(arg3)      // Expat init
```

### `IXmlReader::ReadFile` (`0x9620`) — host `host:0x3BCF`
```
if (!path || wcslen(path)==0): error("invalid filename."); return NULL
if (!vt[0x50](this, header)): error("xml library not valid. %d, file: %s", flag,path); return NULL
if (vt[0x58](this, header, ...)):                 // binary DOM header present
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0)
    if h valid and GetFileSizeEx ok and size>0:
        buf = operator_new(size.low)
        ReadFile(h, buf, size.low, &read, 0); CloseHandle(h)
        return vt[0x38](this, buf, read, path)    // decode binary DOM
    return NULL
if (flag == 0):                                   // libxml2
    WideCharToMultiByte(CP_ACP,0,path,-1,ansi,260,0,0)
    xmlInitParser(); doc = xmlReadFile(ansi,0,0)
    if doc: return wrap_in_XmlDocImpl(doc, path)  // sub_02B80
else:                                             // Expat
    doc = sub_01E20(path)
    if doc && doc->vt[0](doc): return doc
error("xml read by libxml failed. file: %s" / "xml read by expat failed. file: %s", path)
return NULL
```

### `IXmlReader::ReadMemory` (`0x9430`) — used by config reader and datareader
```
if (!buf || !len): error("buffer is null or size zero, file:%s", name); return NULL
if (vt[0x58](this,buf,len)): return sub_09EF0(this,buf,len)   // binary DOM path
if (flag == 0):
    doc = xmlReadMemory(buf,len,0,0,0)                       // global 0x1E32E0
    if doc: return wrap_in_XmlDocImpl(doc,name)              // sub_02B80
else:
    doc = sub_01B80(buf,len,name)                            // Expat DOM builder
    if doc && doc->vt[0](doc): return doc
error("xml read by libxml failed. file: %s" / "xml read by expat failed. file: %s", name)
return NULL
```

### `IXmlConfigReader::LoadConfig` (`0x3920` → `0x3970` → `0x3CD0` → `0x3ED0` → `0x5E70`)
```
LoadConfig(cfg, filename, module, flags):
    size_t outSize
    return Load(cfg, &outSize, filename, module, 0, -1, -1, 0, flags)

Load(...):
    cfg->versionCheckFlag = arg5
    ensure_parent_directories(filename)                     // sub_04C20
    rc = read_file_via_FileIO(cfg->xml, filename, &buf, &len) // sub_03CD0
    if rc != 1: set error; return NULL
    if major-version mode and file missing required values:
        optionally rewrite file with canonical XML (sub_043F0) then retry
    if (!validate_and_parse(cfg, buf, len, filename, module, expectedMajor)):
        return NULL
    return pack_config(cfg, &outSize)

validate_and_parse (0x3ED0):
    doc = xml->vt[0x38](xml, buf, len, filename)
    if !doc: error("Cannot read '%s'"); return 3
    if !doc->vt[0](doc) or !doc->vt[0x10](doc):
        xml->vt[0x40](xml,doc); error("Invalid XML file"); return 3
    root = doc->vt[0x10](doc)
    mod = root->vt[0x40](root, L"module")
    if !mod or _wcsicmp(mod,module) != 0:
        error("invalid module name(%s), expected(%s)", mod, module); cleanup; return 3
    if (cfg->defKind == 1 && cfg->versionCheckFlag == 1):
        v = root->vt[0x40](root, L"major-version")
        if v:
            if _wtoi(v) != expectedMajor:
                error("incompatible major version(%d), expected(%d)", _wtoi(v), expectedMajor)
                cleanup; return 3
        else:
            error("major version is not specified"); cleanup; return 3
    first = root->vt[8](root)                                // sub_04260 walks element children
    walk_options(cfg, first, -1)                             // sets seen flags + typed values
    if any required option unseen:
        error("option '%s' is REQUIRED"); cleanup; return 2
    xml->vt[0x40](xml,doc)
    return 1

walk_options(cfg, node, parentIndex):
    while node:
        name = node->vt[0x40](node, L"name")
        value = node->vt[0x40](node, L"value")
        idx = (defKind==0) ? find_name_28(defs,name) : find_name_38(defs,parentIndex,name)
        if idx < 0:
            if name: warn("config:%s, value:%s is maybe obsolete", name, value)
        else:
            defs[idx].seen = 1
            if value: convert_by_type(cfg, idx, value)       // sub_05510
            if group mode and node->vt[0](node) > 0:
                walk_options(cfg, node->vt[8](node), idx)
        node = node->vt[0x10](node)
```

### `EncodeToConfigPacket` / `DecodeFromConfigPacket`
See §4.4 for exact pseudocode.

### `IXmlConfigReader::SetDefinitions` (`0x3620`) — host `host:0x320E1`
```
if cfg->count > 0 || cfg->values || cfg->seen || cfg->error:  error("Already read completed"); return false
if count < 1 || defs==0 || alloc==0 || structSize==0:
    error("Invalid parameter, def: %p, cnt: %d, create: %p, struct size: %d", ...); return false
cfg->count = count; cfg->defs = defs; cfg->defKind = 0
cfg->alloc = alloc; cfg->structSize = structSize
cfg->values = HeapAlloc(shared, count*8); memset(...,0)
cfg->seen   = HeapAlloc(shared, count);   memset(...,0)
for i in 0..count-1:
    if defs[i].type == 0: cfg->seen[i] = 1
    else if defs[i].fieldType != 2: apply_default(cfg, i)     // sub_04D90
return true
```
`sub_037A0` (slot 0) is identical except the stride is 0x38 and `defKind = 1`.

### `read_file_via_FileIO` (`0x3CD0`)
```
io = xml->vt[0x20](xml)
_wsplitpath_s(path, drive, dir, name, ext)
if io->vt[0](io, drive+dir, L"*.*", 0) != 0 or io->vt[0x10](io) == 0: return 3
len = io->vt[0x10](io)
buf = HeapAlloc(shared, len)
if io->vt[8](io, buf, &len) != 0: free; return 3
io->vt[0x28](io)
rc = validate_and_parse(cfg, buf, len, path, module, major)
free(buf); return rc
```

### `pack_config` (`0x5E70`) — the exact output buffer construction
```
stringBytes = 0
for i in 0..count-1:
    t = defs[i].fieldType
    if t == 6 or t == 7: stringBytes += (wcslen(values[i])+1)*2
    else if t == 8 and values[i]: stringBytes += WideCharToMultiByte(CP_UTF8, values[i], -1, NULL, 0, ...)
*outSize = cfg->structSize + stringBytes
dst   = cfg->alloc(*outSize)
memset(dst, 0, *outSize)
cursor = dst + cfg->structSize
for i in 0..count-1:
    off = defs[i].offset; t = defs[i].fieldType
    switch t:
      1,3: *(u32*)(dst+off) = *(u32*)values[i]
      2,5: *(u64*)(dst+off) = *(u64*)values[i]
      4:   *(u8*)(dst+off)  = *(u8*)values[i]
      6,7: *(wchar_t**)(dst+off) = cursor; copy wide string incl. NUL; cursor += ...
      8:   *(char**)(dst+off) = cursor; WideCharToMultiByte(CP_UTF8,...); cursor += bytes
return dst
```

### `convert_by_type` (`0x5510`)
```
if value == NULL: return 0
switch defs[idx].fieldType:
   case 1: wide-string copy (sub_05610)
   case 2: derived-string resolution (sub_056F0)
   case 3: u32 parse (sub_057D0)
   case 4: byte parse (sub_058E0)
   case 5: string copy (sub_059D0)
   case 6,8: converted string (sub_05B20)
   case 7: converted string + bool result (sub_05C00)
```
Option names are looked up with `_wcsicmp` (`sub_05D30` for 0x28-byte defs, `sub_05DD0` for grouped
defs starting at a given parent index).

### Host `sub_031E50` (config load), resolved
```
build path: rankingd.config.xml (relative or "<daemon config dir>\\rankingd.config.xml")
h = LoadLibraryW(L"XmlReader_sv64.dll")
if !h: log0("[config], cannot load xml reader library, file: %s"); Sleep(5000); return 0
if _wcsicmp(GetInterfaceVersion(), L"13") != 0:
    log0("[config], xml reader check version failed, ..."); Sleep(5000); return 0
xml = CreateXmlReader(); if !xml: log0("cannot load xml reader library"); return 0
if !xml->vt[0](xml,0,0,0): log0("[config], xml reader library initialize failed."); return 0
cfg = CreateXmlConfigReader(xml); if !cfg: log0("cannot create xml config"); return 0
if !cfg->vt[8](cfg, defs@0x9F760, 30, AllocCb@sub_32220, 0x78):
    log0("[config], xml config library initialize failed, file: %s, error: %s", path, cfg->vt[0x30](cfg))
    goto cleanup
result = cfg->vt[0x28](cfg, path, moduleName, 0)
if !result: log0("[config], cannot load config, file: %s, error: %s", path, cfg->vt[0x30](cfg))
cleanup: DestroyXmlConfigReader(cfg); DestroyXmlReader(xml); FreeLibrary(h); return result
```

## 6. Constants, enums, result codes, strings

| Item | Value |
|---|---|
| Required interface version | `L"13"` (DLL RVA `0x1B9EB8`) |
| DLL file name | `L"XmlReader_sv64.dll"` |
| Reader object size / vptr | `0x18` / `0x1B9E58` (12 slots) |
| Config reader size / vptr | `0x58` / `0x0E48F8` (8 slots) |
| XmlDocImpl size / vptr | `0x20` / `0x1B9738` |
| XmlElementImpl size / vptrs | `0x78` / `0x1B95E8` + `0x1B9658` |
| Default FileIO vptr | `0x1E1D18` (object vtable `0x1B99C8`) |
| Shared heap handle / flags | globals `0x1E3360` / `0x1E2370`; `HeapCreate(0,0,0)` in `sub_08570` |
| Backend flag | `0` → libxml2 (default), `1` → Expat |
| Binary DOM header magic | qword `0x424C534F42584D4C` = ASCII `LMXBOSLB`; version byte `3`; size dword at `+0x0C` |
| Node type | `1` = element (the only type the host iterates) |
| Config def count / prefix | `30` / `0x78` bytes |
| Config validation result codes | `1` = OK, `2` = required option missing, `3` = any other failure (NULL returned to host) |
| Config file names | `rankingd.config.xml`, `game-list.config.xml`, `infogate-list.config.xml` |
| Config root/module | `<config module='rankingd'>` |
| Config group example | `<!-- ==== path ==== -->` (from generated XML format `L"<!-- ==== %s ==== -->\n"`) |
| Writer strings | `L"<?xml version='1.0' encoding='utf-8'?>\n"`, `L"<config module='%s' major-version='%d' minor-version='%d'>\n"`, `L"<config module='%s'>\n"`, `L"<group name='%s'>\n"`, `L"<option name='%s' value='%d'/>\n"`, `L"<option name='%s' value='%I64d'/>\n"`, `L"<option name='%s' value='%f'/>\n"`, `L"<option name='%s' value='%s'/>\n"`, `L"</group>\n"`, `L"</config>\n"`, `L"%Y%m%d%H%M%S"`, `L"%s-%s.bak"`, `L"<!-- [%s] %s -->"` |
| Error strings (config reader) | `L"Cannot read '%s'"`, `L"Invalid XML file"`, `L"invalid module name(%s), expected(%s)"`, `L"major version is not specified"`, `L"incompatible major version(%d), expected(%d)"`, `L"option '%s' is REQUIRED"`, `L"config:%s, value:%s is maybe obsolete"`, `L"invalid DERIVED config, field: %s"`, `L"source config value is NULL, field: %s"`, `L"Already read completed"`, `L"Invalid parameter, filename: %s, configname: %s"`, `L"Invalid parameter, def: %p, cnt: %d, create: %p, struct size: %d"`, `L"<NULL>"` |
| Error strings (XML reader) | `L"buffer is null or size zero, file:%s"`, `L"xml library not valid. %d, file: %s"`, `L"xml read by expat failed. file: %s"`, `L"xml read by libxml failed. file: %s"`, `L"invalid filename."`, `L"failed to read xml., file: %s"`, `L"start parsing xml., file: %s"`, `L"unable to open xml file."`, `L"failed to read xml., file :%s"`, `L"element parsing error, file: %s, line: %d"`, `L"start element error, file: %s, line: %d"`, `L"could not end sax handler., file: %s"`, `L"could not start sax handler."`, `L"end parsing xml., file: %s"`, `L"invalid xml reader,. could not load libxml library."`, `L"file name is not valid"`, `L"couldn't allocate memory for parser"`, `L"read from memory: buffer is empty"`, `L"read from file, couldn't open file:%s"`, `L"read from memory, parse error at line %d, col:%d, error:%s"`, `L"read from file, parse error at line %d, col:%d, error:%s"`, `L"error occurs in libxml2 (line %d) : %s"`, `L"error occurs in libxml2 : %s"` |
| Expat DOM builder logs | `L"LibExpat, dom build start node, %s el, line:%d, col:%d, ..."`, `L"LibExpat, dom build end node, %s el, line:%d, col:%d, ..."` (6 variants at `0xE3890..0xE3CA0`) |
| Result convention | boolean/pointer methods: 1-byte bool in AL, pointer on RAX; `GetError` returns NULL or `wchar_t*`; config validation returns 1/2/3 but callers only test non-NULL buffer |

## 7. Interfaces used from / provided to other subsystems

**Provided to the daemon:**
* Seven exports of §2.1. Host binds them with `GetProcAddress` in `sub_030B0` (datareader path:
  `GetInterfaceVersion` ignored, `CreateXmlReader`, `DestroyXmlReader`), `sub_03A10` (game list), the
  InfoGate equivalent, and `sub_031E50` (all seven named, two packet exports unused).
* `IXmlReader` (12 slots), `IXmlConfigReader` (8 slots), `XmlDocImpl` (returned by `vt[0x30]/[0x38]`),
  `XmlElementImpl` (reached through `XmlDocImpl::vt[0x10]`/`vt[8]`/`vt[0x10]`), `XmlReaderFileIO`
  (returned by `vt[0x20]`).

**Used from the daemon:**
* `IXmlConfigReader` slot `8` receives the allocator callback `sub_32220`, which calls
  `g_memoryManager->vt[0x18](mm, size, L"source\\DaemonConfig.cpp", 0x6E)` to allocate the packed buffer.
* All library diagnostics are written through an error-sink interface installed with
  `IXmlReader::vt[8]`; the host never installs one, so the DLL's default sink is used and messages are
  retrievable only via `IXmlConfigReader::vt[0x30]` on the config path. `UNVERIFIED: whether the default
  sink prints to the console/stderr or is silently discarded`.

**Important correction to `REPORT_datareader.md` §3.7:** the numerous `vt[0x18]/[0x20]/[0x28]/[0x30]/[0x38]/
[0x48]/[0x58]/[0x88]/[0x98]` calls inside `ElReaderImpl.cpp.c` are on **datareader-internal interfaces**
(`IElReader`, `IColumn`, `ITable`) that are statically linked into the exe, **not** on the DLL's
`IXmlReader`. The only DLL slots used on the datareader path are `0` (init), `0x20` (get FileIO),
`0x38` (read memory) and indirectly `0x40` (destroy doc) — see `DataReaderImpl.cpp.c:126,475,503..505`
and `sub_03ED0`. Do not implement extra DLL slots at those offsets on the assumption that ElReader calls them.

### 7.1 Complete list of resolved indirect calls on the XmlReader/config objects

Every indirect call in the three host files that targets one of **these DLL objects** (all other
`(**(code **)(*obj + 0xNN))(...)` sites in `ElReaderImpl.cpp.c` target exe-internal datareader
interfaces — see the correction above):

| Host RVA | Object | Slot / export | Resolved arguments (rcx, rdx, r8, r9, stack) |
|---|---|---|---|
| `0x30F0` | — | export `GetInterfaceVersion` (result discarded) | none |
| `0x311C` | — | export `CreateXmlReader` | none → `IXmlReader*` in RAX |
| `0x312F` | xml | slot `0x00` | `rcx=xml, rdx=0, r8=0, r9=0` |
| `0x3B9A` | xml | slot `0x00` | `rcx=xml, rdx=0, r8=0, r9=0` (game list) |
| `0x31D8` | manager (exe) | slot `0x30` `LoadXml` | `rcx=IDataReader, rdx=xml, r8=elReader, r9=tables, stack: count, aliasMap, 1, 0` |
| `0x3204` | manager (exe) | slot `0x40` `Finalize` | same shape, one fewer stack arg |
| `0x3BCF` | xml | slot `0x30` | `rcx=xml, rdx=pathBuffer` → `XmlDocImpl*` |
| `0x3FFA` | xml | slot `0x40` | `rcx=xml, rdx=doc` |
| `0x3C05` | doc | slot `0x10` | `rcx=doc` → root `XmlElementImpl*` |
| `0x3C17` | element | slot `0x08` | `rcx=element` → first child element |
| `0x3C2C` | element | slot `0x58` | `rcx=element` → node interface (`element+8`) |
| `0x3C35` | node iface | slot `0x08` | `rcx=nodeIface` → byte valid flag |
| `0x3C46` | element | slot `0x18` | `rcx=element` → `wchar_t* name` |
| `0x3C6E` | element | slot `0x40` | `rcx=element, rdx=L"service-type"` |
| `0x3C86` | element | slot `0x40` | `rcx=element, rdx=L"id"` |
| `0x3C99` | element | slot `0x40` | `rcx=element, rdx=L"ip-address"` |
| `0x3CAC` | element | slot `0x40` | `rcx=element, rdx=L"internal-port"` |
| `0x3E4C` / `0x3E79` | element | slot `0x20` | `rcx=element` → int line number |
| `0x3E84` | element | slot `0x18` | `rcx=element` → `wchar_t* name` (unknown-element log) |
| `0x3E74` / `0x3EB1` | element | slot `0x10` | `rcx=element` → next sibling element |
| `0x32066` | — | export `CreateXmlConfigReader` | `rcx=xml` → `IXmlConfigReader*` |
| `0x320E1` | cfg | slot `0x08` | `rcx=cfg, rdx=defs@0x9F760, r8d=30, r9=allocCb, [rsp+0x20]=0x78` |
| `0x32188` | cfg | slot `0x28` | `rcx=cfg, rdx=pathBuffer, r8=moduleName, r9d=0` → packed buffer |
| `0x320FB` / `0x321A2` | cfg | slot `0x30` | `rcx=cfg` → `wchar_t* lastError` |
| `0x32125` / `0x321C9` | — | export `DestroyXmlConfigReader` | `rcx=cfg` |
| `0x32128` / `0x321CF` | — | export `DestroyXmlReader` | `rcx=xml` |

`InfoGateChannel::sub_07220` repeats the `0x3BCF..0x3EB1` pattern with `infogate`/`wid` literals;
its individual RVAs were not re-resolved (`UNVERIFIED: exact host RVAs of the InfoGate indirect calls`).

## 8. Open questions / UNVERIFIED

1. `UNVERIFIED: exact purpose of IXmlReader slots 0x08/0x10 (error sink), 0x28 (SAX builder) and 0x48/0x50/0x58 (doc allocation/header check) as used by external callers` — no call sites in the daemon; behaviour described from the DLL implementation only.
2. `UNVERIFIED: whether the default error sink writes to stderr / debug output` — the DLL allocates and formats messages via `sub_03C50` but no host-side sink is installed for the config path.
3. `UNVERIFIED: exact XML node type numbering for text/comment/CDATA` — only `type == 1` (element) is observed at the host call sites; libxml2/Expat-internal constants were not mapped exhaustively.
4. `UNVERIFIED: behavior for XML files with an explicit UTF-16 BOM on this build` — libxml2 2.7.3 normally auto-detects it, but no such live file exists to confirm end-to-end.
5. `UNVERIFIED: whether a namespace-prefixed attribute (e.g. x:name) matches the host's raw-name lookups` — `_wcsicmp` is applied to whatever name the DOM stored.
6. `UNVERIFIED: what callers supply as `strEnd`/`strBase` for `DecodeFromConfigPacket` (and whether field offsets are absolute or relative in every mode)` — the two packet exports have no in-tree callers.
7. `UNVERIFIED: exact semantics of the int32 "flags" at definition +0x10` — values 1/6/7/8 are observed but only the "derived string" path (`sub_050E0`) and required-option flag were reconstructed.
8. `UNVERIFIED: the 0x38-byte grouped definition layout` — derived from stride arithmetic in `sub_037A0`/`sub_3ED0`; the daemon only uses the 0x28-byte form, so exact field positions of the grouped form are not needed for compatibility with this daemon.
9. `UNVERIFIED: whether wildcard file enumeration sorts its matches` — imports FindFirstFileW/FindNextFileW; only one `RankingRewardGroupData*.xml` exists in the live installation.
10. `UNVERIFIED: whether `XmlElementImpl::vt[0x50]` (text content) is ever used by the daemon` — no call sites found; CDATA/text is therefore not observable through the used interface.
11. `UNVERIFIED: thread-safety of a single IXmlReader instance` — global refcounts/counters (`0x1E325C`, `0x1E3368`) exist but the daemon creates/destroys readers per load.

## 9. Reconstruction checklist

To be binary-compatible with the daemon, a replacement DLL must:

1. Export exactly the seven names with the RVAs/signatures of §2.1 (ordinal order is not used by the host; names are).
2. Return `L"13"` from `GetInterfaceVersion`.
3. Allocate the reader with `operator new(0x18)` (or any allocator with the same lifetime semantics), install a 12-slot vtable at the same offsets, with slots `0`, `0x20`, `0x30`, `0x38`, `0x40` implementing exactly the behaviours of §2.2; provide non-crashing stubs for the other seven slots.
4. Make `Init(0,0,0)` select libxml2-compatible parsing; a non-zero flag should select an Expat-compatible path (needed only if another binary uses it).
5. `ReadFile(path)` / `ReadMemory(buf,len,name)` must return an `XmlDocImpl*` whose `vt[0x10]` is the root element and whose elements implement `vt[8]`/`vt[0x10]` (element-only sibling walk, type==1 filter), `vt[0x18]` (name), `vt[0x20]` (1-based line), `vt[0x40]` (case-insensitive attribute lookup, NULL if absent), `vt[0x58]`→node interface `vt[8]` (valid flag). Free DOMs in `vt[0x40]`.
6. Parse single-quoted attributes, XML declarations with `utf-8`/`UTF-8`, predefined entities, comments and indentation text as standard XML; skip non-element nodes in the sibling walk.
7. `CreateXmlConfigReader(xml)` must allocate 0x58 bytes, keep the reader at `+8`, install the 8-slot vtable of §2.3, and implement slots `8`, `0x28`, `0x30`, `0x38` (plus stubs for `0`, `0x10`, `0x18`, `0x20`).
8. `cfg->vt[8](defs, 30, allocCb, 0x78)` must copy/consume the 30 definition entries of §3.3 (caller-owned), set `+0x50 = 0`, and store the allocator at `+0x40`, prefix size at `+0x48`.
9. `cfg->vt[0x28](path, L"rankingd", 0)` must read the XML, enforce the `module` check (case-insensitive), skip `major-version` in normal mode, parse `<option name= value=>` case-insensitively, log/report absent required options, and return the packed buffer of §3.4 allocated with `allocCb(totalSize)`; return NULL and set the error string (retrievable by `vt[0x30]`) on any failure.
10. `DestroyXmlConfigReader` must release internal arrays/strings via `vt[0x38]` and free the 0x58-byte object; `DestroyXmlReader` must release DOM/FileIO, free the 0x18-byte object and keep shared-heap refcounts consistent across repeated load/unload cycles (the daemon loads/unloads this DLL once per config/game-list/datareader load).
11. Implement `EncodeToConfigPacket`/`DecodeFromConfigPacket` with the §4.4 layout even though this daemon never calls them, in case the host binary is rebuilt with the calls enabled.
12. Do not rely on `L"32"` or on version strings other than `L"13"`; the `32` check belongs to the separate statically linked datareader library.
