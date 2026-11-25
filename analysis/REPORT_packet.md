# REPORT Packet core (BloodLib): PacketUtil / FragmentPacket / PacketBufferHandler / Packet / Session send helpers

## 1. Summary

This report covers the byte-level wire protocol and the object model that produces/consumes it. All
facts below come from the Ghidra pseudo-C in `decomp\` plus assembly checked with `showfn.py`
(RVAs are hexadecimal, image base `0x7ff6bf9a0000`).

Key results:

* The TCP byte stream is a sequence of packets starting with a **little-endian u16 length** that
  **includes the length word itself**. The body begins immediately with the format-driven fields;
  the first field is the command (`h` = u16), the second is usually a result/other u16 (`h`) or a
  u32 (`i`) for large, splitter-built replies. There is **no checksum, no flag word, no sequence
  number and no encryption marker in this header**. (Encryption is a separate, per-buffer transform,
  see `sub_36490`.)
* Maximum packet size on the wire is **4000 bytes** (`0xfa0`) including the length word; the usable
  body is 3998 bytes (`0xf9e`). Receive buffers are 4008 bytes (`0xfa8`) with data at `SessionBuffer+0x4c`.
* The field engine (`sub_35CC0` / `sub_36050`, already established) is driven by a *format cursor*
  object (vtable `PTR_FUN_7ff6bfa02870`) that keeps the current format string and an index into it.
  `Packet_ComposeFields()` composes N fields starting at `CurrentFormat()`.
* A repeat (`C ... ;`) is **not** interpreted by the field engine itself. The caller writes a u16
  zero placeholder with `PacketUtil_BeginRepeat()`, composes each element manually, increments the
  placeholder, and calls `PacketUtil_EndRepeat()` which pops the state and skips the cursor past the
  matching `;`. Nesting depth is limited to 3 (`depth > 2` is rejected).
* Large packets are split automatically whenever the packet appends a new 4000-byte buffer
  (`FragmentPacketSplitter::AddBuffer`, `sub_022A0`). Each fragment gets an 8-byte header
  `[u16 size][u16 cmd][u32 total/flag]`; the flag is `>0` total payload on the first fragment,
  `0xFFFFFFFF` (`MORE_DATA`) on middle fragments and `0` (`END_DATA`) on the last one.
  Reassembly (`sub_25D0`, `sub_2EE20`) strips those 6 bytes from every fragment and concatenates
  the remainder.
* `TrustedPacketBufferHandler` (`sub_349B0`) accepts a length of 2..4000 and requires that the
  announced length fits in the bytes available; it then hands a pointer to the raw buffer to the
  packet handler.
* `Session_SendFmt(session, "hh", 3, 5)` composes a 6-byte reply: `cmd=3`, `code=5`.
  `Session_SendFmt` is a thin varargs forwarder to `Session_SendPacket` (sub_2E0F0), which allocates
  a buffer, composes the **entire** remaining format (`fieldCount = -1`), encrypts via `sub_36490`
  and queues it via `sub_2E4E0` under the session critical section. `Session_SendPacketPtr`
  (sub_2E090) does the queueing only, for already-built packets.

One correction to the briefing's format table: both `sub_35CC0` and `sub_36050` also accept the
character **`u`** in the u16 case (`case 'C','E','U','h','u'`: 2 bytes). This alias was not in the
pre-verified table; it is visible in the decompiled switch and in the jump table.

---

## 2. Functions

RVA | inferred C++ signature | purpose
--- | --- | ---
`02110` | `void Format::SetFormat(const char* fmt, int startIndex)` | sets fmt ptr (+8), strlen (+0x10), cursor (+0x14); asserts `startIndex < strlen(fmt)` and `fmt != 0`. Called as `SetFormat(fmt,2)` to skip the 6-byte header fields.
`02200` | `void Format::AddIndex(int n)` | `index += n` (top level)
`02210` | `void Format::SubIndex(int n)` | `index -= n` (top level)
`02220` | `const char* Format::GetFormatEnd()` | `fmt + index`
`02230` | `int Format::GetIndex()` | returns `index`
`02240` | `void Format::Reset()` | `index=0`, `repeatDepth=-1`, `subFmtTop=-1`
`02260` | `void Format::AddSubIndex(int n)` | if `subFmtTop<0` `index+=n` else `subfmt[top].index+=n`
`02280` | `void Format::SubSubIndex(int n)` | same, subtract
`022A0` | `bool FragmentPacketSplitter::AddBuffer(void* oldHeader, uint16_t* newHeader)` | writes fragment header (cmd + 0xFFFFFFFF), patches total
`023C0` | `bool FragmentPacketSplitter::Finalize(uint16_t* lastHeader)` | adds last payload to total, marks last fragment `0`
`02430` | `void FragmentPacketSplitter::Clear()` | clears first/last flag pointers
`02440` | `PacketComposer* PacketComposer::ctor(uint16_t cmd, const char* fmt, ...)` | builds splitter at +0x28 and format cursor at +0x48
`024F0` | `FragmentPacketConcatenater* ~Concatenater()` (slot 4) | frees +0x18 buffer, sets vtable `2c5b0`
`02540` | same destructor variant | as above, no return value
`02590` | `void Concatenater::Reset()` (slot 0) | zero write ptr/size, call subobj slot0, clear cmd/total
`025D0` | `bool Session::AddFragment(Concatenater* c, PacketBuffer* p, bool* complete)` | fragment dispatch, END/MORE/FIRST cases
`02770` | `bool Concatenater::CloneFrom(Concatenater* src)` | calls `Clone()`, copies cmd (+0x60) and total (+0x64)
`02810` | `int Concatenater::HeaderBytes(const uint16_t* hdr, int len)` (slot 5) | validates cmd, initialises total, returns 6 or -1
`02860` | `int Concatenater::GetInitialSize()` (slot 1) | returns `0x68` (104)
`02870` | `Concatenater* Concatenater::Create(Concatenater* p)` | initialises vtable `PTR_FUN_028c8`
`02900` | `void Concatenater::Destroy()` (slot 3) | tail-calls vtable slot 4 (destructor)
`2EE00` | `void PacketUtil::Reset()` | clears +0x28/+0x30 qwords
`02F090` | `void ...()` | tail-jmp to crash helper `sub_2FFB0`
`02110`(h) | (see above; declared in `PacketUtil.h`)
`2C140` | `uint8_t* Packet_GetEnd(Packet* p)` | `writePtr + *(u16*)writePtr`
`2C160` | `void Packet_ReleaseThunk(Packet*)` | jmp Packet_Release
`2C170` | `void Packet_Release(Packet** pp)` | releases all chained buffers via RefCnt and vtable slot 1
`2C300` | `uint8_t* Packet_BeginAppend(Packet* p)` | new buffer from TLS pool, size=2, calls splitter AddBuffer; returns new end
`2C3A0` | `uint8_t* Packet_AppendAndCompose(Packet* p, FormatCursor* f)` | BeginAppend then cursor slot 4 (adjust counts)
`2C460` | `uint16_t Packet_ComposeAtV(Packet* p, FormatCursor* f, int fieldCount, va_list* ap)` | compose `fieldCount` fields from cursor, then advance cursor
`2C560` | `uint16_t Packet_ComposeAt(Packet* p, FormatCursor* f, int fieldCount, ...)` | varargs wrapper of `2C460`
`2C660` | `void Packet_AddBytes(Packet* p, const void* src, uint16_t len)` | raw memmove + size increment
`2C730` | `void Packet_Advance(Packet* p, int16_t n)` | `size += n` with overflow assert
`2C7D0` | `short Packet_Decompose(Packet* p, const char* fmt, ...)` | decompose body (`size-2` bytes); returns bytes consumed
`2C870` | `Session* Session::ctor()` | vtable `PTR_FUN_2bfb0`, critical section, initial state
`2C970` | `void Session::Reset()` | forwards to `sub_2CB30`
`2DE00` | `bool Session::ProcessRecv(Session* s)` | loop over complete packets in recv buffer, dispatch to channel handler
`2E0F0` | `void Session_SendPacket(Session* s, const char* fmt, va_list* ap)` | compose, encrypt, enqueue
`2E010` | `PacketBuffer* Session_GetPacketForSend(Session* s)` | returns +0xc0 buffer with AddRef if usable
`2E060` | `void Session_SendFmt(Session* s, const char* fmt, ...)` | varargs forwarder
`2E090` | `void Session_SendPacketPtr(Session* s, PacketComposer* p)` | encrypt chain (+0x10), enqueue
`2E290` | `bool Session_SetConcatenater(Session* s, Concatenater* c)` | clone c into s+0xf0
`2E3D0` | `void ...(Object* o)` | notify one of 24 global objects (port array)
`2E4E0` | `bool Session_Enqueue(Session* s, PacketBuffer** list)` | check connected, build IO context, AsyncSend
`2E5E0` | `void PacketUtil::Reset()` (vtable `2c570` slot 0) | `[+0x34]=-1`, qword `[+0x14]=0`
`2E5F0` | `void PacketUtil::SkipRepeatBlock()` | skip current `C ... ;` in top-level fmt
`2E6F0` | `void PacketUtil_BeginRepeat(PacketUtil* u, PacketComposer* p)` | write u16 count placeholder, push state
`2E9C0` | `void PacketUtil_EndRepeat(PacketUtil* u)` | pop state, tail-call `SkipRepeatBlockAt`
`2EB90` | `const char* PacketUtil_CurrentFormat(PacketUtil* u)` | pointer to active format char
`2EC30` | `void Format::AdjustCounts(Packet* p, char endLowByte)` (slot 4) | patch sub-format count bytes by end-pointer delta
`2ECC0` | `void PacketUtil::SkipRepeatBlockAt()` | skip `C ... ;` in active (possibly sub-) format
`2EE00` | `void ConcatenaterBase::Reset()` | `[+0x28]=0`, `[+0x30]=0` qwords, call subobj slot 0
`2EE20` | `bool FragmentPacketConcatenater_Add(Cat* c, const void* src, u16 len)` | append one fragment's payload
`2EF30` | `bool FragmentPacketConcatenater_Clone(Cat* dst, Cat* src)` | allocate + copy buffer, set write/size
`34930` | `TrustedPacketBufferHandler* ctor()` | vtable `PTR_FUN_1ed20`
`34980` | `void dtor()` | memory free hook
`349B0` | `int TrustedPacketBufferHandler::Validate(session, hdr, avail, ..., PacketBuffer** out)` | size check + hand-on
`34A70` | `int PacketBuffer_GetSize(PacketBuffer** out, void* buf)` | store buffer, return `(short)*buf`
`35CC0` | `uint16_t Packet_ComposeFields(dst,cap,fmt,fieldCount,va_list*)` | (pre-verified) field engine
`36050` | `uint16_t Packet_DecomposeFields(src,avail,fmt,va_list*)` | (pre-verified) field engine
`36490` | `bool Packet_EncryptChain(PacketComposer* p, Crypto* enc, Crypto* dec)` | encrypt each unencrypted buffer in chain
`365C0` | `PacketBuffer* PacketBufferPool_Acquire(TLSList*)` | pop/recycle 0x1000-byte buffer
`36690` | `void PacketBufferPool_Release(TLSList*, PacketBuffer*)` | push with list trimming at 64
`36790` | `void TLS_Init()` | allocate TLS list
`36800` | `void TLS_GlobalInit()` | allocate global page allocator
`368B0` | `PacketBuffer* Pool_AllocBatch()` | VirtualAlloc-backed chunk allocator
`36A60` | `...::ctor()` | vtable `PTR_FUN_2ed98`, event + queues
`36B10` / `36B80` | destructors | as named
`36BF0` | `void ...::Run()` | pump loop

---

## 3. Data structures

### 3.1 Wire buffer / `PacketBuffer` (pool object, allocated 0x1000 bytes)

Offset | type | meaning / evidence
---|---|---
`+0x00` | vtable ptr | `PTR_FUN_7ff6bfa2e560` (slots: `sub_35C90`, `sub_01100`, `sub_365A0`, `sub_01110`)
`+0x08` | u32 | tag `0x50a` (`mov [obj+1],0x50a` in `sub_365C0`/`sub_368B0`)
`+0x0c` | i32 | reference count (locked inc/dec)
`+0x10` | u64 | scratch / pool metadata
`+0x18` | ptr | object used by concatenater clone (see 3.5)
`+0x1e` | byte* | destination of encryption (`sub_36490` writes `pkt+0x1e`)
`+0x20` | u16 LE | **wire size**, includes this word; initial value `2`; payload starts `+0x22`
`+0x22..0xf9f` | bytes | payload (max `4000-2 = 3998` bytes)
`+0xfc0` | u32 | encrypted length (set from crypto method output size)
`+0xfc8` | ptr | encrypted data pointer (`pkt+0x1e`) or `0` if not encrypted
`+0xfd0` | ptr | next buffer in chain / TLS free list (`plVar5[0x1fa]` in `sub_2C170`)

`FUN_7ff6bf9d65c0` acquires such a buffer from a per-thread pool; `FUN_7ff6bf9d6690` returns it.
Global max is `DAT_7ff6bfa40ec8 = 4000` (`Network.cpp.c:76`).

### 3.2 Packet / packet composer object (built by `sub_02440`)

Offset | type | meaning
---|---|---
`+0x00` | ptr | pointer to the embedded FragmentPacketSplitter subobject at `+0x28` (sub_02440: `mov [rbx+8],rdi`, `rdi=rcx+0x28`; `sub_2C300` calls `[[rbx]]` slot 0)
`+0x08` | ptr | write pointer `PacketBuffer+0x20` (for the "raw" packet used by `Session_SendPacket` the write pointer is at `+8` too: `sub_2C460` `*(short**)(p+8)`)
`+0x10` | ptr | first buffer in chain
`+0x18` | ptr | last buffer in chain
`+0x28` | object | **FragmentPacketSplitter**, vtable `PTR_FUN_7ff6bfa028b0`; its `+0x08` = u16 command (also mirrored at composer `+0x30`), `+0x10` = ptr to first fragment's u32 flag/accumulator, `+0x18` = ptr to last fragment's u32 flag
`+0x48` | object | **PacketUtil format cursor**, vtable `PTR_FUN_7ff6bfa02870`

Note: `sub_2C870`/`sub_2C990` initialise a *Session* with vtable `PTR_FUN_7ff6bfa2bfb0`; do not
confuse it with the composer above. The raw packet used by `Session_SendPacket` is just a
one-buffer packet with write pointer at `+8`, first at `+0x10`, last at `+0x18`.

### 3.3 PacketUtil / format cursor

Two related objects exist:

**A. Full PacketUtil** (vtable `PTR_LAB_7ff6bfa2c570`, created in `RankingDaemon.cpp.c:sub_17AA0`
and `ThreadFreePacketPump.cpp.c`), embedded in the concatenater at `+0x28`:

Offset | type | meaning
---|---|---
`+0x00` | vtable | `PTR_LAB_7ff6bfa2c570`
`+0x08` | char* | format string (set by `sub_02110`)
`+0x10` | u32 | `strlen(fmt)` (set by `sub_02110`)
`+0x14` | i32 | current format index (set to `startIndex` by `sub_02110`)
`+0x18` | ptr[3] | pointers to u16 wire count placeholders, indexed by repeat depth
`+0x30` | i32[3] | format index of each active `C` (start index)
`+0x34` | i32 | only written by `sub_2E5E0` (`= -1`)
`+0x3c` | i32 | repeat depth (`-1` = none; accepts 0,1,2)
`+0x40` | entry[?] | sub-format stack, 0x20-byte records (see below)
`+0xa0` | i32 | sub-format stack top (`-1` = none)
`+0xa8` | (u8) | flag used by `sub_365C0` (=1 after acquire when +0xa8 != 0? UNVERIFIED)

**B. Format cursor subobject** (vtable `PTR_FUN_7ff6bfa02870`) — same memory offsets
`+0x08`..`+0xa0`, used by all field compose helpers through its vtable.

Sub-format record at `+0x40 + 0x20*i`:

Offset | type | meaning
---|---|---
`+0x00` (obj `+0x40`) | byte* | pointer to a count byte in the wire buffer
`+0x08` (obj `+0x48`) | byte* | saved packet end pointer (low byte used as delta base; refreshed by `sub_2EC30`)
`+0x10` (obj `+0x50`) | char* | sub-format string
`+0x18` (obj `+0x58`) | i32 | index into sub-format string

### 3.4 FragmentPacketSplitter (subobject at composer `+0x28`)

Offset | type | meaning
---|---|---
`+0x00` | vtable | `PTR_FUN_7ff6bfa028b0`
`+0x08` | u16 | **command** written into every fragment header; `0` is an error
`+0x10` | u32* | pointer to the first fragment's total/flag word; also the running payload accumulator
`+0x18` | u32* | pointer to the last fragment's total/flag word
`+0x20` | u64 | zeroed by ctor

### 3.5 FragmentPacketConcatenater (vtable `PTR_FUN_7ff6bfa028c8`)

Offset | type | meaning
---|---|---
`+0x00` | vtable | `PTR_FUN_7ff6bfa028c8`
`+0x08` | u8* | write pointer into reassembly buffer
`+0x10` | i32 | accumulated payload size
`+0x18` | u8* | reassembly buffer (grown by doubling from 4000)
`+0x20` | i32 | buffer capacity (initial 4000, alloc site `PacketUtil.cpp:0x14b`)
`+0x28` | object | embedded full PacketUtil (vtable `PTR_LAB_7ff6bfa2c570`), used to compose the cloned packet
`+0x5c` | i32 | `-1`
`+0x60` | u16 | command of the first fragment
`+0x64` | u32 | declared total payload size

### 3.6 SessionBuffer (receive side)

Offset | type | meaning
---|---|---
`+0x48` | u32 | number of bytes currently in receive buffer
`+0x4c` | bytes | receive data (wire packets back-to-back)
size | - | `0xfa8` = 4008 bytes (`sub_2D780`: `*(buf+0x38) = 0xfa8 - used`)

Session fields used here: `+0x18` critical section, `+0x40` Connection, `+0x50` state (5 = connected),
`+0x68` id, `+0xb8` Channel, `+0xc0` current packet buffer, `+0xe0` SessionBuffer, `+0xe8` receive
handler (vtable `PTR_FUN_7ff6bfa1ed20`), `+0xf0` concatenater, `+0x108` crypto/encrypt ctx,
`+0x120` crypto/decrypt ctx.

### 3.7 Vtables (slot -> function)

`PTR_FUN_7ff6bfa02870` (format cursor):
`+0x00 sub_02240 Reset` · `+0x08 sub_02110 SetFormat` · `+0x10 sub_02260 AddSubIndex` ·
`+0x18 sub_02280 SubSubIndex` · `+0x20 sub_2EC30 AdjustCounts` · `+0x28 sub_2EB90 CurrentFormat` ·
`+0x30 sub_02230 GetIndex` · `+0x38 sub_2ECC0 SkipRepeatBlockAt`

`PTR_LAB_7ff6bfa2c570` (full PacketUtil, extends the above):
`+0x00 sub_2E5E0 Reset` · `+0x08 sub_02110 SetFormat` · `+0x10 sub_02200 AddIndex` ·
`+0x18 sub_02210 SubIndex` · `+0x20 sub_35450 (ret 0)` · `+0x28 sub_02220 GetFormatEnd` ·
`+0x30 sub_02230 GetIndex` · `+0x38 sub_2E5F0 SkipRepeatBlock` · `+0x40 sub_2EE00 Reset` ·
`+0x48,+0x50,+0x58 sub_5BB60 (_purecall)` · `+0x60 sub_024F0 dtor` · `+0x68 _purecall` ·
`+0x70 sub_2EF30 Clone`

`PTR_LAB_7ff6bfa2c5b0` (base of the two above):
`+0x00 sub_2EE00` · `+0x08,+0x10,+0x18 _purecall` · `+0x20 sub_024F0 dtor` ·
`+0x28 _purecall` · `+0x30 sub_2EF30 Clone`  (RTTI name "CLASSINFO" follows at `+0x38`)

`PTR_FUN_7ff6bfa028b0` (FragmentPacketSplitter):
`+0x00 sub_022A0 AddBuffer` · `+0x08 sub_023C0 Finalize` · `+0x10 sub_02430 Clear` ·
`+0x18 sub_02590 Reset` · `+0x20 sub_02860 GetInitialSize (0x68)` ·
`+0x28 sub_02870 Create` · `+0x30 sub_02900 Destroy` · `+0x38 sub_024F0 dtor`

`PTR_FUN_7ff6bfa028c8` (FragmentPacketConcatenater):
`+0x00 sub_02590 Reset` · `+0x08 sub_02860 GetInitialSize` · `+0x10 sub_02870 Create` ·
`+0x18 sub_02900 Destroy` · `+0x20 sub_024F0 dtor` · `+0x28 sub_02810 HeaderBytes` ·
`+0x30 sub_2EF30 Clone`

`PTR_FUN_7ff6bfa2e560` (pool PacketBuffer): `+0x00 sub_35C90` · `+0x08 sub_01100` ·
`+0x10 sub_365A0` · `+0x18 sub_01110` (UNVERIFIED: names of the 4 methods).

`PTR_FUN_7ff6bfa1ed20` (TrustedPacketBufferHandler):
`+0x00 sub_46F10` · `+0x08 sub_34930 ctor` · `+0x10 sub_34980 dtor` · `+0x18 sub_35450` ·
`+0x20 sub_59830` · `+0x28 sub_349B0 Validate` · `+0x30 sub_34A70 GetSize` ·
`+0x38 sub_152E0` · `+0x40 sub_35450`.

`PTR_FUN_7ff6bfa2bfb0` (Session):
`+0x00 sub_2C970 Reset` · `+0x08 sub_01100` · `+0x10 sub_2E3D0` · `+0x18 sub_01110` ·
`+0x20 sub_152F0` · `+0x28 sub_2D870 OnIOEvent`.

---

## 4. Externally visible behaviour

### 4.1 Normal packet — byte-level diagram

Every packet on the TCP connection starts with a u16 little-endian size. All field-engine values
are little-endian. `Session_SendFmt(session, "hh", 3, 5)` produces exactly 6 bytes:

```
 byte offset :  0        2        4
               +--------+--------+--------+
               | u16 len| u16 cmd| u16 code
               +--------+--------+--------+
                 06 00    03 00    05 00
```

* `len` counts **all** bytes of this packet including the 2-byte length word
  (initialised to 2, incremented by the number of composed bytes in `sub_2C730`).
* `cmd` is the first format field. It is a u16 (`h`) in all request/reply formats.
* The second field is format-dependent: `h` (u16 code/result) for `Session_SendFmt("hh",cmd,code)`,
  `i` (u32) for large splitter-built replies whose format begins `"hi..."`.
* No checksum, flags, sequence, or encryption marker precedes the fields.
* Minimum legal packet: 2 bytes (length only). Maximum: 4000 bytes (body 3998).
  The field engine is called with `capacity = 4000 - currentSize`; `Session_SendPacket` uses `0xf9e`.

Examples of first fields observed (verbatim formats):
`Packet_Decompose(pkt,"hhh",...)` (Hello: cmd 6, cluster-id, version),
`Packet_Decompose(pkt,"hhq",...)`, `Packet_Decompose(pkt,"hqh",...)` (ping),
`Session_SendFmt(s,"hh",3,...)`, `Session_SendFmt(s,"hq",5,playerId)`,
`Session_SendFmt(s,"h",2)`, `Session_SendFmt(s,"hhqE",0xb,...)`.

### 4.2 Fragmented packet — byte-level diagram

When a composer needs more than one 4000-byte buffer, `Packet_BeginAppend` (`sub_2C300`) invokes
`FragmentPacketSplitter::AddBuffer` (`sub_022A0`) on each new buffer. The resulting wire layout of
each fragment is:

```
 byte offset :  0        2        4                     8
               +--------+--------+---------------------+---------------------+
               | u16 len| u16 cmd| u32 total_or_flag   | payload (len-8)     |
               +--------+--------+---------------------+---------------------+
                  ^        ^        ^                     ^
                  |        |        |                     `- max 3992 bytes/fragment
                  |        |        `- >0: total payload of whole message (FIRST)
                  |        |           0xFFFFFFFF: more fragments follow (MORE_DATA)
                  |        |           0: final fragment (END_DATA)
                  |        `- command (must be non-zero), same in every fragment
                  `- fragment size, 8..4000, includes these 8 bytes
```

`FragmentPacketSplitter::AddBuffer`:
* asserts `cmd != 0` and `newHeader != 0`;
* writes `cmd` at `newHeader+size` (size initially 2), writes `0xFFFFFFFF` at `newHeader+size+2`,
  advances the size word by 6 (`sub_2C730`-equivalent), so the header is 8 bytes total;
* if this is the first buffer, stores the address of the new u32 word as both "first" and "last"
  and **writes 0 into it**; otherwise asserts `prevHeader != 0`, adds `prevSize - 8` to the running
  total pointed to by "first", and records the new u32 word as "last".

`FragmentPacketSplitter::Finalize` (`sub_023C0`) adds `lastSize - 8` to the running total and writes
`0` into the last fragment's u32 word (END_DATA) if it is not also the first. Thus a single-fragment
split packet has `total > 0` and no END_DATA fragment — handled by the FIRST special case below.

Reassembly: `sub_25D0` reads `*(int*)(header+4)`:
* `0` → END_DATA: `Concatenater::Add(header+2, size-2)`; require accumulated size == total.
* `-1` → MORE_DATA: require accumulated size != 0, then `Add(...)`.
* `>0` → FIRST: if the declared total equals this fragment's `size-8` **and** nothing has been
  accumulated, take the zero-copy path (`HeaderBytes()` returns 6, set write pointer to
  `header+2+6`, size = `size-2-6`); otherwise `Add(...)` like a normal fragment.
* `< -1` → error "total < 0".
`Concatenater::Add` calls slot 5 (`sub_02810`) which *initialises cmd/total from the first fragment*,
verifies every later fragment's cmd matches, checks `total >= accumulated + payload`, and returns the
number of header bytes to skip (6) or `-1`. It then `memmove`s `len-6` bytes into the growth buffer.

### 4.3 Exact C++-callable signatures

```cpp
// field engine (pre-verified)
uint16_t Packet_ComposeFields(uint8_t* dst, uint32_t capacity, const char* fmt,
                              int fieldCount /* -1 = rest of fmt */, va_list* ap);   // sub_35CC0
uint16_t Packet_DecomposeFields(const uint8_t* src, uint32_t avail, const char* fmt,
                                va_list* ap);                                       // sub_36050

// Packet class / composition helpers
void*    Packet_BeginAppend(Packet* p);                                  // sub_2C300
uint8_t* Packet_AppendAndCompose(Packet* p, FormatCursor* f);            // sub_2C3A0
uint16_t Packet_ComposeAtV(Packet* p, FormatCursor* f, int fieldCount, va_list* ap); // sub_2C460
uint16_t Packet_ComposeAt (Packet* p, FormatCursor* f, int fieldCount, ...);         // sub_2C560
void     Packet_AddBytes(Packet* p, const void* src, uint16_t len);      // sub_2C660
void     Packet_Advance(Packet* p, int16_t delta);                       // sub_2C730
uint8_t* Packet_GetEnd(Packet* p);                                       // sub_2C140
short    Packet_Decompose(Packet* p, const char* fmt, ...);              // sub_2C7D0
void     Packet_Release(Packet** pp);                                    // sub_2C170

// format cursor / repeats
void         Format_SetFormat(FormatCursor* f, const char* fmt, int startIndex); // sub_02110
const char*  Format_Current(FormatCursor* f);                                    // sub_2EB90
void         PacketUtil_BeginRepeat(PacketUtil* u, Packet* p);                   // sub_2E6F0
void         PacketUtil_EndRepeat(PacketUtil* u);                                // sub_2E9C0
void         PacketUtil_SkipRepeatBlock(PacketUtil* u);                          // sub_2E5F0
void         PacketUtil_SkipRepeatBlockAt(PacketUtil* u);                        // sub_2ECC0

// fragmentation
bool Splitter_AddBuffer(Splitter* s, uint16_t* prevHeader, uint16_t* newHeader);  // sub_022A0
bool Splitter_Finalize(Splitter* s, uint16_t* lastHeader);                        // sub_023C0
bool Concatenater_Add(Concatenater* c, const void* src, uint16_t len);            // sub_2EE20
bool Concatenater_Clone(Concatenater* dst, Concatenater* src);                    // sub_2EF30
bool Session_AddFragment(Concatenater* c, Packet* frag, bool* complete);          // sub_25D0
bool Session_SetConcatenater(Session* s, Concatenater* c);                        // sub_2E290

// receive / send
int  TrustedPacketBufferHandler_Validate(void* h, Session* s, uint16_t* hdr,
                                          int available, void* unused, PacketBuffer** out); // sub_349B0
void Session_SendFmt(Session* s, const char* fmt, ...);                    // sub_2E060
void Session_SendPacket(Session* s, const char* fmt, va_list* ap);        // sub_2E0F0
void Session_SendPacketPtr(Session* s, Packet* packet);                   // sub_2E090
bool Session_Enqueue(Session* s, PacketBuffer** chain);                   // sub_2E4E0
bool Packet_EncryptChain(Packet* p, void* encCtx, void* decCtx);          // sub_36490
```

### 4.4 Send-helper semantics

* `Session_SendFmt(session, fmt, ...)`: copies the first two register varargs into a local array and
  forwards to `Session_SendPacket(session, fmt, &array)`. No allocation of its own. Returns void.
* `Session_SendPacket(session, fmt, va_list*)`: acquires a buffer, sets `size=2`, calls
  `Packet_ComposeFields(buffer+0x22, 0xf9e, fmt, -1, ap)` (i.e. compose **all** remaining format
  characters), asserts no overflow, adds the composed byte count to `size`, encrypts the chain
  (`sub_36490(s->pkt, s->+0x108, s->+0x120)`), then enqueues under `s+0x18` critical section and
  releases its local reference. Sends **immediately** (queues to IOCP) — it does not wait for ACK.
* `Session_SendPacketPtr(session, packet)`: calls `sub_36490(packet->firstBuffer, s->+0x108,
  s->+0x120)` and then the same enqueue path. Used for packets built with the splitter/format
  cursor (large replies). No compose is performed here.
* Both helpers fail silently if `Session_Enqueue` fails (it logs "not connected" / "async send
  failed"); there is no return value.
* The packet chain is passed to `AsyncSend` via `sub_2E4E0` → `sub_2DAF20` (build IO context) →
  `sub_2DCE30` (Connection::AsyncSend).

---

## 5. Algorithms (C-like pseudocode)

### 5.1 Generic compose loop: `sub_2C460` / `sub_2C560` using `sub_35CC0`

```c
// sub_2C560: caller with varargs
uint16_t Packet_ComposeAt(Packet* p, FormatCursor* f, int fieldCount, ...) {
    va_list ap; va_start(ap, fieldCount);
    return Packet_ComposeAtV(p, f, fieldCount, &ap);
}

// sub_2C460
uint16_t Packet_ComposeAtV(Packet* p, FormatCursor* f, int fieldCount, va_list* ap) {
    assert(p != 0 && *((uint8_t**)p + 1) != 0);                 // Packet.cpp:0x7a
    int n = fieldCount;
    if (n < 0)                                                  // "all remaining fields"
        n = *(uint32_t*)((char*)f + 0x10) - *(int*)((char*)f + 0x14);  // strlen - index
    uint16_t* wp  = *(uint16_t**)((char*)p + 8);                // = buffer+0x20
    int      size = *wp;
    char*    cur  = f->vtbl->CurrentFormat(f);                  // slot 0x28 = sub_2EB90
    uint16_t written = Packet_ComposeFields((uint8_t*)wp + size, 4000 - size,
                                            cur, n, ap);        // sub_35CC0
    f->vtbl->AddSubIndex(f, n);                                 // slot 0x10 = sub_02260
    Packet_Advance(p, (int16_t)written);                        // sub_2C730
    return written;
}
```

Field engine itself (pre-verified, cited only for context):
```
dst = start;  arg = va_list - 8;  for each char of fmt until fmt end or fieldCount:
  switch(ch): ';': ignore;  'c','Q': u8; 'h','E','U','C','u': u16;
  'i','d': u32; 'f': float; 'q': u64; 'o': 16 raw bytes;
  's': u16 count + UTF-16; 'b','K': u16 len + bytes;
  'P': u8 type/u16 id/u16 len/bytes;  default: "Unknown type %C" + assert
  overflow -> "Compose overflow." + assert;  return (dst-start)&0xffff
```
NOTE: the `u` case (2 bytes) is present in the switch but absent from the briefing table.

### 5.2 Generic decompose loop: `sub_2C7D0` + `sub_36050`

```c
short Packet_Decompose(Packet* p, const char* fmt, ...) {
    assert(fmt && *(void**)((char*)p+8));                        // Packet.cpp:0x1a9
    va_list ap; /* first two varargs in r8,r9 -> local array */
    uint8_t* body = (uint8_t*)*(uint16_t**)((char*)p + 8) + 2;   // buffer+0x22
    int avail = **(uint16_t**)((char*)p + 8) - 2;               // size - 2
    return (short)Packet_DecomposeFields(body, avail, fmt, &ap);
}
```
`Packet_DecomposeFields` iterates the format exactly like Compose (including `u`), reading from
`src`, writing into the caller's argument pointers, and returns bytes consumed or 0 on any error
("Unknown type %C", "Decompose overflow.", under/overflow checks listed in §6).

### 5.3 `PacketUtil_BeginRepeat` (`sub_2E6F0`)

```c
void PacketUtil_BeginRepeat(PacketUtil* u, Packet* p) {
    int depth = ++u->repeatDepth;                 // +0x3c
    assert(p != 0);                               // log "[packet], packet is null pointer", assert
    uint16_t* wp = *(uint16_t**)((char*)p + 8);
    if (wp == 0) goto fail;
    int freeBytes = 4000 - *wp;
    if ((uint16_t)freeBytes < 2) goto notEnough;
    if (depth > 2) { log("[packet], too many nested Repeat Format, current depth:%d, format:%s",
                        depth, u->fmt); return; } // non-fatal: simply returns
    // locate the active 'C'
    if (u->subFmtTop < 0) {
        if (u->fmt[u->index] != 'C') { log(invalid PushRepeatCount ... format:%s index:%d); assert; }
    } else {
        SubFmt* e = &u->sub[u->subFmtTop];
        if (e->fmt[e->index] != 'C') { log(invalid PushRepeatCount ... innerFormat/innerIndex); assert; }
    }
    // remember where the u16 count word goes
    u->countSlot[depth] = (uint16_t*)((uint8_t*)wp + *wp);   // +0x18 + 8*depth
    if (u->subFmtTop < 0) {
        u->startIndex[depth] = u->index;                      // +0x30 + 4*depth
        u->index++;                                           // skip 'C'
    } else {
        u->startIndex[depth] = u->sub[u->subFmtTop].index;
        u->sub[u->subFmtTop].index++;
    }
    *u->countSlot[depth] = 0;                                 // placeholder, u16 LE
    Packet_Advance(p, 2);                                     // sub_2C730
}
```
Failure paths call `Assert_FailW`/`Assert_FailA` and return. Limits: depth 0..2 (3 nested repeat
blocks); at least 2 free bytes in the packet.

### 5.4 `PacketUtil_EndRepeat` (`sub_2E9C0`) + `SkipRepeatBlockAt` (`sub_2ECC0`)

```c
void PacketUtil_EndRepeat(PacketUtil* u) {
    int depth = u->repeatDepth;
    if (depth < 0) { log("[packet], invalid pop opertion , top:%d", depth); assert; return; }
    if (u->subFmtTop < 0 && u->fmt[u->startIndex[depth]] != 'C') { log(...); assert; return; }
    if (u->subFmtTop >= 0 &&
        u->sub[u->subFmtTop].fmt[u->startIndex[depth]] != 'C') { log(...); assert; return; }
    u->countSlot[depth] = 0;          // qword cleared at +0x18 + 8*depth
    u->repeatDepth--;
    u->vtbl->SkipRepeatBlockAt(u);    // tail call, slot 0x38
}

void PacketUtil_SkipRepeatBlockAt(PacketUtil* u) {
    const char* fmt; int* idx;
    if (u->subFmtTop < 0) { fmt = u->fmt; idx = &u->index; }
    else                  { fmt = u->sub[u->subFmtTop].fmt; idx = &u->sub[u->subFmtTop].index; }
    assert(fmt[*idx - 1] == 'C');
    int nesting = 1;
    const char* p = fmt + *idx;
    while (*p) {
        if (*p == 'C') nesting++;
        else if (*p == ';') nesting--;
        (*idx)++; p++;
        if (nesting <= 0) break;
    }
    assert(*p_of_original_loop != '\0'); // unterminated block -> assert
}
```
`sub_2E5F0` is the same skip loop applied to the top-level format only (full-PacketUtil vtable slot
0x38). `sub_2EB90 CurrentFormat()` returns `subFmtTop<0 ? fmt+index :
sub[subFmtTop].fmt + sub[subFmtTop].index`, so after EndRepeat the cursor is positioned just past
the matching `;`.

How a caller composes a repeat (verified in `GamePacketHandler.cpp.c:sub_05C50`, `JobContext.cpp.c`,
`RankingSeason.cpp.c`, `RankingDB.cpp.c`):

```c
FormatCursor f;
Format_SetFormat(&f, "hCcc;", 2);              // index=2: first two fields are the 6-byte header
Packet_AppendAndCompose(packet, &f);           // sub_2C3A0: new buffer + fragment header
PacketUtil_BeginRepeat(&f, packet);            // u16 count placeholder
for (each element) {
    if (free_space(packet) < elementSize) Packet_AppendAndCompose(packet, &f);
    Packet_ComposeAt(packet, &f, 2, v1, v2);   // compose the element's fields from current fmt
    (*(uint16_t*)u.countSlot[depth])++;        // caller increments the count word itself
    // OR: pass the running count as a vararg to the field that is 'C' in a sub-format
}
PacketUtil_EndRepeat(&f);                      // pops + skips to after ';'
```
The caller can also set `startIndex` to 2 and rely on the splitter having written the header
(u16 cmd + u32 total/flag = 6 bytes) before any field compose; that is why all large-reply formats
start with `"hi"` and `SetFormat(...,2)`.

### 5.5 `sub_2EC30` — sub-format count adjustment (assembly-derived)

```c
void Format_AdjustCounts(FormatCursor* f, Packet* p, char endLowByte) {
    if (f->subFmtTop < 0) return;
    for (int i = 0; i <= f->subFmtTop; i++) {
        SubFmt* e = &f->sub[i];             // base +0x40 + 0x20*i
        *e->countByte += (char)(endLowByte - (char)e->savedEndPtr);
        e->savedEndPtr = Packet_GetEnd(p);  // refresh
    }
}
```
Called as vtable slot 4 whenever `Packet_AppendAndCompose` allocates a new buffer and when a
caller crosses a sub-format boundary (e.g. `RankingSeason.cpp.c:1017` passes the *old* end pointer).
UNVERIFIED: what exactly the patched byte represents (byte delta of appended data vs. element
count); the code uses only the low byte of the end pointer and patches a single byte per sub-format.

### 5.6 FragmentPacketSplitter (`sub_022A0`, `sub_023C0`)

```c
bool Splitter_AddBuffer(Splitter* s, uint16_t* prev, uint16_t* next) {
    if (s->cmd == 0) { log/assert "command is null"; return false; }   // FragmentPacket.cpp:0x39
    if (next == 0)   { log/assert "newHeader is null"; return false; } // :0x3f
    s->last = (uint32_t*)((uint8_t*)next + *next + 2);
    *(uint16_t*)((uint8_t*)next + *next) = s->cmd;      // write cmd after size word
    *s->last = 0xFFFFFFFF;                              // MORE_DATA
    *next += 6;                                         // size now 8
    if (s->first == 0) { s->first = s->last; *s->last = 0; return true; }
    if (prev == 0) { log/assert "prev header is null"; return false; } // :0x51
    *s->first += (int16)*prev - 8;                      // accumulate previous payload
    return true;
}

bool Splitter_Finalize(Splitter* s, uint16_t* last) {
    if (s->cmd == 0 || s->first == 0) { log/assert "command or total size is 0"; return false; } // :0x5f
    *s->first += (int16)*last - 8;                      // final payload -> total
    uint32_t* p = s->last;
    if (p != s->first) *p = 0;                          // END_DATA on last fragment
    s->first = 0;
    return true;
}
```
`sub_02430 Clear()` sets `first=last=0`; `sub_02440` constructs with cmd and calls
`Format_SetFormat(fmt, 2)` on the embedded cursor.

### 5.7 FragmentPacketConcatenater (`sub_2EE20`, `sub_2EF30`, `sub_02810`, `sub_025D0`)

```c
bool Concatenater_Add(Concatenater* c, const void* src, uint16_t len) {
    if (!c->buffer) { c->capacity = 4000; c->buffer = Alloc(4000, "PacketUtil.cpp",0x14b); }
    if (c->write != c->buffer) { c->write = c->buffer; c->size = 0; }
    int skip = c->vtbl->HeaderBytes(c, src, len);        // sub_02810 => 6 or -1
    if ((int16)skip < 0) return false;
    int n = len - skip;
    if (c->capacity - c->size < n) {
        while (c->capacity - c->size < n) c->capacity *= 2;
        c->buffer = ReAlloc(c->buffer, c->capacity, "PacketUtil.cpp",0x15a);
        c->write = c->buffer;
    }
    memmove(c->buffer + c->size, (const uint8_t*)src + skip, n);
    c->size += n;
    return true;
}

int Concatenater_HeaderBytes(Concatenater* c, const uint16_t* hdr, uint16_t len) {
    if (c->cmd == 0) { c->cmd = *(uint16_t*)hdr; c->total = *(uint32_t*)(hdr+2); }
    if (c->cmd != *(uint16_t*)hdr) return -1;
    uint16_t payload = len - 6;                      // 'sub r8w,6' in assembly
    if ((int16_t)payload < 0 || c->total < (uint32)(payload + c->size)) return -1;
    return 6;
}

bool Concatenater_Clone(Concatenater* dst, Concatenater* src) {   // sub_2EF30
    assert(src && src->buffer && !dst->buffer);
    dst->size   = src->size;
    dst->buffer = Alloc(src->size, "PacketUtil.cpp",0x1b7);
    memmove(dst->buffer, src->buffer, src->size);
    dst->write  = dst->buffer;
    dst->size   = src->size;
    return true;
}

bool Session_AddFragment(Concatenater* c, Packet* frag, bool* complete) {
    *complete = 0;
    uint16_t* hdr = *(uint16_t**)((char*)frag + 8);
    int32 flag = *(int32*)(hdr + 2);
    if (flag == 0) {                                   // END_DATA
        if (!Add(c, hdr+1, *hdr-2)) { log("... END_DATA"); return false; }
        if (c->size != c->total) { log("... Size != total"); return false; }
    } else if (flag == -1) {                           // MORE_DATA
        if (c->size == 0) { log("... Size = 0"); return false; }
        if (!Add(c, hdr+1, *hdr-2)) { log("... MORE_DATA"); return false; }
    } else if (flag < 0) {
        log("... total < 0"); return false;
    } else {                                           // FIRST (flag = declared total)
        if ((uint16)(*hdr - 2) - 6 != flag || c->size != 0) {
            if (!Add(c, hdr+1, *hdr-2)) { log("... FIRST"); return false; }
        } else { // single fragment: zero-copy
            int skip = c->vtbl->HeaderBytes(c, hdr+1, *hdr-2);
            if (skip > 0x7fff) { log("... add failed"); return false; }
            c->write = (uint8_t*)(hdr+1) + skip;
            c->size  = (*hdr - 2) - skip;
        }
    }
    *complete = 1; return true;
}
```
`sub_17AA0` (RankingDaemon) / `ThreadFreePacketPump` create the concatenater on the first fragment,
store it at `session+0xf0`, call `Session_AddFragment`, and when `*complete` is true clone it and
dispatch to the channel handler (`vtable+0x30`), then reset the concatenater.
`sub_2E290 Session_SetConcatenater` clones a caller-supplied concatenater into `session+0xf0`,
rejecting a NULL argument (0x495) or an already-set slot (0x49b).

### 5.8 Receive path (`sub_2DE00`, `sub_349B0`)

```c
bool Session_ProcessRecv(Session* s) {
    SessionBuffer* sb = s->recvBuf;                  // +0xe0
    uint32 used = sb->used;                          // +0x48
    uint32 consumed = 0;
    while (s->minPacketSize /*+0x78*/ <= used - consumed) {
        PacketBuffer* out = 0;
        int n = sb->handler->vtbl->Validate(sb->handler, s,
                    (uint16_t*)(sb->data + consumed), used - consumed, ..., &out); // sub_349B0
        if (n < 0) return false;
        if (n == 0) break;                           // need more bytes
        Packet_Release(&localPacket);
        // dispatch the complete packet to Channel/Handler
        if (!channelHandler->vtbl->OnPacket(channelHandler, s, &localPacket)) {
            log("[session], packet handler failed, id:%I64x, this:%p, port-running:%s");
            return false;
        }
        consumed += n;
    }
    if (used < consumed) { log("[session], clear recv buffer error ..."); return false; }
    memmove(sb->data, sb->data + consumed, used - consumed);
    sb->used -= consumed;
    return true;
}

int TrustedPacketBufferHandler_Validate(void* h, Session* s, uint16_t* hdr, int avail, ...) {
    if (avail > 1) {
        int16 sz = *hdr;
        if (sz < 2 || sz > 4000) { log/assert(invalid packet size ...); return -1; }
        if (sz <= avail) { if (out) *out = (PacketBuffer*)hdr; return sz; }
    }
    return 0;   // not enough bytes yet
}
```

### 5.9 Encryption hook (`sub_36490`)

```c
bool Packet_EncryptChain(Packet* p, void* encCtx, void* decCtx) {
    if (!encCtx) return true;
    for (PacketBuffer* b = p->first; b; b = b->next) {
        if (b->encData) continue;                     // already encrypted
        uint32 outLen = 0xfa2;                         // 4002
        int inLen = *(uint16_t*)((char*)b + 0x20) - 2; // body only
        // optional decrypt-ctx transformation on body via vtable+8
        int err = ((EncVtbl*)*(void**)decCtx)->method20(decCtx, b+0x1e, &outLen, inLen, ...);
        // (assembly: vtable slot +0x20 of param_2; see note below)
        if (err) { log("PacketBuffer, cannot ecrypt packet, error-code:%d", err); return false; }
        b->encData = b + 0x1e;
        b->encLen  = outLen;
    }
    return true;
}
```
UNVERIFIED: the pseudo-C passes `param_2` (session+0x108) to the vtable+0x20 call and `param_3`
(session+0x120) to an optional vtable+0x08 transform; which one is encrypt vs. decrypt is not
provable from the decompilation. The typo "ecrypt" is verbatim.

---

## 6. Constants, enums, result codes, strings

Constants:
* `0xfa0` = 4000 — max packet size incl. length word; `0xf9e` = 3998 — compose capacity.
* `0xfa8` = 4008 — recv buffer capacity; `0x4c` — data offset; `0x48` — used-byte count.
* `0xfa2` = 4002 — initial ciphertext output capacity in `sub_36490`.
* `0x50a` — PacketBuffer tag; `0x1000` — raw pool buffer size.
* `0xffffffff` / `-1` — MORE_DATA; `0` — END_DATA; `>0` — FIRST/total payload.
* `6` — bytes of fragment header after the size word (cmd u16 + flag u32); `8` — with size word.
* `2` — initial size word; repeated-block count word occupies 2 bytes.
* Repeat depth: valid `0,1,2`; `depth > 2` rejected. Sub-format stack top initial `-1`.
* `0x68` = 104 — `Concatenater::GetInitialSize()`.

Fragment dispatch result codes (`sub_25D0`): `END_DATA` (0), `MORE_DATA` (-1), `FIRST` (>0),
plus error branch "total < 0". Out parameter `*complete = 1` when a full packet is available.

Log/assert messages (file, line, verbatim literal, trigger). Function-name components are embedded
in the log literals themselves; where the decomp shows only `L"== CRASH == ASSERT CRASH"` this is an
assert, not a diagnostic.

File `PacketUtil.h` (`sub_02110`):
* line `0x34` `== CRASH == ASSERT CRASH` — `fmt == 0` or `startIndex < 0`.
* line `0x38` `== CRASH == ASSERT CRASH` — `strlen(fmt) <= startIndex`.

File `source\PacketUtil.cpp`:
* `0x18`, `0x1c` asserts in `SkipRepeatBlock` — preceding char not `C` / NUL reached.
* `0x31` `[packet], packet is null pointer` — BeginRepeat with `p == 0`; `0x32` assert.
* `0x3b` `[packet], too many nested Repeat Format, current depth:%d, format:%s` — `depth > 2`.
* `0x3f` `[packet], invalid PushRepeatCount call when format is not 'C', format:%s, index:%d`; `0x40` assert.
* `0x45` `[packet], invalid PushRepeatCount call when inner format is not 'C', format:%s, index:%d, innerFormat:%s, innerIndex:%d`; `0x46` assert.
* `0x36` `[packet], not enough free size in packet, free size:%d, format:%s` — `<2` bytes free; `0x37` assert.
* `0x59` `[packet], invalid pop opertion , top:%d` (typo `opertion`) — depth<0; `0x5a` assert.
* `0x5e` `[packet], invalid pop repeat operation when format's start[top] is not 'C', format:%s, top:%d, start[top]:%d`; `0x5f` assert.
* `0x63` `[packet], invalid pop repeat operation when sub format's start[top] is not 'C', format:%s, subformat:%s, top:%d, start[top]:%d`; `0x64` assert.
* `0x90` assert in `CurrentFormat` — subformat ptr null.
* `0xd7`, `0xdb` asserts in `SkipRepeatBlockAt` — preceding char not `C` / NUL reached.
* `0x1b2`,`0x1b3`,`0x1b4` asserts in `Clone` — src null / src buffer null / dst buffer already set.
* `0x3c7` `PacketBuffer, cannot ecrypt packet, error-code:%d` — encrypt method returned nonzero.

File `..\Packet\FragmentPacket.cpp`:
* `0x39` `== CRASH == [fragment-packet-splitter], add buffer; command is null`.
* `0x3f` `== CRASH == [fragment-packet-splitter], add buffer; newHeader is null`.
* `0x51` `== CRASH == [fragment-packet-splitter], add buffer; prev header is null`.
* `0x5f` `== CRASH == [fragment-packet-splitter], finalize; command or total size is 0`.
* `0xac` `FragmentPacketConcatenater::Add() failed, END_DATA`.
* `0xb0` `FragmentPacketConcatenater::Add() failed, Size != total`.
* `0xb8` `FragmentPacketConcatenater::Add() failed, Size = 0`.
* `0xbc` `FragmentPacketConcatenater::Add() failed, MORE_DATA`.
* `0xc4` `FragmentPacketConcatenater::Add() failed, add failed`.
* `0xcc` `FragmentPacketConcatenater::Add() failed, FIRST`.
* `0xd2` `FragmentPacketConcatenater::Add() failed, total < 0`.
* `0xdb` assert in `Clone`; `0x104` `== CRASH == [network], FragmentPacketConcatenater Clone() failed`.

File `source\PacketBufferHandler.cpp`:
* `0x3f` `== CRASH == [session], TrustedPacketBufferHandler; invalid packet size, id:%I64X, header->size:%d` — `size<2 || size>4000`; args: session id (+0x68) at `[rsp+0x20]`, size at `[rsp+0x28]`; `Assert_FailW` same args.
* `0x2e` — allocation file-tag for memory hooks (not a log message).

File `source\Packet.cpp`:
* `0x41` assert in `sub_2C3A0` — format cursor null.
* `0x7a` assert in `sub_2C460` — packet/cursor null.
* `0x8b` assert in `sub_2C560` — packet/cursor null.
* `0xe2` assert in `sub_2C660` — negative/oversized raw byte count.
* `0xf6` assert in `sub_2C730` and in `Session_SendPacket` — null write ptr or overflow.
* `0x1a9` assert in `Packet_Decompose` — fmt or write ptr null.
* `0x235` assert in `sub_2DE00` — null packet from handler.
* `PacketBuffer.cpp:0x407` `== CRASH == [PacketBuffer], _list는 NULL이지만 _count(%d)는 0이 아닙니다.` — pool list empty but count nonzero (Korean, verbatim).
* `RefCntObject.h:0xa7` `== CRASH == [ref obj], cannot remove reference count, this:0x%p, ref:%d, tag:0x%08x, file:%s, line:%d` — releasing a packet buffer with refcount<1 (tag `source\Packet.cpp`, line `0x23`).

File `source\Session.cpp` (functions in scope):
* `0x46d` assert — `Session_SendPacket` with fmt null.
* `0x495` `== CRASH == [session], packet concatenater parameter is NULL, id:%I64x, this:%p`.
* `0x49b` `== CRASH == [session], packet concatenater is already set, id:%I64x, this:%p`.
* `0x4e6` `[session], cannot send packet; not connected, id:%I64x, this:%p, state:%d, socket:%I32x`.
* `0x4f0` `[session], cannot send packet; async send failed, id:%I64x, this:%p, state:%d, socket:%I32x, error:%d`.
* `0x3c4` `[session], packet handler failed, id:%I64x, this:%p, port-running:%s`.
* `0x3d2` `[session], clear recv buffer error, id:%I64x, this:%p`.
* `0x2c8`, `0x2d3`, `0x2fd`, `0x303`, `0x308`, `0x31a`, `0x324`, `0x332`, `0x342`, `0x34a` — recv/connect/send event diagnostics in `sub_2D780`/`sub_2D870` (adjacent to the send/recv core).

File `source\PacketBuffer.cpp` field engine (pre-verified, listed for completeness):
`0xb1`/`0x193` `Unknown type %C`; `0xbc` `Compose overflow.`; `0xbd`/`0xb2` asserts;
`0x19d` `Decompose overflow.`; `0x10c` `length underflow`; `0x111` `string buffer is too small`;
`0x116` `length overflow`; `300 (0x12c)` `src size underflow`; `0x131`/`0x15f` `not enough buffer`;
`0x136`/`0x164` `buffer overflow`; `0x150` `invalid property type id`; `0x155` `src count underflow`;
`0x15a` `src size underflow`.

---

## 7. Interfaces used from / provided to other subsystems

Provided:
* `Session_SendFmt`, `Session_SendPacket`, `Session_SendPacketPtr` — the only supported way for
  application code (Game/InfoGate/Manage packet handlers, jobs) to emit a reply.
* `Packet_Decompose` — read fields from a received packet body.
* `Session_SetConcatenater` — install a custom reassembler (`sub_17AA0` uses the default one).
* `PacketUtil_BeginRepeat` / `EndRepeat` + the format-cursor vtable — used by `JobContext`,
  `RankingDB`, `RankingSeason` to build variable-length lists.
* `TrustedPacketBufferHandler` (vtable slot 0x28 of the receive handler) — invoked by `Session::ProcessRecv`.

Used:
* TLS packet-buffer pool (`FUN_7ff6bf9d65c0` / `FUN_7ff6bf9d6690`) and `VirtualAlloc`-backed
  chunk allocator (`sub_368B0`).
* `RefCntObject` (`RefCnt_AddRef`, `RefCnt_Release`, `sub_2B220 Assert_FailW`, `sub_2FF00 Assert_FailA`).
* `Crypto` object vtable (+0x08 optional transform, +0x20 encrypt) via `sub_36490`.
* `Connection::AsyncSend` (`sub_2DCE30`) and IOCP completion (`Session::OnIOEvent`, vtable slot +0x28).
* `Channel` handler vtable slot +0x30 for dispatching a completed (reassembled) packet.
* `LogWrite` levels: 0 = trace/assert, 1 = debug, 3 = notice.

---

## 8. Open questions / UNVERIFIED

* `UNVERIFIED:` exact meaning of the byte patched by `sub_2EC30` (sub-format count adjustment):
  assembly adds `(lowByte(arg) - lowByte(savedEndPtr))` to a byte pointed to by the sub-format
  record and then refreshes the saved pointer with `Packet_GetEnd()`. Whether the byte is a byte
  count, an element count, or a checksum of the appended region cannot be determined without
  runtime tracing.
* `UNVERIFIED:` whether the reassembled packet gets a *fresh* u16 length word or reuses the first
  fragment's. The concatenater clones only the payload after the 6-byte fragment header; the
  subsequent `Channel::OnPacket` path needs a `PacketBuffer` object whose size field is set
  elsewhere (likely by the caller of `sub_2770`).
* `UNVERIFIED:` which of the two crypto contexts at `Session+0x108` / `+0x120` is encrypt vs.
  decrypt; decompiler names are lost, and the vtable+0x08 call is conditional on `param_3 != 0`.
* `UNVERIFIED:` the exact semantics of the second header field on *split* packets (`'i'`, u32):
  evidence shows it is written exclusively by the splitter as the total/fragment flag, but it is
  unclear whether application code ever composes it explicitly (all large-reply formats start
  `"hi"` and set the cursor index to 2).
* `UNVERIFIED:` names/purposes of the small vtable stubs `sub_02200`, `sub_02210`, `sub_02220`,
  `sub_02230`, `sub_5BB60` (purecall), `sub_35C90`, `sub_365A0`; semantics are inferred from their
  two-to-five-instruction bodies.
* `UNVERIFIED:` `Format_SetFormat` (sub_02110) takes a third argument in the vtable call from
  `sub_02440` (`r9 = fmt`, stack `-2`); the decompiled 3-argument signature is sufficient for all
  observed callers, but the extra arguments may be a ("caller tag", "line") diagnostic pair.
* `UNVERIFIED:` whether `u` (u16 alias) is intentionally part of the public format language or a
  dead switch case; both Compose and Decompose handle it.

---

## 9. Reconstruction checklist

1. Define `PacketBuffer` with the exact offsets in §3.1; allocate 0x1000 bytes; keep a TLS pool of
   64 objects; size word at `+0x20`, payload `+0x22`, `+0xfc8` encrypted pointer, `+0xfd0` next.
2. Implement the field engine exactly as pre-verified, **including the `u` alias**, with the same
   overflow/assert behavior and return `bytes & 0xffff`.
3. Implement `FormatCursor` with vtable `PTR_FUN_02870` semantics: `SetFormat(fmt,start)`,
   Add/Sub index (top and sub), `CurrentFormat`, `AdjustCounts`, `SkipRepeatBlockAt`.
4. Implement `PacketUtil` full object (`PTR_LAB_2c570`) with count-slot stack `+0x18`,
   start-index stack `+0x30`, depth `+0x3c`, sub-format records at `+0x40` (0x20 bytes) and
   sub-format top `+0xa0`. BeginRepeat writes u16 0 and advances by 2; EndRepeat clears the
   count slot, decrements depth and skips the block.
5. Implement `Packet_BeginAppend` and the FragmentPacketSplitter so every new 4000-byte buffer
   gets an 8-byte fragment header; first flag = running total, middle = 0xFFFFFFFF, last = 0.
6. Implement the Concatenater with doubling growth, `HeaderBytes()` validation (cmd must match)
   and the three-way FIRST/MORE/END dispatch, including the zero-copy single-fragment path.
7. Implement `Session_SendFmt` → `Session_SendPacket` composition with `fieldCount = -1` and
   capacity `0xf9e`, then encryption hook, then enqueue under the session critical section.
8. Implement receive validation `2 <= size <= 4000 && size <= available`, returning `-1/0/+size`.
9. Reproduce all log/assert strings verbatim (including the typos `opertion`, `ecrypt` and the
   Korean message) with the same file/line tags from §6.
10. Differential-test byte output for: "hh" reply, "hi..." large reply (3 fragments), a nested
    `C` repeat block written via BeginRepeat/EndRepeat, and reassembly of a reordered/duplicate
    fragment (cmd mismatch -> `HeaderBytes` returns -1).
