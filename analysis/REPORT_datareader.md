# REPORT datareader (NCSoft `Program\library\datareader\src\`, as linked into `RankingDaemon.exe`)

## 1. Summary

The ranking daemon does **not** use the datareader as a general-purpose XML API. It links the library statically into the exe (all datareader code lives at RVA `0x49640..0x5BB40`), imports only five entry-point functions, and uses exactly **one** loaded table: the `RankingRewardGroupData*.xml` table, registered in the daemon's private `DataManager` at `g_daemon->DataManager+0xE0`. All attribute parsing is *schema driven* and happens inside the library; the daemon never calls "read attribute by name" itself.

Load sequence (all RVAs are exe RVAs; image base `0x7ff6bf9a0000`):

1. `RankingDaemon` calls `DataManager::InitInstance` (`sub_02CC0`).
2. `sub_02CC0` binds the five library entry points into globals at `0xA0540..0xA0560`: `GetInterfaceVersion` (`0x49630`), `Setup` thunk (`0x49640` → `0x4A3C0`), `Cleanup` thunk (`0x49650` → `0x49740`), `CreateDataReader` (`0x49660`), `DestroyDataReader` (`0x496B0`). It requires the library version string `L"32"`.
3. `Setup` installs the daemon's log callback (`vtable 0x6A0B8`, slot 0 = `sub_02C40`, which logs `L"[datareader], %s"`) and two private heaps.
4. `CreateDataReader` returns an `IDataReader` (`vtable 0x5F8B0`). The daemon calls slot `0x10` → `CreateAliasMap` and slot `0x00` → `CreateElReader`, both of which must succeed.
5. `DataManager` constructor (`sub_02F40`) builds a 4-entry table-handle array at `+0x20` (each entry `0x60` bytes), sets `tableCount = 4` at `+0x1A0`, and initialises descriptor 2 with alias `u_rankingrewardgroup` (`0x697D0`), filename pattern `L"RankingRewardGroupData*.xml"` and data-directory pointer. `+0xE0 == +0x20 + 2*0x60` is the reward-group table handle.
6. `RankingDaemon` then calls `sub_030B0(g_dm)`: `LoadLibraryW(L"XmlReader_sv64.dll")`, `GetProcAddress("GetInterfaceVersion"/"CreateXmlReader"/"DestroyXmlReader")`, creates the XmlReader object and calls its vtable slot `0` with `(0,0,0)` to initialise it.
7. `ElReader::Initialize` (slot `0` of vtable `0x5FDA0`) is given the static array at `0x9E390` with 4 schema descriptors (`{null, rankingreward, rankingrewardgroup, season-contents}`) → builds the runtime schema.
8. `IDataReader::LoadXml` (manager slot `0x30` = `sub_498B0`) asks the XmlReader (slot `0x38`) to enumerate files matching the wildcard (FindFirstFileW inside the DLL), reads `<table>`/`<record>` elements through ElReader, builds an `AssociativeTable` keyed by `reward-group-id`, then reads the `version` attribute for a final validation pass. Manager slot `0x40` (`sub_4A450`) finalises the tables. Empty table slots are replaced by the null-table object at `0x9F348`.
9. `DataManager` post-pass `sub_03280` iterates every record and recomputes `record->rewardGroupCount` by counting the `(top[i], bottom[i])` ranges with `top[i] > 0 && top[i] <= bottom[i]` for `i = 0..19`.
10. At runtime `RankingBoardManager::GetRankingWithTopRanker` (`sub_13BB0`) maps a ranking number to a `rewardGroupId` via `sub_21690` (season data, reads a `u16` at season+`0x118`), then calls the table's vtable slot `0x70` (`sub_57EB0` → index lookup) to obtain the reward-group record.

**The 0x629E0..0x69900 .rdata region is NOT encrypted data and is NOT decrypted at startup.** It is a contiguous block of *read-only, compile-time constant tables*, mostly for the bundled `Crypto.cpp`: a 4096-byte SEED-style S-box at `0x629B0` copied by `sub_47160` (`size=0x1000`), 16-byte round constants at `0x62960..0x629A0`, an AES S-box in 8-byte-per-entry form at `0x659B0` used by `sub_45A50`/`sub_45CA0`/`sub_45E70`/`sub_463F0`, bit-mask/powers tables at `0x689B8`, `0x68A08`, `0x68E40`, `0x68EC0` used by many Crypto functions, a 64-byte-looking random table at `0x690D4` (used by `sub_3E380`), small integer tables at `0x692F8` (WindowConsole `sub_39B60`) and `0x69328/0x69330` (InfoGatePacketHandler `sub_9930`), and finally the DaemonConfig numeric defaults at `0x698E8..0x69958` immediately before the config string table. Section `.rdata` has characteristics `0x40000040` (INITIALIZED_DATA | MEM_READ, **no** MEM_WRITE), so in-place decryption is impossible; no code writes into the range. The phrase "begins right after 'accumulate season interim score job timer'" is a mis-statement: that string sits at `0x69950`, i.e. **after** the block.

A minimal replacement therefore needs: the five exports; an ElReader that walks `<table>`/`<record>` with case-insensitive attribute names; a keyed table; and the exact `0x158`-byte record layout given in §3.

## 2. Functions

Only the functions reachable from the daemon's two entry points are listed in detail; the rest of the 0x49660..0x5BB40 range is unreachable (see §7).

| RVA | Inferred C++ signature | Purpose / reachability |
|---|---|---|
| `0x49630` | `const wchar_t* GetInterfaceVersion()` | returns `L"32"`; called by `sub_02CC0`, compared with `_wcsicmp(L"32", ...)`. |
| `0x49640` | `bool DataReaderSetup(int, ILog*, void*, void*)` | thunk → `0x4A3C0`; installed in global `0xA0548`. |
| `0x49650` | `void DataReaderCleanup()` | thunk → `0x49740`; global `0xA0550`. |
| `0x49660` | `IDataReader* CreateDataReader()` | allocates 8 bytes, sets vtable `0x5F8B0`; global `0xA0558`; **used**. |
| `0x496B0` | `void DestroyDataReader(IDataReader**)` | destructor + free via heap 0; global `0xA0560`; **used on failure paths**. |
| `0x49740` | `void Cleanup()` | clears global allocator pointer, destroys both private heaps (`sub_4A4A0(0/1, nullptr)`). |
| `0x49770` | `IElReader* IDataReader::CreateElReader()` | alloc `0x28`, ctor `sub_4B720`, vtable `0x5FDA0`; called via manager slot `0` — **used**. |
| `0x497C0` | `IAliasMap* IDataReader::CreateAliasMap()` | alloc `0x48`, ctor `sub_52E50`, vtable `0x60350`; slot `0x10` — **used**. |
| `0x49810` | `IBinaryDataFile* IDataReader::CreateBinaryDataFile()` | alloc `0x28`, ctor `sub_56D00`; slot `0x20` — **not used by daemon**. |
| `0x49860`, `0x49D90`, `0x49DE0` | `void Release*(T**)` | vtable `0x5F8B0` slots `0x28/0x08/0x18`; called on failure cleanup. |
| `0x498B0` | `bool IDataReader::LoadXml(IXmlReader*, IElReader*, TableHandle*, int tableCount, IAliasMap*, bool)` | manager slot `0x30`: calls internal loader `sub_49F70` (slot `0x38`) then version/attribute fix-up; **used**. |
| `0x49F70` | `bool LoadTables(IXmlReader*, IElReader*, TableHandle*, int, IAliasMap*, bool)` | manager slot `0x38`: enumerates files, builds `AssociativeTable`/`AutoKeyTable`, fills records; **used indirectly**. |
| `0x4A450` | `bool FinalizeTables(...)` | manager slot `0x40`: second pass with default element handler table `0x5FFA10`; **used**. |
| `0x4A3C0` | `bool Setup(int version, ILog* log, heap0, heap1)` | installs globals at `0x9E000`, `0x9FF40`, `0x9FF88/0x9FF90`; creates two `HeapCreate(0,0,0)` allocators. |
| `0x4A580` | `IAllocator* GetAllocator(int)` | returns one of the two private heaps; used by every library allocation. |
| `0x4A5C0` | `int ElementSize(schema*, ...)` | ElReader vtable slot `0x28`; computes record size by summing column sizes/arrays. |
| `0x4A890`, `0x4AB90`, `0x4EB740`, `0x4EA890`, `0x4EBCA0`, `0x4E...` | ElReader record encode/decode helpers | string-array copy, pointer adjustment, buffer allocation, XML dump; reachable internally. |
| `0x4EA00` | `bool ConvertValue(type, void* dst, wchar_t* text, ColumnDesc*, ...)` | big type switch (`type-1` = 0..0x19) dispatching to int/float/bool/string converters; **core of attribute conversion**. |
| `0x4ED70`, `0x4EF20` | `bool ReadArray(IXmlReader*, wchar_t* value, ColumnDesc*, record*, ...)` | loop over `ColumnDesc[0x12]` array elements, look up attribute by name through XmlReader slot `0x30`, convert into `record + offset + i*size`. |
| `0x4F4D0` | `bool IElReader::Initialize(const TableSchemaDesc** descs, short count, void*, bool)` | ElReader slot `0`: stores schema array (+8), count (+0x10), default string (+0x18), flag (+0x20), calls `sub_4F200`. |
| `0x4FC40` | `int IElReader::FindElement(IXmlReader*, wchar_t* name, out, ...)` | ElReader slot `0x08`: `_wcsicmp` against element names, then alias/attribute check (`sub_4F500`). |
| `0x4FD00` | `int IElReader::GetColumnType(...)` | ElReader slot `0x10`; reads column type descriptor via `sub_4F750`. |
| `0x4FDA0`, `0x4FEC0` | `int IElReader::ReadRecord(...)` | ElReader slots `0x18/0x20`: allocate/zero record, read all columns/attributes. |
| `0x4F500` | `bool HandleAlias(IXmlReader*, ...)` | searches for attribute named `L"alias"`, registers `alias:value` via alias map vtable slot `0x10`; required columns fall back on empty alias. |
| `0x4F750`, `0x4F880` | `bool ColumnInfo(...)` | look up `L"type"` / named child column, fill offset/size. |
| `0x4B0E0`, `0x4B160`, `0x4B490` | name lookup / version parser | `_wcsicmp` loops; `0x4B490` parses `L"major.minor"` into two `short`s via `_wtoi`. |
| `0x4ADD0` | `bool ParseBool(wchar_t*)` | `_wcsicmp` against `y/yes/t/true` → `1`, `n/no/f/false` → `0`, else failure. |
| `0x4AFC0` | `bool LooksNumeric(wchar_t*)` | validates digits with at most one `.`. |
| `0x57EB0` | `Record* AssociativeTable::FindByKey(uint64 key)` | vtable slot `0x70` on the reward table; forwards to index at table+`0x18`, index vtable slot `0x18`. |
| `0x58030` | `Iterator* AssociativeTable::CreateIterator()` | vtable slot `0x88`; iterator vtable `0x607C0`, 0x18-byte object (actually allocated 0x18). |
| `0x57AD0`, `0x57B10`, `0x57B20`, `0x57F70` | iterator `Get()`, `Next()`, `IsValid()`, table `ReleaseIterator()` | used by `sub_03280`. |
| `0x5A000`, `0x59790` | `AutoKeyTable::AutoKeyTable()`, `AssociativeTable::AssociativeTable()` | constructors chosen by element flag in `sub_49F70` (`0x59790` for flag byte 0 → reward group). |
| `0x53F60` | `int AlwaysZero()` | trivial stub used in several vtables (slot `0x38/0x40`); QuestTableImpl. |
| `0x56D00` | `BinaryDataFile` ctor | manager slot `0x20` object; unreachable from daemon. |

Daemon-side callers (not library, cited for context): `sub_02CC0` (DataManager::InitInstance), `sub_02F40` (DataManager ctor), `sub_030B0` (load XmlReader + all data), `sub_03280` (reward-group count fix-up), `RankingBoardManager::GetRankingWithTopRanker` `sub_13BB0`, `RankingSeason::GetRewardGroupId` `sub_21690`.

### 2.1 Additional functions visible in the reachable call graph (all in `0x49660..0x5BB40`)

| RVA | Inferred signature | What it does |
|---|---|---|
| `0x49A90` | `bool LoadA(aliasMap*, fileA, fileB, ...)` | calls `sub_4F7780` twice (second time with flag `1`); generic two-file load wrapper; not directly called by daemon |
| `0x49B50` | `bool LoadB(aliasMap*, fileA, fileB, ...)` | same pattern via `sub_4F7990` |
| `0x49C10` | `void LoadC(...)` | forwards to `sub_4F75D0` |
| `0x49C60` | `void ReleaseRecordList(allocator, vector**)` | loops over a vector of table pointers calling vtable slot `0x40`, then frees the vector (heap 1); reached on load failure |
| `0x49D00` | `void DebugPrintf(...)` | `_vsnwprintf_s` + `wprintf(L"{%s} %s\r\n")`; debug-only |
| `0x49E30` | `void Forward(void* iface, ...)` | forwards to `iface->vt[0x18]` |
| `0x49E70` | `ElReader* InitElReader(ElReader*, byte flags)` | installs vtable `0x5F898` |
| `0x49EA0` | `bool ForEachColumn(...)` | walks table descriptors (stride `0xC` qwords) calling `vt[8]`/`vt[0x10]`; used by finalisation |
| `0x4A300`, `0x4A360` | `Heap** GetStaticHeap0/1()` | lazy-init of the two private heaps, `atexit` cleanup |
| `0x4A4A0` | `bool SetHeap(int idx, Heap*)` | stores heap pointer at `0x9FF88+idx*8` |
| `0x4A4C0`, `0x4A500`, `0x4A540` | Heap vtable implementation | `Destroy`, ctor, dtor (`HeapCreate(0,0,0)` / `HeapDestroy`) |
| `0x4A5B0` | `void DestroyVerify(T**)` | installs vtable `0x5FFDA0` before freeing; internal |
| `0x4A890` | `void ClearStringArrays(record*, schema*)` | zeroes owned `wchar_t*` array entries of string columns (0x58-byte column stride) |
| `0x4AB90` | `bool AdjustStringPointers(record*, delta, schema*)` | adds a byte delta to stored string pointers |
| `0x4ADD0` | `bool ParseBool(wchar_t*)` | see §6 |
| `0x4AEC0` | `void TrimWide(wchar_t* dst, int cap, const wchar_t* src)` | trims leading/trailing `iswspace`, NUL-terminates |
| `0x4AFC0` | `bool LooksNumeric(wchar_t*)` | validates `[+-]?digits[.digits]` |
| `0x4B040` | `wchar_t* SplitFirst(wchar_t* s, wchar_t sep, short* out, short cap)` | copies up to separator into `out` |
| `0x4B0E0`, `0x4B160`, `0x4B1D0` | `int FindName(...)` | `_wcsicmp` name lookups over 0x20/0x38/8-byte strided arrays; return `0xFFFF`/`-1` on miss |
| `0x4B230`, `0x4B2D0`, `0x4B380`, `0x4B420` | type-specific name/element lookups | used by the converter switch |
| `0x4B490` | `bool ParseVersion(wchar_t* "maj.min", short* out)` | split at `.`, validate digits, `_wtoi` both halves |
| `0x4B660` | `void* AllocStringBytes(alloc, size)` | allocates `size*2` bytes from heap 1 |
| `0x4B6A0` | `int FormatWide(wchar_t* dst, size, fmt, ...)` | `_vsnwprintf` wrapper with forced NUL |
| `0x4B740` | `bool DecodeStrings(record*, schema*, buf*, int*, byte copyFlag)` | copies/owns all string-array values into a contiguous buffer |
| `0x4BCA0` | `void ClearRecordStrings(record*, schema*)` | frees owned wide strings in a record |
| `0x4C060`, `0x4C130` | record (de)serialisation helpers | used by `sub_4F750`/`sub_4EC130` |
| `0x4C460..0x4DEF0` | numeric parsers / range checks | called from `sub_4EA00` cases 0..4 |
| `0x4ED70`, `0x4EF20` | array readers (required vs optional) | see §5 |
| `0x4F0E0` | `bool MatchDefault(value, columnDesc)` | skips conversion when text equals the column default |
| `0x4F200` | `bool BuildRuntimeSchema(ElReader*)` | allocates name tables from static descriptors |
| `0x4F500` | `bool HandleAlias(...)` | see §5 |
| `0x4F750`, `0x4F880`, `0x4F980`, `0x4FAE0`, `0x4FC40..0x4FEC0` | ElReader public slots | see §3.3 |
| `0x50050` | `int WideCompareI(wchar_t*, wchar_t*, int n)` | `towupper` loop, returns 0/1/−1 (custom case-insensitive compare) |

Functions `0x53450..0x5BB40` belong to QuestTableImpl, BinaryDataFile, AssociativeTable and AutoKeyTable; the reachable subset is described in §7.

## 3. Data structures

### 3.1 Daemon `DataManager` (allocated `0x3B0` bytes by `sub_02CC0` via memory-manager vtable slot `0x18`)

| Off | Type | Meaning |
|---|---|---|
| `+0x08` | `IDataReader*` | library manager object (from `0x49660`) |
| `+0x10` | `IAliasMap*` | alias map (manager slot `0x10`) |
| `+0x18` | `IElReader*` | element reader (manager slot `0x00`) |
| `+0x20 .. +0x1A0` | `TableHandle tables[4]` | each `0x60` bytes; only index 2 (`+0xE0`) is ever dereferenced by app code |
| `+0x1A0` | `int` | table count = `4` |
| `+0x1A4` | `wchar_t[0x104]` | data-path buffer, initialised with `L"%s"` |

`TableHandle` (0x60 bytes, see `sub_030B0` loop `rbx += 0x60`): first qword is the `ITable*` object pointer, or the null-table singleton at `0x9F348` if load produced nothing.

### 3.2 `IDataReader` (size 8: vptr only) — vtable `0x5F8B0`

| Slot | Function | Note |
|---|---|---|
| `+0x00` | `0x49770` CreateElReader | |
| `+0x08` | `0x49D90` DestroyElReader | |
| `+0x10` | `0x497C0` CreateAliasMap | |
| `+0x18` | `0x49DE0` DestroyAliasMap | |
| `+0x20` | `0x49810` CreateBinaryDataFile | unused |
| `+0x28` | `0x49860` DestroyBinaryDataFile | unused |
| `+0x30` | `0x498B0` LoadXml | |
| `+0x38` | `0x49F70` LoadTables (internal) | |
| `+0x40` | `0x4A450` Finalize | |

### 3.3 `IElReader` (size `0x28`) — vtable `0x5FDA0`

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | |
| `+0x08` | `const TableSchemaDesc**` | array of 4 schema descriptors (`0x9E390`) |
| `+0x10` | `short` | descriptor count (4) |
| `+0x18` | `wchar_t*` | default string (usually `L""` at `0x602098`) |
| `+0x20` | `byte` | flag passed as `1` from `sub_030B0` |

### 3.4 Static table schema descriptor (example: `rankingrewardgroup` at `0x69760`)

| Off | Type | Value for reward group | Meaning |
|---|---|---|---|
| `+0x00..0x6F` | `ElementDesc[2]` | `table`, `record` | element definitions (0x38 bytes each) |
| `+0x70` | `wchar_t*` | `L"rankingrewardgroup"` | alias / table type |
| `+0x78` | `int` | `2` | type id (UNVERIFIED interpretation) |
| `+0x7C` | `int` | `5` | data version; `--version` prints words at `+0xA`/`+0xC`, i.e. `0.5` |
| `+0x80` | `void*` | `0x69760` | pointer to own element array |
| `+0x88` | `int` | `2` | element count |
| `+0x90` | `int` | `0` | flags; byte at `+0x90` selects `AssociativeTable` (0) vs `AutoKeyTable` (1) in `sub_49F70` |
| `+0x98` | `int64` | `0x0000100600000000` | packed flags/initial size |

Other descriptors: `rankingreward` at `0x694E0` (alias `L"rankingreward"`, flag byte `1` → AutoKeyTable), `season-contents` at `0x693F0` (alias `L"season-contents"`, flag byte `1`), entry 0 is null. All four are pointed to by the global array at `0x9E390`.

`ElementDesc` (0x38 bytes): `+0x00` name (`L"table"` at `0x80AB8`, `L"record"` at `0x80AA8`), `+0x08` flags, `+0x10` pointer to column array, `+0x18` `short` column count, `+0x1A` `short` record-size hint, rest zero.

`ColumnDesc` (0x58 bytes; example array at `0x69530..0x69740`):

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | `wchar_t*` | attribute name (e.g. `L"reward-group-id"`) |
| `+0x08` | `void*` | auxiliary data (indexed aliases / handler / default) |
| `+0x10` | `u8` | conversion type id (see §6) |
| `+0x11` | `u8` | flags (bit 0 = required) |
| `+0x12` | `u8` | array element count (20 for the -N attributes) |
| `+0x13` | `u8` | minimum count |
| `+0x20/+0x28` | `int64` | min / max allowed numeric value |
| `+0x48` | `u16` | byte offset inside record |
| `+0x4A` | `u16` | byte size of one array element |

### 3.5 `RankingRewardGroup` record (size `0x158`, vptr at `+0`)

Derived from the six `ColumnDesc`s at `0x69530`, `0x69588`, `0x695E0`, `0x69638`, `0x69690`, `0x696E8` and confirmed by `sub_03280`/`sub_13BB0` assembly:

| Off | Type | XML attribute(s) | Notes |
|---|---|---|---|
| `+0x08` | `int16` | `reward-group-id` | key; min −32768, max 32767; required |
| `+0x10` | `int32[20]` | `reward-group-top-1..20` | **top** rank bound for each tier; range 0..100000 |
| `+0x60` | `int32[20]` | `reward-group-bottom-1..20` | **bottom** rank bound for each tier; range 0..100000 |
| `+0xB0` | `wchar_t*[20]` | `reward-data-1..20` | 20 pointers to NUL-terminated wide strings |
| `+0x150` | `int8` | `reward-group-count` | not in XML; recomputed by `sub_03280` |
| `+0x151` | `int8` | `reward-data-count` | not in XML; computed during load |

The arrays are filled positionally: `reward-data-N` → index `N-1`, `reward-group-top-N` → index `N-1`, `reward-group-bottom-N` → index `N-1`. Missing indices leave the slot zero (value arrays) or null (string pointers), subject to `UNVERIFIED: exact handling of gaps in the -N sequence`.

### 3.6 `AssociativeTable` (size ~`0x70`, vtable `0x608E0`)

From `sub_59790`, `sub_57BC0`, `sub_57DF0`: `+0x00` vptr, `+0x10` key tree, `+0x18` lookup index object, `+0x20` state, `+0x28` map, `+0x30` key buffer, `+0x38` key-buffer count, `+0x40` flags, `+0x48` key array (16-byte entries: key at `+8`), `+0x50` number of keys, `+0x58` data buffer, `+0x60` data count, `+0x68/+0x6C` statistics. Slot `0x70` = `sub_57EB0` (forward to index vtable slot `0x18`), slot `0x88` = `sub_58030` (iterator), slot `0x90` = `sub_57F70` (release iterator).

`Iterator` (vtable `0x607C0`, allocated `0x18`): `+0x00` vptr, `+0x08` pointer to `(key, record)` qword pairs, `+0x10` current index, `+0x14` count. Slots: `0x00` = `sub_57AD0` (returns `pairs[index*2+1]`), `0x08` = `sub_57B10` (index++), `0x10` = `sub_57B20` (`0 <= index < count`).

`AutoKeyTable` (vtable `0x60A60`) is the auto-increment-key sibling; not used for the reward table.

### 3.7 XmlReader_sv64.dll interface

`CreateXmlReader` (DLL export, RVA `0x9F70`) allocates 0x18 bytes and installs vtable at DLL RVA `0x1B9E58` with 11 slots. `DestroyXmlReader` (RVA `0x9FB0`). Slot `0` (`sub_092F0`) is called as `init(0,0,0)` by `sub_030B0`.

Slots invoked by ElReaderImpl on the reader object it is handed (`param_2` in the pseudo-C). `UNVERIFIED: whether that object is the top-level XmlReader from `CreateXmlReader` or a nested element/attribute reader returned by one of its slots` — the decompiler gives both the same pointer type, and the top-level DLL vtable slot `0x18` is a flag setter, which does not match the way ElReader uses slot `0x18`; the nested-reader interpretation is therefore more likely.

| Slot | Observed use in datareader (type/intent inferred from the call site) |
|---|---|
| `0x18` | return value is dereferenced as a `wchar_t*` element/attribute name and compared with `_wcsicmp` (`sub_4FC40`, `sub_4FD00`, `sub_4FDA0`, `sub_4FEC0`) |
| `0x20` | returns an int/pointer used as current-file or attribute count during load (`sub_49F70`) |
| `0x28` | child/attribute count (`int`) in `sub_4E1F0`, `sub_4E750` |
| `0x30` | attribute value lookup: `(reader, id_or_index, wchar_t* name)` → `wchar_t*` (`sub_4ED70`, `sub_4EF20`); null when absent |
| `0x38` | child at index (`IXmlReader*`) in `sub_4E750`, `sub_4E7F0` |
| `0x48` | attribute name at index (`wchar_t*`) in `sub_4E1F0`, `sub_4E450` |
| `0x58` | returns a sub-reader used for attribute values (`sub_4ED70`) |
| `0x88`, `0x98` | attribute/text readers used by `sub_4E1F0`, `sub_4E8E0` |

The DLL itself imports `FindFirstFileW`/`FindNextFileW`/`FindClose` (functions `0x86D0`, `0x89E0`), so wildcard enumeration lives there, not in the exe.

### 3.8 XmlReader object and DLL vtable (for reference)

`CreateXmlReader` allocates `0x18` bytes: `+0x00` vptr (= DLL `.rdata:0x1B9E58`), `+0x08` pointer to the current document/node (default `data_001E1D18`), `+0x10` byte "in use", `+0x11` byte "valid". The 11 vtable slots are:

| Slot | DLL RVA | Observed behaviour |
|---|---|---|
| `0x00` | `0x92F0` | init: sets `+8` from argument, `+0x10/+0x11` flags; called with `(0,0,0)` |
| `0x08` | `0x93E0` | reset/close document |
| `0x10` | `0x9410` | aliases `0x93E0` (same code fragment) |
| `0x18` | `0x9320` | flag setter (writes `+0x11`), *not* a name getter — see the nested-reader caveat in §3.7; exact signature `UNVERIFIED` |
| `0x20` | `0x91F0` | returns `+8` (current document pointer) |
| `0x28` | `0x9920` | open/load file from path (`wchar_t*`) — large routine with `_wfullpath`, `_wsplitpath_s` |
| `0x30` | `0x9620` | attribute lookup by name (validates the "XLMXBOLS" magic and version 3 in the 0x50-byte header of the document object) |
| `0x38` | `0x9430` | wildcard enumeration / file search (`FindFirstFileW`) |
| `0x40` | `0x98E0` | destroy a sub-object |
| `0x48` | `0x9200` | allocate a 0x20-byte sub-reader |
| `0x50` | `0x9E80` | validate a 0x50-byte header block against magic `0x424c534f42584d4c` ("LXMXBOLS" bytes) and version 3 |
| `0x58` | `0x9E10` | same validation variant |

`UNVERIFIED: the exact mapping between the eleven DLL slots and the higher-numbered slots (0x88/0x98) used by ElReaderImpl` — those are likely methods of a nested attribute-reader object returned by slot `0x48`, not of the top-level XmlReader.

### 3.9 Runtime schema built by `sub_4F200`

`sub_4F200` converts each static `ElementDesc`/`ColumnDesc` into runtime objects:

* for each element of the descriptor (stride `0x38`), it allocates a column-array object if `element+0x18` (count) is nonzero;
* for each column (stride `0x58`) it copies the type byte (`column+0x10`), the name pointer (`column+0x00`), min/max (`+0x20/+0x28`), offset (`+0x48`) and element size (`+0x4A`);
* the resulting per-element object is stored in the ElReader's schema array (`ElReader+8`), which is later queried by `sub_4B160` (case-insensitive element-name → index) and `sub_4B0E0` (column-name → index).

The runtime column objects have vtables whose slot `0x10` returns the column name (called in `sub_498B0` at `DataReaderImpl.cpp:138`), slot `0x28` returns the column count, slots `0x38/0x48` return name/value strings — consistent with the "XColumn" interface used throughout ElReaderImpl.

## 4. Externally visible behaviour

* Required library version string: `L"32"` (storage at `0x69C00`). Mismatch log (verbatim):
  `L"[datamanager], InitInstance, datareader version invalid, loaded:%s, required:%s"`, file `L"DataManager.cpp"`, line `0x79`.
* Library setup failure: `L"[datamanager], InitInstance, datareader setup failed"` (line `0x81`); creation failure: `L"[datamanager], InitInstance, datareader creation failed"` (line `0x8A`); alias/ElReader failure: `L"[datamanager], InitInstance, aliasmap & elreader creation failed"` (line `0x96`).
* XML reader failures (all file `L"DataManager.cpp"`): `L"failed to load xml reader library., module:%s"` (line `0x106`), `L"failed to initialize xml reader., module:%s"` (line `0x10F`); the `%s` argument is `L"XmlReader_sv64.dll"`.
* Library-internal diagnostics reach the daemon through the callback installed at `0x6A0B8` slot 0 (`sub_02C40` → `sub_02B90`), which emits `LogWrite(level, ..., L"[datareader], %s", formatted_message)`. Level mapping in `sub_02C40`: library level `0 → LogWrite(2,...)`, `1 → LogWrite(1,...)`, `2 → LogWrite(0,...)`. Exact library-side message strings are passed as varargs and were not recovered — `UNVERIFIED: the individual "[datareader], ..." payloads`.
* File pattern: `L"RankingRewardGroupData*.xml"` (RVA `0x69E60`); data directory from daemon config (path built into `DataManager+0x1A4`). Only the live data file `RankingRewardGroupData.xml` is present in `D:\service\RankingDaemon\data\` (8655 bytes). Multiple matching files are enumerated by the DLL; merge/override order is `UNVERIFIED`.
* Table type/alias strings: `L"rankingrewardgroup"` (`0x80AC8`, table type and `u_`-prefixed DataManager alias), `L"rankingreward"` (`0x81450`), `L"season-contents"` (`0x82AE0`), element names `L"table"` (`0x80AB8`) and `L"record"` (`0x80AA8`). The attribute name `L"alias"` (`0x5FAE0`), `L"type"` (`0x5FB08`) and `L"version"` (`0x5FAF8`) are used for schema/attribute lookup. There are **no** `L"release-module"` / `L"release-side"` literals anywhere in the exe, so those two XML attributes cannot be name-checked by this build; they are almost certainly ignored (`UNVERIFIED: whether the XmlReader DLL filters on them`).
* Version attribute: the library reads `version` via the `0x1B`-type converter (`sub_4B490` splits `L"0.6"` into two decimal shorts with `_wtoi` after validating digits and one `.`). The compiled-in descriptor word pair would print `data rankingrewardgroup 0.5` in `sub_157F0` (`L"data %s %d.%d\n"`), while the live file declares `version="0.6"`; the daemon still loads successfully, so the comparison is not a simple equality on that field. Exact comparison/logic is `UNVERIFIED`.
* Record attribute names present in the binary (all wide strings at `0x809C8..0x81450`): `reward-data-count`, `reward-group-count`, `reward-data`, `reward-group-bottom`, `reward-group-top`, `reward-group-id`, indexed names `reward-group-top-1..20`, `reward-group-bottom-1..20`, `reward-data-1..20`. Attribute lookup uses `_wcsicmp` throughout (`sub_4B0E0`, `sub_4B160`, `sub_4B1D0`, `sub_4B230`, `sub_4B2D0`, `sub_4B380`) — i.e. **case-insensitive**.
* No files are written and no network traffic is produced by this library on the load path.

### 4.1 Concrete input and output for the live installation

The live file `D:\service\RankingDaemon\data\RankingRewardGroupData.xml` (read-only inspection) starts with:

```xml
<?xml version="1.0" encoding="utf-8"?>
<table release-module="ItemData" release-side="ranking" type="RankingRewardGroup" version="0.6">
  <record reward-data-1="duel_solo_season_01_reward_01" ... reward-data-12="duel_solo_season_01_reward_12"
          reward-group-bottom-1="1" ... reward-group-bottom-12="500"
          reward-group-id="1"
          reward-group-top-1="1" ... reward-group-top-12="401"/>
  ...
</table>
```

Observed structure: a single `<table>` element with four attributes, followed by one `<record>` per reward group; each record carries 12–20 `reward-data-N` string attributes, the matching `reward-group-top-N`/`reward-group-bottom-N` numeric pairs, and one `reward-group-id`. Examples: group `1` → `duel_solo_season_01_reward_01..12`, groups `2`/`3001`/`3002`/`4001` use 20 entries. Attribute order within `<record>` is alphabetical by name (`reward-data-1`, `reward-data-10`, `reward-data-11`, …), but that is a property of the file, not of the loader.

Resulting in-memory record for group `1`:

```
+0x00  vtable (ITableRecord)
+0x08  (int16)1                       // reward-group-id
+0x10  {1,2,3,4,6,11,21,51,101,201,301,401,0,...}    // reward-group-top-1..20
+0x60  {1,2,3,5,10,20,50,100,200,300,400,500,0,...}  // reward-group-bottom-1..20
+0xB0  {L"duel_solo_season_01_reward_01", ..., L"duel_solo_season_01_reward_12", null,...}
+0x150 (int8)12                       // reward-group-count, recomputed by sub_03280
+0x151 (int8)12                       // reward-data-count (computed; exact rule UNVERIFIED)
```

Range check used at runtime: tier `i` covers rank `r` iff `top[i] <= r <= bottom[i]` (`sub_13BB0`, assembly `13FD9..13FE2`); note the strict/non-strict mix: the lower comparison jumps when `top[i] > r`, the upper one when `bottom[i] < r`, so both bounds are **inclusive**.

## 5. Algorithms

### `DataManager::InitInstance` (`sub_02CC0`)

```
if (g_dm != 0) return g_dm;
bind entry points: 0x49630/0x49640/0x49650/0x49660/0x496B0
if (_wcsicmp(L"32", GetInterfaceVersion()) != 0):
    LogWrite(0, "DataManager.cpp", 0x79, "…datareader version invalid…", loaded, L"32");
    clear pointers; return 0
if (!Setup(param_1, &log_vtable_0x9F340, 0, 0)) { log 0x81; clear; return 0 }
reader = CreateDataReader()
if (!reader) { log 0x8A; Cleanup(); clear; return 0 }
aliasMap = reader->vt[0x10]()      // CreateAliasMap
elReader = reader->vt[0x00]()      // CreateElReader
if (!aliasMap || !elReader):
    log 0x96; release both; DestroyDataReader(&reader); Cleanup(); clear; return 0
dm = (DataManager*)memoryManager->vt[0x18](mm, 0x3B0, "DataManager.cpp", 0x9E)
return DataManager_ctor(dm, reader, aliasMap, elReader)   // sub_02F40
```

### `DataManager` ctor (`sub_02F40`)

Stores the three interface pointers at `+8/+0x10/+0x18`, sets `g_dm`, zeroes all table handles, sets `tableCount=4`, copies path into `+0x1A4`, then initialises handle 2 (`+0xE0`) with alias `u_rankingrewardgroup` (global pointer `0x697D0`), pattern `RankingRewardGroupData*.xml`, buffer pointer `+0x1A4`, flags zero.

### `DataManager::LoadData` (`sub_030B0`)

```
h = LoadLibraryW(L"XmlReader_sv64.dll"); if (!h) { log 0x106; return false }
CreateXmlReader = GetProcAddress(h,"CreateXmlReader"); DestroyXmlReader = ...
xml = CreateXmlReader(); if (!xml->vt[0](xml,0,0,0)) { log 0x10F; Destroy; FreeLibrary; return false }
if (!elReader->vt[0](elReader, &descriptors_0x9E390, 4, 0, 1)) goto fail
if (!reader->vt[0x30](reader, xml, elReader, &dm->tables[0], 4, aliasMap, 1, 0)) goto fail
if (!reader->vt[0x40](reader, xml, elReader, &dm->tables[0], 4, aliasMap, /*7 args*/ ...)) goto fail
for (i = 0; i < 4; i++):
    if (dm->tables[i].object == 0) dm->tables[i].object = default_null_table_0x9F348;
FixupRewardGroups(); DestroyXmlReader(xml); FreeLibrary(h); return true
```

### `FixupRewardGroups` (`sub_03280`)

```
t = dm->tables[2].object                // +0xE0
it = t->vt[0x88](t)                     // CreateIterator
while (it && it->vt[0x10](it)):         // IsValid
    rec = it->vt[0](it)                 // Get
    if (rec):
        for (i = 0; i < 20; i++):
            top = *(int*)(rec + 0x10 + 4*i)
            bot = *(int*)(rec + 0x60 + 4*i)
            if (top > 0 && top <= bot): *(byte*)(rec + 0x150) += 1
    it->vt[8](it)                       // Next
if (it) t->vt[0x90](t, it)              // ReleaseIterator
```
Note the loop bound is the literal `20` (`cVar3 < 0x14`) in the disassembly, not the computed `reward-data-count`.

### `IDataReader::LoadXml` (`sub_498B0`)

```
if (tableArray == 0) return false
if (!this->vt[0x38](this, xmlReader, tableArray, count)) return false
for (i = 0; i < count; i++):
    h = &tableArray[i]
    if (h->schema && h->elements && h->columns):
        for each column of h->elements[0]:
            name = column->vt[0x10]()             // e.g. L"version"
            ElReader_ReadAttr(elReader, name, &versionColumnDesc, out, aliasMap, 0)
        h->elements[0]->vt[0x10](h->elements[0], xmlReader, elReader, h->elements)
if (finish) aliasMap->vt[0x28]()                  // "commit aliases" (UNVERIFIED)
return true
```

### `LoadTables` (`sub_49F70`)

For each table handle with a schema: allocate a 0x1000-byte scratch buffer; for each element, choose `AssociativeTable` (element flag byte 0, alloc 0x70, ctor `0x59790`) or `AutoKeyTable` (flag nonzero, alloc 0x58, ctor `0x5A000`); call table slot `0x60` with the key column name and slot `0x78` with a flag; open each matching file via XmlReader slot `0x20`, iterate attributes (slots `0x00/0x08/0x10/0x18`) and feed them through the alias map; build one record per `<record>` by calling ElReader slot `0x00`; insert record into the table keyed by `reward-group-id`. Errors free the partially built table and fail the whole load.

### ElReader attribute walk

`ElReader::Initialize` (`0x4F4D0`) stores the descriptor array and calls `sub_4F200`, which walks each `ElementDesc` and each `ColumnDesc`, allocating per-column name/index structures (note the 0x58-byte column stride and the 0x20-byte name stride in `sub_4ED70`).

`ElReader::FindElement` (`0x4FC40`):
```
if (!schema) return -1
name = xml->vt[0x18](xml)
idx = lookup_name_case_insensitive(schema->elements, name)   // _wcsicmp
if (idx < 0) return -1
if (!HandleAlias(xml, col, idx, out, aliasMap)) return -1
return idx
```
`HandleAlias` (`0x4F500`) looks for an attribute literally named `L"alias"`; if present with a value, it formats `L"%s:%s"` and registers it in the alias map (`aliasMap->vt[0x10]`). If the element's alias flag is set and no alias is found, the element is rejected unless the column is optional.

Value conversion: `sub_4EA00` switches on `ColumnDesc[0x10] - 1`; cases include byte, u16, i32, i64, float, bool, double, char* string, wide-string, wide-string array, version (`sub_4B490`), etc. `sub_4ED70`/`sub_4EF20` loop `i = 0 .. ColumnDesc[0x12]-1`, obtain attribute text via XmlReader slot `0x30` (using the precomputed indexed names such as `reward-group-top-7`), and write to `record + ColumnDesc[0x48] + i*ColumnDesc[0x4A]`. Numeric ranges from `ColumnDesc[0x20]/[0x28]` are enforced before assignment; missing values either fall back to the column default, leave the slot zero, or fail if the column is required.

### Runtime lookup (`RankingBoardManager::GetRankingWithTopRanker`, `sub_13BB0`)

```
rewardGroupId = RankingSeason::GetRewardGroupId(lock, ranking)   // sub_21690: u16 from season+0x118
rec = dm->tables[2].object->vt[0x70](table, rewardGroupId)
if (!rec) { log "no such rewardgroupdata"; fail }
rank = (playerType == 1) ? ctx->rankingPerJob : ctx->ranking   // +0x3C vs +0x38
for (i = 0; i < (signed byte)rec[0x150]; i++):
    if (rec->top[i] <= rank && rank <= rec->bottom[i]):
        rewardIndex = rec->top[i] - 1; if (rewardIndex == 0) rewardIndex = 1
        break
skiplist lookup with key {rewardIndex, ranking, ...}; take top ranker
copy its reward-data name (wchar_t*) into reply at +0x40, cap 0x21 wchar_t
reply->rewardIndex = rewardIndex; reply->rewardDataId = ...
```
The reward-data strings themselves are *not* read out of the reward-group record here; they are carried on the ranking-list nodes and copied by `sub_08E20`. The reward-group record supplies the rank-range → reward-index mapping only.

### `RankingSeason::GetRewardGroupId` (`sub_21690`) — how a ranking maps to a group id

```
groupId = 0
seasonIdx = sub_21E00(lock, ranking)            // find active season by rank
if (seasonIdx != 0):
    lock(criticalSection)
    node = walk skiplist to first node with node->rankingEnd >= seasonIdx
    candidate = (node == treeSentinel || seasonIdx < node->rankingEnd) ? sentinel : node
    season = candidate->seasonObject              // node+0x20
    if (season != null):
        t = time64(nullptr)
        for each reward entry in season->vector<Entry>(at +0x148):
            if (t >= entry->determineTime):
                groupId = (uint16)entry->rewardGroupId     // entry+0x118
    unlock(criticalSection)
return groupId
```

### `AssociativeTable::FindByKey` (`sub_57EB0` → index vtable slot `0x18`)

```
index = table->indexObject             // table+0x18
return index->vt[0x18](index, key)     // returns Record* or null
```
The index is a red-black tree built from the key array at table+`0x48` (16-byte entries: `key` at `+8`, `record` at `+8` of the paired entry). The iterator exposed by the same table walks the *flat* key/data arrays rather than the tree (`sub_57AD0`: `pairs[index*2+1]`).

### `HandleAlias` (`sub_4F500`) — attribute-name aliasing

```
for each column of element (stride 0x58):
    if (_wcsicmp(column->name, L"alias") != 0) continue
    if (column is required and alias value missing) reject
    buffer = 0x1000-byte stack area
    for each column with the "optional-derived" flag:
        AppendAttributeValues(xml, column, buffer, aliasMap, 0)   // sub_4ED70
    aliasValue = ReadAttribute(xml, L"alias")                      // sub_4ED70 + descriptor at 0x5FCE0
    if (aliasValue empty) return column->isOptional
    key = Format(L"%s:%s", ...)
    return aliasMap->vt[0x10](aliasMap, key, aliasValue) != 0
return true
```
`sub_4B0E0`/`sub_4B160` perform the case-insensitive lookups of element/column names; `sub_50050` is an alternative `towupper`-based compare returning −1/0/1.

### `ParseVersion` (`sub_4B490`) and boolean parsing (`sub_4ADD0`)

```
ParseVersion(s, short out[2]):
    split s at first L'.' into two pieces of at most 30 wchar_t (truncating longer)
    both pieces must contain only [0-9] with an optional leading +/- (checked, not necessarily used)
    out[0] = (short)_wtoi(piece1); out[1] = (short)_wtoi(piece2)
    return success

ParseBool(s):
    if _wcsicmp in {L"y",L"yes",L"t",L"true"} -> *out = 1
    else if _wcsicmp in {L"n",L"no",L"f",L"false"} -> *out = 0
    else fail
```

### `Setup` / `Cleanup` (`sub_4A3C0` / `sub_49740`)

```
Setup(appVersion, logInterface = 0x9FF48 default, heap0 = 0, heap1 = 0):
    global_appVersion = appVersion                 // at 0x9E000
    global_log = logInterface                       // at 0x9FF40
    if (!heap0) heap0 = GetStaticHeap0(sub_4A300)
    if (!heap1) heap1 = GetStaticHeap1(sub_4A360)
    SetHeap(0, heap0); SetHeap(1, heap1)
    return true

Cleanup():
    global_log = 0
    SetHeap(0, 0); SetHeap(1, 0)                    // dtor of heap wrapper calls HeapDestroy
```

## 6. Constants, enums, result codes, strings

| Item | Value |
|---|---|
| Required library version | `L"32"`; `GetInterfaceVersion` returns it |
| Data file pattern | `L"RankingRewardGroupData*.xml"` |
| XML reader module | `L"XmlReader_sv64.dll"`; exports `GetInterfaceVersion`, `CreateXmlReader`, `DestroyXmlReader` |
| Table aliases | `u_rankingrewardgroup` (DataManager descriptor ptr text), `rankingrewardgroup`, `rankingreward`, `season-contents`, element names `table`, `record` |
| Column names | `reward-group-id`, `reward-group-top`, `reward-group-bottom`, `reward-data`, `reward-group-count`, `reward-data-count`, indexed `…-1`..`…-20` |
| Schema control attrs | `alias` (`0x5FAE0`), `version` (`0x5FAF8`), `type` (`0x5FB08`) |
| Version parsing | `L"0.6"` in XML; `sub_4B490` → two `short`s; descriptor words print `0.5` |
| Column type ids (raw byte at `ColumnDesc+0x10`; switch case = raw−1) | raw `0x01`=i8, `0x02`=u16 (reward-group-id key), `0x03`=i32 (top/bottom), `0x04`=i64, `0x05`=float, `0x06`=bool, `0x07`=double, `0x08/0x17`=string, `0x0A`=wide-string array (reward-data), `0x1B`=version (`sub_4B490`, switch case `0x1A`), `0x1C`=XML text; remaining ids `UNVERIFIED` |
| Value ranges | `reward-group-id` −32768..32767; `top`/`bottom` 0..100000; counts −128..127 |
| Max indexed attributes | 20 per array |
| Record size | `0x158` bytes |
| Table count | 4; reward-group handle index 2 (`DataManager+0xE0`) |
| Vtables | manager `0x5F8B0`, ElReader `0x5FDA0`, AliasMap `0x60350`, AssocTable `0x608E0`, AutoKeyTable `0x60A60`, iterator `0x607C0`, null table singleton `0x9F348`, log callback `0x6A0B8` |
| Log tag wrapper | `L"[datareader], %s"` |
| `.rdata` crypto tables | `0x62960..0x629A0` round constants; `0x629B0` 0x1000-byte S-box (`sub_47160`); `0x659B0` AES S-box; `0x689B8`, `0x68A08`, `0x68E40`, `0x68EC0` masks/powers; `0x690D4` table used by `sub_3E380`; `0x692F8` ints; `0x698E8..0x69958` config defaults |
| Result convention | boolean methods return 1-byte bool in AL (nonzero = success); pointer-returning methods return null on failure; `FindElement`/`GetColumn` return `-1` (char) or `0xFFFFFFFF` when not found |

## 7. Interfaces used from / provided to other subsystems

**Provided to the daemon (static imports, bound at `0xA0540..0xA0560`):** `0x49630`, `0x49640`, `0x49650`, `0x49660`, `0x496B0` plus the COM-style vtables described in §3. The daemon never links against the XmlReader DLL directly at import level; it loads it dynamically in `sub_030B0`.

**Used from XmlReader_sv64.dll:** slots `0`, `0x18`, `0x20`, `0x28`, `0x30`, `0x38`, `0x48`, `0x58`, `0x88`, `0x98` (see §3.7); file enumeration via the DLL's internal FindFirstFileW/FindNextFileW.

**Provided to the daemon's logging system:** `ILog::Log(level, file, line, fmt, ...)` through vtable `0x6A0B8` slot 0 = `sub_02C40`, which reformats the library's message as `L"[datareader], %s"`.

**Consumed by app code:** only `AssociativeTable::FindByKey` (slot `0x70`) and the iterator methods used once at startup by `sub_03280`. `RankingBoardManager` reads record fields directly by hard-coded offsets (`+0x10`, `+0x60`, `+0x150`) — a reconstruction must preserve those offsets exactly.

**Call graph (reachability evidence):**

```
RankingDaemon::Init
 └─ sub_02CC0  DataManager::InitInstance
     ├─ 0x49630 GetInterfaceVersion
     ├─ 0x49640 Setup -> 0x4A3C0 -> {0x4A300,0x4A360,0x4A4A0}
     └─ 0x49660 CreateDataReader -> mgr vtable 0x5F8B0
         ├─ slot 0x00 -> 0x49770 -> 0x4B720  (ElReader, vtable 0x5FDA0)
         └─ slot 0x10 -> 0x497C0 -> 0x52E50  (AliasMap)
 RankingDaemon::load matching-rule data
 └─ sub_030B0
     ├─ XmlReader_sv64!CreateXmlReader -> slot 0 init
     ├─ ElReader slot 0x00 -> 0x4F4D0 -> 0x4F200 (build runtime schema)
     ├─ mgr slot 0x30 -> 0x498B0
     │   ├─ mgr slot 0x38 -> 0x49F70 -> {0x59790 AssocTable ctor, 0x5A000 AutoKey ctor,
     │   │                             XmlReader slots 0x20/0x28/0x30/..., ElReader 0x4ED70/0x4EF20}
     │   └─ ElReader 0x4ED70 with "version" descriptor (0x5FC20)
     ├─ mgr slot 0x40 -> 0x4A450
     └─ sub_03280 -> AssocTable slot 0x88 iterator, 0x90 release
 Runtime (per score update / ranking request)
 └─ sub_13BB0 -> sub_21690 (season -> rewardGroupId)
                -> AssocTable slot 0x70 -> 0x57EB0 -> index->vt[0x18]
```

Only the nodes shown above are on a path from the two daemon entry points. `0x49810` (create BinaryDataFile) has no path from either.

**Unused by the ranking daemon (reachability checked from `sub_02CC0`/`sub_030B0`):**

* `BinaryDataFile.cpp` (`0x56D20..0x57AD0`) — a separate reader for a proprietary binary table format (creates files, reads headers/`ReadFile`, uses its own 0x58/0x70-byte buffers). The object is only created by `IDataReader::CreateBinaryDataFile` (slot `0x20`), which the daemon never calls; the iterator vtable `0x607C0` happens to be *implemented* in this file and is the only binary-file code reached.
* `AutoKeyTable.cpp` (`0x59A50..0x5BB1C`) — auto-increment key table, chosen when an element's flag byte is nonzero. The reward-group schema uses flag 0, so the reward table is an `AssociativeTable`; `AutoKeyTable` may be instantiated for the other three descriptors inside `LoadTables`, but no app code ever dereferences those handles — effectively unused.
* `QuestTableImpl.cpp` (`0x53450..0x56D00`) — quest/mission-table helpers (`L"mission-step-id"`, `basic-reward`, `fixed-reward`, `optional-reward`) and a no-op stub `0x53F60` present in table vtables; no quest table is loaded by the daemon.
* `AliasImpl.cpp` (`0x500F0..0x52E90`) — alias map/hash-table implementation; **used** at startup (created by manager slot `0x10`, populated through ElReader's `L"alias"` handling, committed by `sub_498B0` via slot `0x28`), but never queried by app code after loading.
* `AssociativeTable.cpp` (`0x57B40..0x599E0`) — **used**: red-black-tree keyed table plus iterator; this is the reward-group table.
* `DataReaderLib_StlMemory.h` (`0x1000..0x12F0`) — custom allocator/ref-counted base used throughout the library; not called directly by app code.

## 8. Open questions / UNVERIFIED

1. `UNVERIFIED: exact version-comparison rule for the <table version="…"> attribute.` The library reads it (`sub_498B0`, `sub_4B490`) and the compiled descriptor prints `0.5` while the file says `0.6`, yet loading succeeds. The comparison may be "greater-or-equal", may use a different descriptor field, or may only warn through the `[datareader]` callback.
2. `UNVERIFIED: release-module / release-side checking.` Those strings do not exist in the exe; the XmlReader DLL might implement generic checking, but no evidence was found.
3. `UNVERIFIED: precise semantics of XmlReader vtable slots 0x20/0x28/0x30/0x48/0x58/0x88/0x98` at the DLL level; only the call patterns from ElReaderImpl were recovered. Slot `0x30` in particular takes `(id_or_index, wchar_t* name)` and returns a string, but the meaning of the integer argument needs deeper DLL reversing.
4. `UNVERIFIED: multi-file merge semantics.` With more than one `RankingRewardGroupData*.xml`, whether later files overwrite duplicate `reward-group-id` keys or the first wins is not established. Only one file exists in the live installation.
5. `UNVERIFIED: missing/gapped -N attributes.` Whether `reward-data-7` without `reward-data-6` leaves a null pointer and how `reward-data-count` is computed in that case.
6. `UNVERIFIED: meaning of packed descriptor fields +0x78/+0x98` and of ElReader object flag +0x20; the observed values are recorded verbatim in §3.
7. `UNVERIFIED: individual library log payloads` passed to `L"[datareader], %s"`; only the daemon-side wrapper is certain.
8. `UNVERIFIED: whether `AutoKeyTable` instances for the other two non-null descriptors are actually populated;` no app code touches those handles.
9. The reward-data strings used in replies come from ranking-list nodes (`sub_08E20`), not from the reward-group record; whether the library's `reward-data-N` values are consumed anywhere else in the daemon is `UNVERIFIED` (no references to those field offsets outside the loader were found).
10. `UNVERIFIED: precise meaning of the `type` attribute (`L"RankingRewardGroup"` in the file) and of descriptor field `+0x78 = 2`.` The schema descriptor's alias string is `rankingrewardgroup` (all lower-case), and lookups use `_wcsicmp`, but the exact point where the XML `type` value is matched against the descriptor alias was not isolated.
11. `UNVERIFIED: whether the library ever uses `FindNextFileW` ordering or sorts matching files.` The DLL imports it; only one file exists in the live installation.
12. `UNVERIFIED: the `reward-data-count` computation.` It is not present as an XML attribute; `sub_03280` recomputes only `reward-group-count` at `+0x150`, while `+0x151` is written somewhere in the load path that was not pinned to a specific RVA.
13. `UNVERIFIED: identity of the DES/SEED-like crypto algorithm behind `sub_47160`.` The 0x1000-byte table at `0x629B0` and the 16-byte constants at `0x62960..0x629A0` strongly suggest a SEED-style cipher, but no symbol names or self-identifying strings survive; only the copy of the table into a 0x5C-byte+ context is certain. This does not affect the datareader reconstruction.

## 9. Reconstruction checklist

1. Implement `GetInterfaceVersion() -> L"32"`, `Setup`, `Cleanup`, `CreateDataReader`, `DestroyDataReader` with the five RVAs and globals described in §2.
2. Reproduce `DataManager` layout (`+0x08/+0x10/+0x18` interfaces, `+0x20` 4×0x60 handles, `+0x1A0` count = 4, `+0x1A4` path, `+0xE0` = reward table handle).
3. Implement schema descriptors for the four table types; for `rankingrewardgroup` use alias `rankingrewardgroup`, element names `table`/`record`, flag 0 → keyed table, and the six columns with exact types, counts 1/20/20/20/1/1 and offsets 8/0x10/0x60/0xB0/0x150/0x151.
4. Implement the XmlReader wrapper: initialise with `(0,0,0)`; enumerate `RankingRewardGroupData*.xml` in the data directory; for each file walk `<table>` then `<record>` children; match element and attribute names with case-insensitive wide comparison; map `reward-group-id`, `reward-group-top-N`, `reward-group-bottom-N`, `reward-data-N`.
5. Convert values: `reward-group-id` → signed 16-bit; `top`/`bottom` → signed 32-bit with range 0..100000; `reward-data-N` → owned NUL-terminated `wchar_t*`; ignore `reward-group-count`/`reward-data-count` from XML (recompute).
6. Build an `AssociativeTable` keyed by `reward-group-id` with `FindByKey(u16)`, an iterator API, and a null-table fallback object.
7. Run the exact post-load fix-up from `sub_03280`: for `i=0..19`, increment `rewardGroupCount` iff `top[i] > 0 && top[i] <= bottom[i]`.
8. Expose the table through `DataManager+0xE0` so `RankingBoardManager::GetRankingWithTopRanker` can call slot `0x70` and read `+0x10`, `+0x60`, `+0x150` directly.
9. Emit the verbatim log strings from §4 with the same file/line values where the daemon's diagnostics depend on them; route library diagnostics through `L"[datareader], %s"`.
10. Do **not** recreate the crypto tables in §6 unless the rest of the reconstructed binary needs the crypto library; they are referenced only by `Crypto.cpp`, not by the datareader path.
