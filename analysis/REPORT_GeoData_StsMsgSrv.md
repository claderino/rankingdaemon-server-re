# REPORT GeoData_sv64.dll + StsMsgSrv64.dll

Two NCSoft shared server DLLs from `D:\service\RankingDaemon\bin\`. Analysis only; nothing in
`D:\service\` was touched. All addresses are **RVAs** (image base `0x180000000`) unless stated
otherwise. `showfn.py --dll <name> <rva>` was used to resolve vtable slots, constants and
RIP-relative operands; pseudo-C references are `decomp/<name>/*.c`, `dll/<name>_disasm.txt`.

The functions were grouped by Ghidra under names borrowed from the RankingDaemon project
(`ThreadFreePacketPump.cpp`, `SrpWrapper.cpp`, …). Those module labels are **wrong** for these
DLLs; the PDB strings found in the binaries (`GeoDataL.pdb`, `StsMsgSrv64.pdb`) and the embedded
source paths are authoritative.

---

# PART A — GeoData_sv64.dll

## 1. Summary

* 25,600-byte x64 DLL, VS2010 (linker 10.0), timestamp 2017-06-20 05:21:49, image size
  `0xB000`, `DllCharacteristics 0x140`. Version resource: `GeoDataL` / `GeoDataL.dll`,
  file/product version `0, 0, 210, 359`, `Copyright (C) 2010`. PDB path
  `E:\DailyBuild01\PlatformBinary-GARENA-0.0.210\depot\Branch\210GRN\Program\library\GeoData\lib\GeoData_sv64.pdb`.
* It is a **terrain/region binary data loader**. It enumerates files with wildcard patterns
  (`*.terrain`, `*.cterrain`, `*.region`), reads each file into a heap object, parses a small
  fixed header, converts stored relative offsets into absolute pointers, and returns one
  aggregate object containing two relative-offset linked lists (terrain blobs and region blobs).
* All logging goes through a caller-supplied logger COM-like interface (`ILogger`) stored in the
  processor object; if no logger was installed, messages are silently dropped. Diagnostics are
  wide strings, several containing Korean text.
* `DllMain` only calls `DisableThreadLibraryCalls`; there is no global static initialisation
  beyond the CRT. The only global is `g_hHeap` at `0x6670` (private heap), and `_tls_index`,
  `s_tlsFailWaitCall`-like globals at `0x6678`.

## 2. Functions

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| `0x1C90` | `IGeoDataProcessor* __cdecl CreateGeoDataProcessor()` | Export 1. Lazy `HeapCreate(HEAP_NO_SERIALIZE,0,0)`, `HeapAlloc(heap,1,0x18)`, install vtable `0x4D20`, clear `+8`. Returns pointer in RAX. |
| `0x1CE0` | `void __cdecl DestroyGeoDataProcessor(IGeoDataProcessor* p)` | Export 2. Clear logger, reset vtable, `HeapFree(heap,1,p)`, then **always** `HeapDestroy(g_hHeap)` and zero the global. |
| `0x1C80` | `const wchar_t* __cdecl GetInterfaceVersion()` | Export 3. Returns pointer to the **wide string `L"5"`** at `0x4918` — not an integer. |
| `0x1E70` | `bool SetLogger(IGeoDataProcessor* this, ILogger* log, uint flags)` | vtable slot 0. Writes `this+8 = log`, `this+0x10 = flags`, returns true. |
| `0x1E80` | `void ClearLogger(IGeoDataProcessor* this)` | slot 1. `this+8 = 0`. |
| `0x1E90` | `const wchar_t* MakeTerrainPattern(this, const wchar_t* dir)` | slot 2. Builds `dir + optional "\\" + "*"` into per-thread buffer at TLS block `+0x220` via `swprintf_s(L"%s%s%s", …)`. `dir == NULL` → `L".\\"`. |
| `0x1F30` | `const wchar_t* MakeRegionPattern(this, const wchar_t* dir)` | slot 3. Identical, but buffer at TLS block `+0x10` (used internally as the default search path). |
| `0x1FD0` | `int Unimplemented(this, ...)` | slot 4. Logs `not implemented in SERVICE build.`, returns 0. |
| `0x20E0` | `CGeoDataAggregate* Load(this, const wchar_t* terrainDir, const wchar_t* regionDir, IFileSystem* fs)` | slot 5. flags `0x12` (plain `.terrain`) for terrain, `0x12` for region, with caller file-system accessor. |
| `0x1FF0` | `CGeoDataAggregate* Load(this, const wchar_t* terrainDir, const wchar_t* regionDir)` | slot 6. Same, `fs = NULL` (uses `FindFirstFileW`). |
| `0x22D0` | `CGeoDataAggregate* LoadCompressed(this, wchar_t*, wchar_t*, IFileSystem* fs)` | slot 7. Terrain flags `0x14` (`.cterrain`), region `0x12`, with `fs`. |
| `0x21E0` | `CGeoDataAggregate* LoadCompressed(this, wchar_t*, wchar_t*)` | slot 8. Terrain flags `0x14`, region `0x12`, no `fs`. |
| `0x23D0` | `int Unimplemented(this, ...)` | slots 9, 10, 11. Same as `0x1FD0`. |
| `0x1000` | `void LogV(ILogger* log, const wchar_t* fmt, u64 a, u64 b)` | Calls `log->vtbl[0](log, fmt, &args)` where `args = {a, b}`. Used by every diagnostic. |
| `0x1030`,`0x1500` | `void* scalar_deleting_destructor(obj, uint)` | Destructor thunks for file-wrapper (`0x48A8`) and name/path object (`0x48B0`). |
| `0x1060` | `void FileWrapper::Close()` | Unmaps view or `VirtualFree`, closes file + mapping handles, resets fields. |
| `0x10E0` | `bool ReadWholeFile(FileWrapper* w, const wchar_t* path, ...)` | `CreateFileW` + `GetFileSizeEx` + `VirtualAlloc` + `ReadFile` loop. Returns byte count. |
| `0x12C0` | `bool ReadViaAccessor(FileWrapper* w, IFile* file, ...)` | Same via `IFile::vtable` (`+0x18` name, `+0x10` size, `+0x08` read). |
| `0x1440` | `void CloseFile(FileWrapper* w)` | Used on error paths; same cleanup as `0x1060` but different slot indices. |
| `0x14B0`,`0x17A0`,`0x18F0` | `void* scalar_deleting_destructor` | Destructor thunks for terrain/region reader objects (`0x48A0`,`0x48C8`,`0x48E0`). |
| `0x14F0` | `void FileWrapper::dtor()` | Sets vtable `0x48A0`, calls `0x1060`. |
| `0x15C0` | `void SplitPath(PathObject* o, const wchar_t* path)` | `_wsplitpath_s`; stores directory (`+8`) and basename (`+0x10`) as heap strings. |
| `0x17E0` | `void* BuildTerrainView(Reader* r, void* dst)` | Copies the whole blob and relocates 5 stored offsets into absolute pointers. |
| `0x19D0` | `void* FileList::dtor(uint)` | Destructor for the `0x4D18` vtable (stack list object in load methods). |
| `0x1930` | `void* BuildRegionView(Reader* r, void* dst)` | Copies blob and relocates 2 stored offsets. |
| `0x1A70` | `CGeoDataAggregate* Combine(CGeoDataList* lists)` | `VirtualAlloc` one aligned block; concatenates terrain then region blobs; builds iterator object (`vtable 0x48F8`). |
| `0x1C20`/`0x1C50` | `void* GetTerrainBegin/GetRegionBegin(agg)` | Returns `agg+8` / `agg+0x18`. |
| `0x1C30`/`0x1C60` | `void* GetNextTerrain/GetNextRegion(agg, void* it)` | Returns `NULL` if `it == agg+0x10 / +0x20`, else `it + *(u64*)it`. |
| `0x1D40` | `int vswprintf_shim(wchar_t*, size_t, wchar_t*, ...)` | `_vswprintf_c_l` wrapper. |
| `0x1D70` | `RegionReader* NewRegionReader(const wchar_t* path, int size)` | Allocates `size+0x28`, vtable `0x48E0`, data pointer `this+0x28`, zeroes `0x30` data bytes, splits path. |
| `0x1DF0` | `void FileList::dtor2()` | Variant destructor (sets vtable `0x4D18`). |
| `0x23F0` | `void SplitPathTo(const wchar_t* path, wchar_t* dir, wchar_t* file, int cap)` | Same as `0x15C0` but writes into caller buffers. |
| `0x2540` | `int EnumTerrain(this, uint flags, wchar_t* path, CGeoDataList* out, IFileSystem* fs)` | Enumerates/filters terrain files, appends readers to `out+8/+0x10`. |
| `0x27A0` | `int EnumRegion(this, uint flags, wchar_t* path, CGeoDataList* out, char recurse, IFileSystem* fs)` | Same for region; recurses into subdirectories when `recurse != 0`. |
| `0x2A60` | `bool FileMatches(uint flags, const wchar_t* dir, const wchar_t* name)` | Extension filter + optional timestamp comparison. |
| `0x2D70` | `bool IsNewer(const wchar_t* a, const wchar_t* b)` | `CompareFileTime(a.LastWrite, b.LastWrite) > 0`. |
| `0x2E80` | `TerrainReader* LoadTerrainFile(this, path, name, IFile* fs)` | Version/size check, object allocation, 5 pointer relocations. |
| `0x3160` | `RegionReader* LoadRegionFile(this, path, name, IFile* fs)` | Same for version 21, 2 pointer relocations. |
| `0x3400`…`0x3DE0` | CRT / SEH | `__security_check_cookie`, `_CRT_INIT`, `__DllMainCRTStartup`, `entry`, `__report_gsfailure`, `atexit`, unwinding thunks `0x3E10`/`0x3E20`. |

## 3. Data structures

**`IGeoDataProcessor` (0x18 bytes)** — allocated by `CreateGeoDataProcessor`:

| Off | Type | Meaning |
|---|---|---|
| `0x00` | vptr | `&vtable@0x4D20` |
| `0x08` | `ILogger*` | Set by slot 0; all diagnostics go through it |
| `0x10` | `uint` | flags supplied to slot 0 |
| `0x14` | (4 bytes) | uninitialised by the factory (raw `HeapAlloc`) |

**Complete vtable at `0x4D20`** (12 slots, dump verified from raw qwords):

| Slot | Off | RVA | Signature / purpose |
|---|---|---|---|
| 0 | `0x00` | `0x1E70` | `bool SetLogger(ILogger*, uint)` |
| 1 | `0x08` | `0x1E80` | `void ClearLogger()` |
| 2 | `0x10` | `0x1E90` | `const wchar_t* MakeTerrainPattern(const wchar_t*)` → TLS `+0x220` |
| 3 | `0x18` | `0x1F30` | `const wchar_t* MakeRegionPattern(const wchar_t*)` → TLS `+0x10` |
| 4 | `0x20` | `0x1FD0` | not implemented in SERVICE build → 0 |
| 5 | `0x28` | `0x20E0` | `Load(.terrain, fs)` |
| 6 | `0x30` | `0x1FF0` | `Load(.terrain)` |
| 7 | `0x38` | `0x22D0` | `Load(.cterrain, fs)` |
| 8 | `0x40` | `0x21E0` | `Load(.cterrain)` |
| 9 | `0x48` | `0x23D0` | not implemented → 0 |
| 10 | `0x50` | `0x23D0` | not implemented → 0 |
| 11 | `0x58` | `0x23D0` | not implemented → 0 |

The adjacent table at **`0x4D18`** is the same array shifted by one qword, with slot 0 = destructor
`0x19D0`; it is installed on the **stack file-list object** used inside the four load methods.
This means `0x4D20` is effectively `&vtable[1]` of one C++ class — a drop-in replacement must
expose 12 callable slots at the pointer returned by the factory and must not rely on the hidden
destructor slot.

**Destructor vtable families** (single-slot tables, verified): `0x48A0 → 0x14B0`,
`0x48A8 → 0x1030`, `0x48B0 → 0x1500`, `0x48C8 → 0x17A0`, `0x48E0 → 0x18F0`,
`0x48F8 → {0x1C20, 0x1C30, 0x1C50, 0x1C60}` (the aggregate iterator vtable).
The long sequences of destructor thunks visible at `0x48A8+` are MSVC adjacent vftables, not
one large method table.

**`FileWrapper` (on stack in `0x2E80`/`0x3160`)**:

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | `0x48A0` |
| `+0x08` | `ILogger*` | logger (from processor `+8`) |
| `+0x10` | `HANDLE` | file handle (`CreateFileW`) |
| `+0x18` | `HANDLE` | mapping handle (unused in direct read path) |
| `+0x20` | `void*` | whole-file buffer (`VirtualAlloc`) |
| `+0x28` | `u64` | expected version scratch (`local_38`) |
| `+0x2A` | `byte` | `1` if buffer came from `VirtualAlloc` (→ `VirtualFree`), else `0` (→ `UnmapViewOfFile`) |

**Terrain reader object** (from `0x2E80`): `HeapAlloc(heap,1,payloadSize+0x28)`:

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | `0x48C8` |
| `+0x08` | `wchar_t*` | directory string |
| `+0x10` | `wchar_t*` | file basename string |
| `+0x18` | `u64` | 0 |
| `+0x20` | `u64` | `this+0x28` (pointer to inline blob) |
| `+0x28..` | bytes | copy of the payload |

**Region reader object** (from `0x3160`, via `0x1D70`): identical layout, vptr `0x48E0`, only
`0x30` bytes of inline blob zeroed.

**Terrain blob header** (payload, offsets relative to blob start):

| Off | Type | Meaning |
|---|---|---|
| `0x00` | `int32` | total payload byte length (validated) |
| `0x20` | `int16` | sector grid width |
| `0x22` | `int16` | sector grid height |
| `0x28` | `u64` | pointer to table A (set to `blob+0x70`) |
| `0x30` | `u64` | count of 2-byte entries in table B |
| `0x38` | `u64` | pointer to table B |
| `0x40` | `u64` | count of 4-byte entries in table C |
| `0x48` | `u64` | pointer to table C |
| `0x50` | `u64` | count of 6-byte entries in table D |
| `0x58` | `u64` | pointer to table D |
| `0x60` | `u64` | count of 2-byte entries in table E |
| `0x68` | `u64` | pointer to table E |

Table A has `width * height` elements of **12 bytes**, starting at `blob+0x70`; B follows with
`countB * 2`, C with `countC * 4`, D with `countD * 6`, E with `countE * 2`. Every pointer is
clamped to 0 if the computed end exceeds `blob + size` (bounds check).

**Region blob header**:

| Off | Type | Meaning |
|---|---|---|
| `0x00` | `int32` | total payload byte length |
| `0x0C` | `int16` | grid width |
| `0x0E` | `int16` | grid height |
| `0x18` | `u64` | pointer to table (`blob+0x30`) |
| `0x20` | `u64` | pointer to end of table (`begin + width*height*4`) |

**Aggregate object** (`0x1A70`, vtable `0x48F8`):

| Off | Meaning |
|---|---|
| `0x00` | vptr `0x48F8` |
| `0x08` | first terrain blob / `NULL` |
| `0x10` | one-past-last terrain blob |
| `0x18` | first region blob / `NULL` |
| `0x20` | one-past-last region blob |
| `0x28+` | all blobs concatenated in one `VirtualAlloc(MEM_COMMIT\|MEM_RESERVE, PAGE_READWRITE)` block, rounded up to `SYSTEM_INFO.dwAllocationGranularity` |

Each blob's first qword is its own byte size, so `next = cur + *(u64*)cur`.

## 4. Externally visible behaviour

**File names / discovery.** Slots 5–8 take two directory strings. With no `IFileSystem`, each
is turned into `dir + optional "\\" + "*"` and passed to `FindFirstFileW`/`FindNextFileW`
(`0x2540`, `0x27A0`). With an `IFileSystem` object the pattern is `L"*.%s"` (e.g. `L"*.terrain"`)
and iteration uses its vtable: `+0x00` = find-first(path, pattern, flags), `+0x20` = is-end,
`+0x28` = last-error. Region enumeration recurses into subdirectories (`dwFileAttributes & 0x10`),
building `L"%s%s\\*"` at `0x1D40`.

**Filter flags** (values used by the four load methods):

| Bit | Meaning |
|---|---|
| `0x01` | XML mode: only `.xml` files accepted |
| `0x02` | `.terrain` selected for terrain (`_SubStr = L"terrain"`) |
| `0x04` | `.cterrain` selected for terrain (`_SubStr = L"cterrain"`); `.region` also accepted |
| `0x10` | set in both `0x12`/`0x14`; exact effect UNVERIFIED |
| `0x20`,`0x40` | enable modification-time comparison between candidate files |
| `0x200` | force skip timestamp comparison |

`0x12 = .terrain`, `0x14 = .cterrain`. `0x2A60` also accepts `.region` as an alternative; if the
timestamp flags are set it calls `IsNewer()` and keeps the newer file.

**Binary file format** (all little-endian, x86/x64 host order):

```
offset 0x00 : int16  version         // 23 terrain, 21 region
offset 0x02 : int32  payloadSize     // > 0 required
offset 0x06 : payloadSize bytes      // payload[0:4] == payloadSize (int32)
```

Mismatch logs `version이 다름` with defined/file versions. The file is read with
`CreateFileW(path, GENERIC_READ=0x80000000, FILE_SHARE_READ=1, NULL, OPEN_EXISTING=3,
FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN=0x8000080, NULL)`; size via `GetFileSizeEx`;
buffer via `VirtualAlloc(NULL,size,MEM_COMMIT|MEM_RESERVE=0x3000,PAGE_READWRITE=4)`; then
`ReadFile` in chunks capped at `0xFFFFFFFF`.

**Logging strings** (verbatim, wide; passed to `ILogger::vtable[0]`, extra varargs are two u64s):

```
[geodata], already opened file, file: %s
[geodata], file open failed, file: %s, error:%d
[geodata], get file size failed, file: %s, error:%d
[geodata], memory allocation failed, file: %s, size: %I64u, error:%d
[geodata], read file failed, file: %s, size: %I64u, error:%d
[geodata], cannot open bin file; no name
[geodata], cannot open bin file; already opened file, file: %s
[geodata], cannot open bin file; invalid file size, file: %s, size: %d
[geodata], cannot open bin file; memory allocation failed, file: %s, size: %d, error:%d
[geodata], cannot open bin file; read failed, file: %s, size: %d
[geodata], TERRAIN version이 다름., define version: %d, file version: %d   (0x4780+0x47BC)
[geodata], REGION version이 다름., define version: %d, file version: %d    (0x4810+0x484A)
[geodata], not implemented in SERVICE build.
[geodata], cannot find geo data file, path: %s
[geodata], unknown file type, filename: %s
[geodata], BIN TERRAIN find failed, path: %s, file: %s, err: %d
[geodata], BIN REGION find failed, path: %s, file: %s, err: %d
[geodata], BIN TERRAIN 로딩 실패, 파일: %s, 소요시간(msec): %d   (0x4C40+0x4C80+0x4C94)
[geodata], BIN REGION 로딩 실패, 파일: %s, 소요시간(msec): %d    (0x4CB0+0x4CEE+0x4D02)
```

Other literals: `.terrain`, `.cterrain`, `.region`, `.xml`, `region`, `cterrain`, `terrain`,
`water`, `volume-water`, `volume`, `single`, `solid`, `version`, `sector`, `table`, `%s%s`,
`%s%s%s`, `%s%s\*`, `.\\`. Timing uses `GetTickCount()` (32-bit, wrap-around possible).

**Synchronisation / TLS.** Per-thread scratch buffers at TLS block offsets `+0x10` and `+0x220`
(each `0x104` wide chars); `_tls_index` at `0x6678`, accessed via
`gs:[0x58] -> TEB.ThreadLocalStoragePointer`. No locks; the private heap is created with
`HEAP_NO_SERIALIZE`. `DestroyGeoDataProcessor` destroys the heap globally.

## 5. Algorithms

```c
// Export 3
const wchar_t* GetInterfaceVersion() { return L"5"; }   // 0x4918

// Export 1
IGeoDataProcessor* CreateGeoDataProcessor() {
    if (!g_hHeap) g_hHeap = HeapCreate(HEAP_NO_SERIALIZE, 0, 0);
    p = (IGeoDataProcessor*)HeapAlloc(g_hHeap, HEAP_NO_SERIALIZE, 0x18);
    p->vtbl = &vtable_4D20;  p->logger = NULL;
    return p;               // p->flags at +0x10 NOT initialised
}

// slot 5/6/7/8
CGeoDataAggregate* Load(this, terrainDir, regionDir, fs) {
    list = { vtable=&vtable_4D18, terrainFirst=0, terrainLast=0, regionFirst=0, regionLast=0 };
    if (!EnumTerrain(this, flags, terrainDir, &list, fs)) goto fail;   // flags 0x12 or 0x14
    if (!EnumRegion (this, 0x12, regionDir, &list, /*recurse=*/1, fs)) goto fail;
    agg = Combine(&list);                 // 0x1A70: one VirtualAlloc block, 5 fields, vtable 0x48F8
    destroy(&list);                       // vtable[0] = 0x19D0
    return agg;
fail:
    destroy(&list); return NULL;
}

// 0x10E0 — read whole file
bool ReadWholeFile(w, path, ...) {
    if (w->base) { log("already opened file"); return 0; }
    w->file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (w->file == INVALID_HANDLE_VALUE) { log("file open failed"); goto cleanup; }
    if (!GetFileSizeEx(w->file, &sz))   { log("get file size failed"); goto cleanup; }
    w->base = VirtualAlloc(0, sz.QuadPart, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    if (!w->base) { log("memory allocation failed"); goto cleanup; }
    w->fromVirtualAlloc = 1;
    for (off = 0; off < sz.QuadPart; ) {
        chunk = min(sz.QuadPart - off, 0xFFFFFFFF);
        if (!ReadFile(w->file, w->base, chunk, &got, 0)) { log("read file failed"); goto cleanup; }
        off += got;
    }
    return sz.QuadPart;      // 64-bit success value
cleanup: CloseFile(w); return 0;
}

// 0x2E80 / 0x3160 — load one terrain/region file
Reader* LoadOne(this, path, name, fs) {
    start = GetTickCount();
    w = { vtbl=&0x48A0, logger=this->logger, expectedVersion=(short)_wtoi(L"23"/*or L"21"*/) };
    ok = fs ? ReadViaAccessor(&w, fs, name) : ReadWholeFile(&w, path, name);
    if (ok) {
        if (*(int16_t*)w.base != w.expectedVersion) {
            log("TERRAIN/REGION version이 다름.", w.expectedVersion, *(int16_t*)w.base);
        } else {
            int size = *(int32_t*)((char*)w.base + 2);
            if (size > 0) {
                reader = HeapAlloc(g_hHeap, 1, size + 0x28);   // region: NewReader(0x1D70)
                reader->vtbl = &0x48C8 /* 0x48E0 */;
                reader->data = (char*)reader + 0x28;
                memset(reader->data, 0, 0x70 /* region: 0x30 */);
                SplitPath(reader, path);                        // 0x15C0
                memcpy(reader->data, (char*)w.base + 6, size);
                CloseFile(&w);
                // relocate — terrain:
                base = data + 0x70;  end = data + size;
                p = base + (int16)data[0x20]*(int16)data[0x22]*12;
                data[0x28] = (p <= end) ? base : 0;
                p2 = p + data[0x30]*2;  data[0x38] = (p2<=end)?p:0;
                p3 = p2 + data[0x40]*4; data[0x48] = (p3<=end)?p2:0;
                p4 = p3 + data[0x50]*6; data[0x58] = (p4<=end)?p3:0;
                data[0x68] = (p4 + data[0x60]*2 <= end) ? p4 : 0;
                // region: data[0x18]=data+0x30; data[0x20]=data+0x30+w*h*4 (clamped)
                return reader;
            }
        }
    }
    log("[geodata], BIN TERRAIN/REGION 로딩 실패 … (msec): %d", name, GetTickCount()-start);
    return NULL;
}

// 0x1A70 — combine lists
agg = VirtualAlloc(0, align_up(0x28 + sum(sizes), granularity), MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
agg->vtbl = &0x48F8; agg->terrainFirst = agg->regionFirst = NULL; ...
cur = (char*)agg + 0x28;
for each terrain reader: size = reader->vtbl[1](reader) /* slot +8 */;
    dst = (cur + size <= aggEnd) ? cur : NULL;
    if (!agg->terrainFirst) agg->terrainFirst = dst;
    reader->vtbl[2](reader, dst);        // copy into agg block
    if (reader->next == NULL) agg->terrainLast = dst;
    cur += size;
// repeat for region into +0x18/+0x20
```

Note the bounds check in `0x1A70` is `dst + size <= aggEnd` (inclusive), and if it fails the
reader is given `NULL` as destination; a faithful reconstruction must keep this behaviour.

## 6. Constants, enums, result codes, strings

* Defined versions: terrain **23**, region **21** (decimal strings `L"23"`, `L"21"` consumed by
  `_wtoi`).
* Interface version string: `L"5"`.
* Flags: `0x12` (plain terrain), `0x14` (compressed terrain), `0x12` for region; bit definitions
  in §4. Load methods pass region `recurse = '\x01'`.
* CreateFile: access `0x80000000`, share `1`, disposition `3`, flags `0x8000080`.
* VirtualAlloc: type `0x3000`, protect `4`. VirtualFree: `0x8000` (`MEM_RELEASE`).
* Heap flags: `1` = `HEAP_NO_SERIALIZE`. Heap handle global `0x6670`.
* Status strings and resource names in §4; section names `cterrain`/`terrain`/`region` and the
  keyword strings `water`, `volume-water`, `volume`, `single`, `solid`, `version`, `sector`,
  `table` at `0x4D80`–`0x4E40` — these are XML/token names for a different (non-SERVICE) build
  path; unused by the exported methods (UNVERIFIED whether the host reads them elsewhere).
* TLS: `gs:[0x58]`, index global `0x6678`, scratch offsets `0x10` / `0x220`, buffer length
  `0x104` wchar.
* Version resource: `GeoDataL`, `0, 0, 210, 359`.

## 7. Interfaces used from / provided to other subsystems

**Provided (exported):** the three exports above. The host obtains a processor, optionally
calls `SetLogger`, calls `Make*Pattern` if it needs a wildcard string, then one of the four
`Load*` methods, iterates the aggregate with `vtable[0..3]` of `0x48F8`, and finally calls
`DestroyGeoDataProcessor`.

**Used:**
* `ILogger` — `vtable[0](logger, fmt, u64* args)` (two u64 args always passed).
* `IFile` (optional accessor) — `+0x08` read(dst,sizeInOut), `+0x10` getSize, `+0x18` getName.
* `IFileSystem` (optional enumerator) — `+0x00` findFirst(path,pattern,flags), `+0x20` isEnd,
  `+0x28` getError.
* Kernel32: `CreateFileW`, `ReadFile`, `GetFileSizeEx`, `VirtualAlloc/Free`, `UnmapViewOfFile`,
  `CloseHandle`, `FindFirstFileW/Next/Close`, `GetFileTime`, `CompareFileTime`, `GetTickCount`,
  `GetSystemInfo`, `Heap*`. MSVCR100: `_wsplitpath_s`, `_wcsicmp`, `swprintf_s`, `wcscpy_s`,
  `wcsstr`, `_wtoi`, `memcpy`, `memset`, `_vswprintf_c_l`.

## 8. Open questions / UNVERIFIED

* `UNVERIFIED: exact meaning of flag bit 0x10 (present in both 0x12 and 0x14)` — no branch in the
  analysed code tests it.
* `UNVERIFIED: semantics of the terrain table columns` (12/2/4/6/2-byte records). The sizes and
  pointer arithmetic are certain; the game-data meaning of each table is not.
* `UNVERIFIED: why SplitPath (0x15C0) stores only the basename` — the second `%s` argument is the
  empty wide string at `0x4964`, so the extension is dropped; this may be intentional or a bug
  in the original.
* `UNVERIFIED: whether the "water"/"volume"/"single"/"solid" strings are consumed via another
  (non-exported) entry point` — no reference to them was found in the 58 analysed functions.
* `UNVERIFIED: the hidden destructor slot at 0x4D18` — no in-DLL caller destroys the exported
  processor through it; the host may treat the pointer as a COM-style interface with a different
  release convention.
* `0x4D20` slot 4 and slots 9–11 always return 0 and log; their original names/expected
  parameters are unknown.

## 9. Reconstruction checklist

1. Export `CreateGeoDataProcessor`, `DestroyGeoDataProcessor`, `GetInterfaceVersion` **by name and
   ordinal**; `GetInterfaceVersion` must return a pointer to `L"5"`.
2. Return a 0x18-byte object with vptr at offset 0 pointing at a 12-slot table in the exact order
   of §3; keep the unused slots calling the same "not implemented" stub that logs.
3. Install a thread-safe (or equally private) logger pointer; all diagnostics must be wide
   strings with the exact text/Korean and `%d`/`%I64u`/`%s` argument order.
4. Implement file loading with the exact `0x80000000/1/3/0x8000080` CreateFileW arguments and the
   `int16 version, int32 size, payload` header; enforce versions 23/21 and the `size > 0` check.
5. Perform the 5 (terrain) / 2 (region) pointer relocations with the inclusive `<= end` bounds
   checks; keep relative offsets in the stored files and absolute pointers in memory.
6. Build one contiguous aggregate with granularity-aligned `VirtualAlloc`, terrain blobs first,
   and a 4-slot iterator vtable at `0x48F8`; iterators advance by the leading qword.
7. Preserve `HEAP_NO_SERIALIZE` private heap semantics and the fact that
   `DestroyGeoDataProcessor` destroys the heap globally.
8. Preserve the per-thread `swprintf_s` scratch buffers (TLS offsets `0x10`, `0x220`) and the
   trailing-backslash rule for wildcard patterns.

---

# PART B — StsMsgSrv64.dll

## 1. Summary

* 390,144-byte x64 DLL, VS2008 linker 9.0, timestamp 2017-06-19 10:32:31, image size `0x66000`,
  `DllCharacteristics 0x100`. Version: `NCsoft`, `StsMsgSrv Dynamic DLL`, `StsMsgSrv.dll`,
  version `0, 82, 0, 0`. PDB:
  `d:\Work\Branch\210GRN\Program\External\StsMsgLib\src\Portal\Products\StsMsgLib\Server\StsMsgSrv64.pdb`.
* It is the **STS (NCSoft "Store/Billing") message library**: an HTTP-like wire protocol
  (`STS/1.0`, also `HTTP/1.1`) whose bodies are RapidXml documents, plus a generated C++ binding
  for roughly 300 named messages/fields (Goods, Purchase, Auction, User, Grade, Channel, …).
  The DLL contains **no real socket I/O** for its own API (WS2_32 imports are limited to
  `WSAStartup`, `htons`, `htonl`, `ntohs`, `WSAGetLastError`); the hosting daemon supplies the
  transport. It does, however, initialise Winsock in its platform layer.
* Only two exports: `CreateStsMsg()` and `CleanUpStsMsg(p)`. The returned object is a
  `StsMsgLib::StsMsgSrv` with a 7-slot vtable at `0x47098`; that vtable is the entire usable API
  (start/configure, send, process, release-message, add-ref, destroy).
* Framework facilities present: private Win32 heap, lock-free `SLIST_HEADER` queues
  (`InterlockedPush/Pop/FlushEntrySList`), TLS-based failure-wait event, critical sections,
  `CNpSrpClient` crypto helper using `CryptGenRandom`, Base64, chunked buffers, percent-encoding,
  GUID formatting, Win32 time sources.

## 2. Functions

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| `0x18160` | `StsMsgSrv* __cdecl CreateStsMsg()` | Export 2. `Alloc(0x78,0,"..\\..\\StsMsgSrv.cpp",0x261E)` then tail-call ctor `0x17410`. |
| `0x7910` | `bool __cdecl CleanUpStsMsg(StsMsgSrv* p)` | Export 1. If `p`: `p->vtbl[6](p, 1)` (destroy), return 1; else return 0. |
| `0x17410` | `StsMsgSrv::StsMsgSrv()` | Installs vtable `0x47098`; zeroes fields; `+0x28=0x100`, `+0x30=-1`, `+0x74=0x400`; constructs hash table at `+0x40` (`0x14350`, `0x171F0` with capacity 8). |
| `0x174B0` | `int StsMsgSrv::Start(int id, const char* name)` | vtable slot 0. See §5. Returns 1 / 3 / 7. |
| `0x15560` | `StsMsgSrv::~StsMsgSrv()` | slot 1 (large destructor, 2777 bytes). |
| `0x165B0` | `void StsMsgSrv::Send(const void* data, uint len)` | slot 2 → `FUN_1800153E0(this+0x18, data, len)` (append to growable output buffer). |
| `0x18F70` | `uint StsMsgSrv::Process(void* outMsg, IInetMsg* in)` | slot 3. Main dispatch: parse, map name → numeric id, switch to handler, consume bytes. |
| `0x07A30` | `void StsMsgSrv::ReleaseMessage(IMessage* m)` | slot 4. Giant type-id switch (5004 bytes) deleting nested pointers. |
| `0x174A0` | `int StsMsgSrv::AddRef()` | slot 5 → constant 1. |
| `0x18190` | `void* StsMsgSrv::Destroy(uint flags)` | slot 6 → scalar deleting destructor: reset, free hash/list, `if (flags&1) operator delete`. |
| `0x172D0` | `void Reset(StsMsgSrv*)` | Called by `Start`/`Destroy`: frees `+0x18`, empties hash buckets `+0x50`, releases objects at `+8`/`+0x10`, resets `+0x34`, `+0x30=-1`. |
| `0x15C0` | `void OutBuffer::Append(const void*, uint)` | Growth by `FUN_180012610`, `memcpy` to `base + count`, `count += len`; returns old count. |
| `0x1FEF0` | `bool CInetMsg::ParseRequestLine(CInetMsg*, char** p)` | Parses `STS/1.0` / `HTTP/1.x`, method, URI, query, fragment; error ids `0x531`–`0x575`. |
| `0x1FD90` | `bool ParseVersion(CInetMsg*, char** p)` | Recognises literal `STS/1.0` (0x48678) or `HTTP/` + digits (0x48670); sets version fields. |
| `0x21E80` | `bool ParseHeaders(CInetMsg*, char** p)` | Header loop; duplicate detection; status/keep-alive/Content-Length/Transfer-Encoding handling. |
| `0x22460` | `bool ParseChunkLine(CInetMsg*, uint* complete, uint* used, byte* data, uint len)` | Incremental CRLF state machine, max 0x8000 bytes. |
| `0x215B0` | `void ParseParameters(Part* p)` | Parses `;`-separated `name=value` / quoted-string parameters of a header part. |
| `0x1D840` | `void WriteRequestLine(msg, method, uri, version)` | Emits `<method> <uri> <version>\r\n`; default version `STS/1.0` or `HTTP/1.1`. |
| `0x1D910` | `void WriteStatusLine(msg, code, reason, version)` | Emits `<version> <code> <reason>\r\n`. |
| `0x1DA90`/`0x1DB80` | header write helpers | Write `Name: value` / finalize header block, comma lists, content-length markers. |
| `0x1E220` | `void FinalizeMessage(CInetMsgOut*)` | Emits `Content-Length: <n>` or `Transfer-Encoding: chunked`. |
| `0x1E3F0` | `void WriteHeader(msg, const char* name, int len)` | Header name emission with state checks. |
| `0x1C300`/`0x1C3E0` | `CXParser` constructors | RapidXml parser over caller buffer or `Alloc(size+0xC0)`; min size `0xC1`. |
| `0x1C5E0` | `CXElem* ParseElement(CXParser*, char** p)` | Element-name scan via table `0x47520`, attribute scan `0x47420`. |
| `0x1D390`/`0x1D3C0` | `IXElem* ParseXml(CInetMsg*, const byte*)` | Parse XML body into element tree, reset parser first for `0x1D3C0`. |
| `0x1D420` | `void FormatGuid(char* dst, uint cap, uint* guid)` | `%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X`. |
| `0x1D4D0` | `bool ParseGuid(const char*, uint* guid)` | Splits on `'-'`, byte-swaps groups into a 16-byte GUID. |
| `0x24DC0` | `int Base64Encode(uint srcLen, byte* src, char* dst)` | Standard alphabet, `=` padding, NUL terminator. |
| `0x24F70` | `uint Base64Decode(uint srcLen, char* src, byte* dst)` | Inverse via 256-entry table `0x48E00` (`0x7F` = invalid). |
| `0x25140` | `void CryptoXor(uint len, byte* data)` | `CryptAcquireContextA(0,0,PROV_RSA_FULL,CRYPT_VERIFYCONTEXT\|CRYPT_SILENT)` → `CryptGenRandom` → XOR. |
| `0x261D0` | platform init | `TlsAlloc`, `CreateEventA`, `WSAStartup`; logs `WSAStartup %#x`, `WSA version %#x`. |
| `0x262D0`/`0x26350` | worker-pool setup | `InitializeSListHead`, 0x20-byte aligned nodes, `InterlockedPushEntrySList` (0x40 initial). |
| `0x26460` | `uint Now()` | `timeGetTime()` (WINMM). |
| `0x25BF0` | `void* Alloc(size, flags, file, line)` | Asserts `size <= 0x7FFFFFEFFFE`, wraps private heap `HeapAlloc`. |
| `0x258A0` | assertion failure | `Assert`/`ExeError.cpp` path. |
| `0x25260`/`0x25A80` | log file writers | `ArenaNet.log`, `MemLeak.log`; format `Unable to create file '%s' (%u)`. |

## 3. Data structures

**`StsMsgSrv` object — 0x78 bytes** (constructor `0x17410` / asm at `0x17410`):

| Off | Type | Meaning |
|---|---|---|
| `0x00` | vptr | `&vtable@0x47098` |
| `0x08` | `CInetMsg*` | input message/buffer object (created by `Start`, destroyed by `Reset`) |
| `0x10` | `CNpSrpClient*` | crypto helper wrapping `FUN_180025140` (created by `Start`) |
| `0x18` | growable buffer | outbound bytes: `base @+0`, `count @+0xC` (see `0x15E0`) |
| `0x20` | `uint` | 0 |
| `0x24` | `uint` | number of unprocessed input bytes (`Process` early-out) |
| `0x28` | `uint` | 0x100 (initial hash capacity) |
| `0x2C` | 4 bytes | uninitialised |
| `0x30` | `int` | id from `Start` (`0x174B0` writes it); `-1` initially |
| `0x34` | `char[9]` | name passed to `Start` (`FUN_180027D10(dst, name, 9)`) |
| `0x40` | hash table | `Hash.h` `FUN_180014350` + `FUN_1800171F0(this+0x40, 8, 0, 0)` |
| `0x50` | `TList*` | list of live request objects (walked in `Reset`) |
| `0x60` | `u64` | 0 |
| `0x68` | `uint` | 0 |
| `0x6C` | `uint` | 0 |
| `0x70` | `uint` | 0 |
| `0x74` | `uint` | 0x400 |

**Complete vtable at `0x47098`** (7 slots; raw qword dump verified):

| Slot | Off | RVA | Signature / purpose |
|---|---|---|---|
| 0 | `0x00` | `0x174B0` | `int Start(int id, const char* name)` |
| 1 | `0x08` | `0x15560` | `~StsMsgSrv()` |
| 2 | `0x10` | `0x165B0` | `void Send(const void* data, uint len)` |
| 3 | `0x18` | `0x18F70` | `uint Process(void* outMsg, IInetMsg* in)` |
| 4 | `0x20` | `0x07A30` | `void ReleaseMessage(IMessage* m)` |
| 5 | `0x28` | `0x174A0` | `int AddRef()` → 1 |
| 6 | `0x30` | `0x18190` | `void* Destroy(uint flags)` |

`CleanUpStsMsg` calls **slot 6** with argument `1`.

**Other classes / vtables named in RTTI strings:** `CInetMsg`, `CInetMsg::Part`,
`CInetMsgOut`, `CChunkedBuilderBase<RapidXml::IXBuilder>`, `RapidXml::CXParser`,
`RapidXml::CXElem`, `THashKeyStr<char,THashKeyStrCmpI<char>>`, `CNpSrpClient`, and ~200
generated `_StsMsg*` / `StsMsgLib::_StsMsg*` message classes (e.g.
`_StsMsgResponseRiskMgmtInquiry`, `_StsMsgRequestLogOutUser`,
`_StsMsgResWarehouseListGoodsInfos`).

**`CInetMsg` layout** (from `0x1F8B0` reset function): `+0x08` version string,
`+0x10/+0x14` version minor/major, `+0x18..+0x40` request/status fields, `+0x48` state
(0 = no line written, 1 = first line, 2 = headers, 3 = body),
`+0x50` current header part, `+0x58` flags (bit 0x01 response, 0x02 request, 0x03 both,
0x04 chunked started, 0x08/0x10/0x20/0x40 modes), `+0x5C` header markers,
`+0x60` chunk size accumulator, `+0x68/+0x6C/+0x70/+0x74` length positions,
`+0x78` output `CChunkedBuffer*`, `+0x98` body, `+0xD8/+0x108/+0x110/+0x118` header lists,
`+0xA8` parse error string, `+0xB0` error position.
`CInetMsg::Part` fields: `+0x00` vptr, `+0x18` value string, `+0x20` len, `+0x30` name,
`+0x38` type char (`'s'`, `'l'`, …), `+0x3C` header kind (0/1/2/3).

**`CChunkedBuffer`** (e.g. `0x780` bytes at `+?`): initial capacities 5000 (`0x1DEF0`) /
500, hard cap `0x4000` (`0x21 150`: `Alloc(first + 0x128)`), chunk header via `snprintf("%x\r\n")`.

**Growable output buffer** (`0x15E0`): `{ base @0, capacity @8, count @0xC }`; growth function
`0x12610` at least `count+len`.

## 4. Externally visible behaviour

**Wire protocol — HTTP-like `STS/1.0`.** Recognised first lines (parser `0x1FD90`, literals at
`0x48670`/`0x48678`):

```
STS/1.0                       -> major 1, minor 0, flag +0x14 = 1
HTTP/1.<digits>               -> major 1, minor = parsed digit(s)
```

Serialization (`InetMsgOut.cpp`):
* Request: `<METHOD> <URI> STS/1.0\r\n` — `0x1E030` always emits `POST`; `0x1D840` emits an
  arbitrary method. If flag `0x20` is set the version becomes `HTTP/1.1`.
* Response: `STS/1.0 <code> <reason>\r\n` (`0x1D910`), reason defaults:
  `<200 → "Informational"`, `<300 → "OK"`, `<400 → "Redirection"`, `<500 → "Bad Request"`,
  `>=500 → "Server Error"` (literals at `0x48390`–`0x483C0`).
* Headers: `Name: value\r\n`, state machine requires CRLF; duplicate headers allowed only for
  kind 3; kind 0 sets Content-Length (`+0x1F`), kind 1 handles `R`/`r` keep-alive markers
  (`+0x5C` bits), kind 2 comma lists, kind 3 duplicates. Header text limited to `0x8000` bytes.
* Finalization: either `Content-Length: <decimal>\r\n` (`0x1E190`, letter `'l'`) or
  `Transfer-Encoding: chunked\r\n` (`0x1E220` + `0x1DA90("chunked")`), followed by hex chunk
  sizes `"%x\r\n"` and a terminating `\r\n`.
* URL escaping (`0x1EFD0`): space → `+`; all other bytes not marked safe in the 256-byte table
  at `0x5BDD0` → `%HH` uppercase. Safe set includes alphanumerics and `-._~` (string at
  `0x486CD`: `tuvwxyz0123456789-._~`, alphabet at `0x486C?`).
* Quoted-string values use `\"` escaping (`0x1D5B0`, `0x1F790`).
* GUIDs are formatted as `%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X` (`0x1D420`) and
  parsed back with byte-swapping (`0x1D4D0`).
* Base64: standard alphabet `ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/`
  (`0x5A8xx`) with `=` padding; encode size bound `((n+2)/3)*4+1`, decode bound `(n>>2)*3`.

**XML body.** RapidXml-derived `CXParser`/`CXElem`: element names scanned with the character
class table at `0x47520`, attribute names with `0x47420`; min parser buffer `0xC1` bytes; arena
allocator at parser `+0x68`, error string at `+0xA8`, error offset at `+0xB0`. Verbatim parser
errors (strings at `0x472F8`–`0x48240`): `Attribute outside of element`, `Invalid XBuilder mode`,
`Unmatched attribute end`, `Unattached text`, `Document missing end tag`, `Unmatched element end
tag`, `Multiple top level elements`, `invalid numeric character entity`, `unexpected end of
data`, `expected attribute name`, `expected >`, `expected element name`, `invalid closing tag
name`, `expected <`, `no data`. Message fields appear as XML element/attribute names — the full
list (~300) is in `dllsurvey.txt` lines 213–1023 (`NotifyScoreChanged`, `UserId`,
`GoodsId`, `Purchase`, `RouteXferRequest`, …).

**Message dispatch.** `Process` (slot 3) calls `in->vtbl[0xD8]()` then `in->vtbl[0xE8](&used,
&flags, buf, len)`, then `FUN_180009F10(in, callback)` which reads `in->vtbl[0x08]()` (name) and
`in->vtbl[0x10]()` (namespace), and maps the pair to a **numeric message id** through
`FUN_1800053E0`/`FUN_180005480`. The switch in `0x18F70` uses ids such as `0x4B1`, `0x4B2`,
`0x57C`, `0x584`, `0x5DD`, `0x641`, `0x647`, `0x6AF`, `0x6B9`–`0x6BD`, `0x778`, `0x899`,
`0x8CB`, `0x8D5`, `0x961`–`0x966`, `0xA1F`, `0xA8D`, `0xAA3`, `0xAF8`–`0xB5B`. Message
objects themselves carry their id at `+0x1`/`+0x2` (e.g. `0xA1F`, `0x647`, `0x4B1`) and a
vtable per generated class; handlers create these objects with `Alloc(size,0,file,line)`, fill
fields via XML lookups at `vtbl[0xC0]`/`vtbl[0xD0]`, then pass them to the host through a
callback supplied in `Process`.

**Synchronisation.** Private heap (`HeapCreate`/`HeapSetInformation`, `ExeMemBasicSchemeWin32Heap`);
lock-free worker pool with `SLIST_HEADER` at global `0x5C670`, 0x20-byte 16-byte-aligned nodes,
`InterlockedPushEntrySList`, `InterlockedPopEntrySList`, `InterlockedFlushSList`; assertion
`InterlockedPopEntrySList(&m_head) == NULL` on shutdown; `InitializeCriticalSection`,
`Enter/LeaveCriticalSection`; `TlsAlloc`/`TlsGetValue`/`TlsSetValue` plus a `CreateEventA`
failure-wait event ("s_tlsFailWaitCall"); `WriteProcessMemory` used by crash handler.

**Random numbers.** `FUN_180025140(len, buf)`: `CryptAcquireContextA(&h, NULL, NULL,
PROV_RSA_FULL=1, CRYPT_VERIFYCONTEXT|CRYPT_SILENT=0xF0000028)`, `CryptGenRandom(h, len, tmp)` on
an alloca-rounded stack buffer, `CryptReleaseContext(h, 0)`, then `buf[i] ^= tmp[i]` for all
`i < len`. Failures are logged at level 2 with the exact strings `CryptAcquireContext failed`,
`CryptGenRandom failed`, `CryptReleaseContext failed`. The helper is wrapped in a
`CNpSrpClient` object (`0x2A980`) stored at StsMsgSrv `+0x10` by `Start`.

**Time sources.** `timeGetTime()` (`0x26460`), `GetTickCount`, `GetSystemTimeAsFileTime`,
`QueryPerformanceCounter`/`Frequency`, `SystemTimeToFileTime`, `FileTimeToSystemTime`,
`GetLocalTime`; formatting `%4d-%02d-%02dT%02d:%02d:%02dZ` (`0x26600`), `HH:mm:ss` and month/day
names.

**Files / logs.** `ArenaNet.log` and `MemLeak.log` are opened with `CreateFileW`, written with
`WriteFile` + `SetFilePointer`, closed with `CloseHandle`; failure format
`Unable to create file '%s' (%u)`; memory dump line format `<offset in %p> size %u\n`
(UTF-16 string at `0x5722`). Assertion text `Heap, bytes=%u`, `Failed to initialize heap`,
`%s failed (%u)`, `bytes < MAX_ALLOC`, `index < m_count`, `dstChars >= Base64EncodeSize(srcChars)`,
`srcData`, `dstData`, `reserved < uninitSize`, `rpc` etc. All source-path literals are embedded
(`..\..\StsMsgSrv.cpp`, `..\..\..\Services\RapidXml\XParser.cpp`, `InetMsgOut.cpp`, `InetMsg.cpp`,
`ChunkedBuffer.cpp`, `Base64.cpp`, `SrpWrapper.cpp`, `TokenTable.cpp`, `Srp.cpp`, `WinTime.cpp`,
`ExeError.cpp`, `ExeWorkerProc.cpp`, …).

**Network init.** `WSAStartup` is called in platform init (`0x261D0`) together with `TlsAlloc`
and `CreateEventA`; failures produce `WSAStartup %#x` / `WSA version %#x`. `htons`/`htonl`/
`ntohs` are used in address handling; no `socket`/`connect`/`recv` calls exist in this DLL's
import table.

## 5. Algorithms

```c
// Export 2
StsMsgSrv* CreateStsMsg() {
    p = (StsMsgSrv*)Alloc(0x78, 0, "..\\..\\StsMsgSrv.cpp", 0x261E);
    return StsMsgSrv_ctor(p);                  // tail call, returns p in RAX
}

// Export 1
bool CleanUpStsMsg(StsMsgSrv* p) {
    if (!p) return false;
    p->vtbl[6](p, 1);                          // 0x18190: Destroy(flags=1)
    return true;
}

// vtable slot 0 — 0x174B0
int Start(StsMsgSrv* this, int id, const char* name) {
    Reset(this);                               // 0x172D0
    if (id < 0 || name == NULL) return 3;
    n = strlen(name);                          // 0x27E10
    if (n == 0 || n >= 9) return 3;
    this->id = id;                             // +0x30
    strncpy(this->name /* +0x34, 9 bytes */, name, 9);   // 0x27D10
    this->in = NewInetMsg(0x1000, 0x4000);     // 0x21150
    this->crypto = NewSrpClient(CryptoXor);    // 0x2A980(FUN_180025140)
    if (!this->in || !this->crypto) return 7;
    return 1;
}

// vtable slot 3 — 0x18F70 (abridged; switch has ~90 cases)
uint Process(StsMsgSrv* this, void* out, IInetMsg* in) {
    n = this->unprocessed;                     // +0x24
    if (n == 0) return 0;
    used = 0; consumed = 0;
    in->vtbl[0xD8]();                          // begin/reset
    ok = in->vtbl[0xE8](&used, &consumed, this->rxBuf, n);
    if (!ok || consumed == 0) return 0;
    id = MapNameToId(in);                      // 0x9F10
    switch (id) {
        case 0x641: result = Handle_X(this, in, out); break;   // 0x13E00
        case 0x647: result = Handle_Y(this, in, out); break;   // 0x9FF0
        case 0xA8D: result = Handle_Z(this, in, out); break;   // 0xB1E0
        case 0xAFB: result = Handle_W(this, in, out); break;   // 0x166F0
        case 0xB58: result = Handle_Q(this, in, out); break;   // 0xC480
        case 0xB91: result = Handle_R(this, in, out); break;   // 0x10840
        case 0xB93: result = Handle_S(this, in, out); break;   // 0x10AF0
        default:    if (id in known-set) result = Generic(this, in, out, id); // 0x18510
                    else result = 9;                            // unknown id
    }
    if (consumed != n) {
        ShiftBuffer(&this->rxBuf, consumed);   // 0x11A40 + 0x15480
    } else {
        Free(this->rxBuf); this->rxBuf = NULL; this->unprocessed = 0; this->count = 0;
    }
    return result;
}

// vtable slot 2 — 0x165B0
void Send(StsMsgSrv* this, const void* data, uint len) {
    uint off = this->out.count;                // +0x18 +0xC
    Grow(&this->out, off + len, off);          // 0x12610
    void* dst = (char*)this->out.base + off;
    assert_no_overlap(data, dst, len);
    memcpy(dst, data, len);
    this->out.count = off + len;
}

// vtable slot 6 — 0x18190
void* Destroy(StsMsgSrv* this, uint flags) {
    this->vtbl = &vtable_47098;
    Reset(this);                               // frees in, crypto, list, hash
    this->out.count = 0; this->flags4 = 0;
    if (flags & 1) operator_delete(this);
    return this;
}

// 0x1FEF0 — request-line parser (abridged)
bool ParseRequestLine(CInetMsg* m, char** pp) {
    if (!ParseVersion(m, pp)) { error(m, 0x534); return false; }
    start = *pp;
    while (isalpha(*p)) p++;                   // table 0x5BDD0 bit 0x10
    if (*p != ' ')         { error(m, 0x531); return false; }
    method = dup(m, start, p-start);
    if (*++p != '/')       { error(m, 0x537); return false; }
    // split path into '/'-separated segments, decode %HH, build array of 8-byte slices
    // '?' introduces query, '#' introduces fragment; both optional
    // must end with CR (then CRLF) — errors 0x551, 0x54C, 0x565, 0x569, 0x571, 0x575
    *pp = p + 2; return true;
}

// 0x22460 — incremental line state machine
bool FeedLine(CInetMsg* m, uint* complete, uint* used, byte* data, uint len) {
    enum { SKIP_WS=0, EXPECT_LF=1, READ_UNTIL_CR=2, EXPECT_LF2=3 } st = m->state;
    for each byte b:
        switch (st) {
          case SKIP_WS: skip ' '/'\t'; if b=='\r' { st=EXPECT_LF; } else if b<0x20 error(0x385); else st=READ_UNTIL_CR; break;
          case EXPECT_LF: require b=='\n' else error(0x38D); st=READ_UNTIL_CR; break;
          case READ_UNTIL_CR: append b; if b=='\r' { st=EXPECT_LF2; } else if b<0x20 && b!='\t' error(0x3A4); break;
          case EXPECT_LF2: require b=='\n' else error(0x3AF); *complete=1; *used=bytes; st=SKIP_WS; return 1;
        }
    if (accumulated + len >= 0x8000) error(0x3CB);
    append(data,len); *complete=0; *used=len; return 1;
}

// 0x25140 — crypto helper
void CryptoXor(uint len, byte* buf) {
    HCRYPTPROV h = 0;
    if (!CryptAcquireContextA(&h, 0, 0, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT|CRYPT_SILENT))
        { Log(2, "CryptAcquireContext failed"); return; }
    byte* tmp = alloca((len + 15) & ~15);
    if (!CryptGenRandom(h, len, tmp)) { Log(2, "CryptGenRandom failed"); goto done; }
    if (!CryptReleaseContext(h, 0))   { Log(2, "CryptReleaseContext failed"); }
    for (i = 0; i < len; i++) buf[i] ^= tmp[i];
done: /* unwind cleanup */ }
```

## 6. Constants, enums, result codes, strings

* `Start` results: **1** success, **3** invalid arguments (negative id, NULL/empty/≥9-byte name),
  **7** allocation failure. `CleanUpStsMsg`: 1 if pointer non-NULL, else 0.
* `Process` returns message-specific status; unknown id yields **9** (from `0x18F70` default at
  `0x191E4`).
* Protocol literals: `STS/1.0` (`0x48678`), `HTTP/` (`0x48670`), `HTTP/1.1`, `POST`, `OK`,
  `Informational`, `Redirection`, `Bad Request`, `Server Error`, `chunked`, `Transfer-Encoding`,
  `Content-Length` implied by `'l'` marker, reason strings at `0x48390`–`0x483C0`.
* Header names (`0x489EC`–`0x48CB8`): `Accept`, `Stream`, `Subject`, `Timestamp`,
  `Authorization`, `Cookie`, `Connection`, `Expect`, `Expires`, `Location`, `Pragma`, `Referer`,
  `Server`, `Trailer`, `Upgrade`, `Warning`.
* Crypto: `PROV_RSA_FULL = 1`, flags `0xF0000028`; log level 2 for all three failures.
* Buffer sizes: 0x78 object, 0x1000/0x4000 input, 50000/50000 XML buffer in `0x1FF0`,
  5000/500 chunked buffers, max line 0x8000, max allocation `0x7FFFFFEFFFE`.
* Error ids used by `ParseRequestLine`/`ParseHeaders` are source line numbers: `0x514`, `0x51A`,
  `0x523`, `0x531`, `0x537`, `0x551`, `0x54C`, `0x565`, `0x569`, `0x571`, `0x575`, `0x490`,
  `0x494`, `0x49D`, `0x4A1`, `0x4AE`, `0x4B9`, `0x4C9`, `0x4E1`, `0x4E7`, `0x4F6`; line-state
  errors `0x385`, `0x38D`, `0x3A4`, `0x3AF`, `0x3C6`, `0x3CB`.
* Version resources: `StsMsgSrv`, `StsMsgSrv Dynamic DLL`, `0, 82, 0, 0`, `NCsoft`.

## 7. Interfaces used from / provided to other subsystems

**Provided:** `CreateStsMsg()` / `CleanUpStsMsg()` plus the 7-slot vtable. Host calls `Start(id,
name)`, then feeds received bytes and calls `Process`, uses `Send` for outbound bytes and
`ReleaseMessage` for generated messages; `AddRef`/`Destroy` implement lifetime.

**Used:** private heap (`HeapCreate`, `HeapAlloc/ReAlloc/Free`, `HeapSetInformation`),
`HeapSize`; ADVAPI32 CryptoAPI; WS2_32 byte-order + `WSAStartup`; WINMM `timeGetTime`;
KERNEL32 SLIST, TLS/FLS, critical sections, events, file APIs, `GetTickCount`,
`QueryPerformanceCounter`, `WriteProcessMemory`; MSVCR100/MSVCP100 CRT, `snprintf`, `strtol`,
`_wtoi64`, `rand/srand`, wide-string helpers.

## 8. Open questions / UNVERIFIED

* `UNVERIFIED: mapping of numeric message ids to message names` — only a subset of ids is tied to
  a handler in `0x18F70`; the full generated table is reached through `FUN_1800053E0`/`0x5480`,
  which were not fully decompiled.
* `UNVERIFIED: exact meaning of flags bits 0x08/0x10/0x20/0x40 in CInetMsg` — observed effects
  (chunked mode, HTTP mode, length bookkeeping) are clear, but the symbolic names are not.
* `UNVERIFIED: whether the host ever calls vtable slot 1 (`~StsMsgSrv`) directly` — no in-DLL
  caller found; `CleanUpStsMsg` uses slot 6.
* `UNVERIFIED: SRP challenge/response details` — `CNpSrpClient`/`SrpWrapper.cpp` is present but
  the wire representation of the authentication exchange was not traced end-to-end.
* `UNVERIFIED: semantic content of the ~300 generated message classes` — the field-name strings
  are known; per-field XML tags, types and nesting must be reconstructed from the individual
  handler functions if full protocol fidelity is required.
* The twelve `WS2_32` socket imports listed in `dllsurvey.txt` line 1179 belong to the **following**
  DLL section (`XmlReader_sv64.dll`), not to StsMsgSrv64; do not implement socket I/O in the
  replacement unless the host requires it.

## 9. Reconstruction checklist

1. Export `CreateStsMsg` (ordinal 2) and `CleanUpStsMsg` (ordinal 1) exactly; `CreateStsMsg`
   allocates **0x78** bytes and returns a pointer whose first qword points at a **7-slot**
   vtable with the order of §3.
2. `CleanUpStsMsg` must call slot 6 with argument 1 and return 1 for non-NULL input; it must not
   free the object itself.
3. Implement `Start` validation exactly (`id >= 0`, name length 1..8, copy 9 bytes, return
   1/3/7) and the two allocations (0x1000/0x4000 input buffer; crypto helper).
4. Implement `Send` as an append to the growable buffer at `+0x18` (old count returned); preserve
   growth and overlap assertion semantics.
5. Implement the wire protocol: `STS/1.0`/`HTTP/1.1` first lines, CRLF headers with the 0x8000
   limit, standard reason phrases, chunked or Content-Length framing, `+`/`%HH` URL escaping,
   quoted-string escaping, Base64 with the standard alphabet, GUID formatting/parsing.
6. Implement the RapidXml-compatible parser behaviour and its exact error strings, including the
   element/attribute character-class tables.
7. Implement `CryptGenRandom` XOR helper with the exact CryptoAPI parameters and the three
   verbatim failure messages at level 2.
8. Preserve the lock-free SLIST pool (0x20-byte aligned nodes, 0x40 initial), TLS failure-wait
   event, critical sections, and the time sources (`timeGetTime`, QPC, system/file times).
9. Keep all embedded assertion strings and source paths byte-identical where diagnostics may be
   compared by tests; keep `WSAStartup` initialisation in the platform layer even though no
   sockets are used by this API.

---

## Final summary

**Report:** `C:\serverside_re\ranking\analysis\REPORT_GeoData_StsMsgSrv.md`

**10 most important findings**
1. GeoData `GetInterfaceVersion` returns a **pointer to `L"5"`**, not an integer.
2. GeoData exports a 0x18-byte object with a **12-slot vtable at `0x4D20`**; slots 9–11 and 4
   are SERVICE-build stubs that log "not implemented".
3. GeoData binary files are `int16 version (23 terrain / 21 region) | int32 size | payload`, with
   payload starting with its own int32 size; 5 (terrain) / 2 (region) relative→absolute pointer
   relocations with inclusive end checks.
4. GeoData's result is a single granularity-aligned `VirtualAlloc` block containing two
   relative-offset linked lists iterated through the 4-slot `0x48F8` vtable.
5. GeoData's `DestroyGeoDataProcessor` destroys the **global private heap**, so it is single-use
   per process.
6. StsMsgSrv `CreateStsMsg` allocates **0x78 bytes**; `CleanUpStsMsg` calls **vtable slot 6**
   (`0x18190`, `Destroy(1)`) and returns 1/0.
7. StsMsgSrv's complete public vtable (`0x47098`) is **7 slots**: Start, ~dtor, Send, Process,
   ReleaseMessage, AddRef, Destroy; `Start` returns 1/3/7 and validates a ≤8-byte service name.
8. The wire protocol is HTTP-like `STS/1.0` (or `HTTP/1.1`) with CRLF headers, chunked or
   Content-Length framing, `%HH`/`+` URL escaping, standard Base64 and RapidXml XML bodies;
   there are no real socket calls in this DLL.
9. Randomness comes from `CryptAcquireContextA(PROV_RSA_FULL, CRYPT_VERIFYCONTEXT|CRYPT_SILENT)`
   + `CryptGenRandom`, XORed into the caller buffer, with three exact failure strings.
10. Synchronisation uses a lock-free `SLIST_HEADER` worker pool, TLS + `CreateEventA` failure
    wait, critical sections and a private Win32 heap; time uses `timeGetTime`/QPC/system time.

**Unresolved:** the exact meaning of GeoData flag bit `0x10`, the game-data semantics of the
terrain table columns, the full StsMsgSrv message-id↔name mapping and generated-class field
layouts, the SRP exchange details, and whether any host code calls StsMsgSrv vtable slot 1
directly. All are marked `UNVERIFIED` above.
