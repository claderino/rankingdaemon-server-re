# REPORT InfoGate channel (TCP port 22502)

Scope: `InfoGateChannel.cpp.c` (25 functions, RVA 0x06F00..0x08E20) and
`InfoGatePacketHandler.cpp.c` (9 functions, RVA 0x08F00..0x0A830), plus the
interfaces they call in `RankingBoardManager.cpp.c`, `RankingDB.cpp.c`,
`RankingSeason.cpp.c`, `Channel.cpp/.h`, `Packet.cpp`, `PacketUtil.cpp`,
`RankingList.cpp`, `XmlReader_sv64.dll` and `RankingDaemon.cpp.c`.
All analysis is static/disassembly-based (`showfn.py`); no live process was touched.

Log line numbers quoted below are the decimal values of the `line` argument passed to
`LogWrite` (the pseudo-C shows them as hex because Ghidra prints the immediate in hex):
e.g. `0x46` -> `InfoGatePacketHandler.cpp,70`, `0x246` -> `InfoGateChannel.cpp,582`,
which matches the on-disk logs in `D:\log\RankingDaemon\`.

Log levels (framework): 0 = trace, 1 = debug, 3 = notice.

---

## 1. Summary

* The InfoGate port is opened by `RankingDaemon::initNetwork` with
  `FUN_7ff6bf9d0e80(3, configPort, 2, infoGateMgr, &handlerArray, 0)`; `portId = 3`,
  `portNumber` comes from config key `infogate-listen-port` (22502 on the live install).
  Verified in log: `RankingDaemon.cpp,572,(notice),[rankingd], RankingDaemon::initNetwork; open infogate port ok, port:22502`
  and `RankingDaemon.cpp,765,(notice),... opened infogate port successfully, portId:3, portNumber:22502`.
* `InfoGateChannelMgr` owns: a CRITICAL_SECTION, a splay tree keyed by infogate `wid`,
  a count, a command->handler table, a command offset, a secondary (fragment) handler
  table and the one command an *unauthenticated* session is allowed to send.
  Static handler table at RVA `0x9F230`: cmd 1 -> `sub_08F00`, cmd 5 -> `sub_095C0`,
  cmd 8 -> `sub_09930`; all other slots are NULL.
* Authentication is a handshake: an unauthenticated session may only send cmd 1
  (`HandleRankingInfoGate_HelloReq`). It validates packet version 4, `wid`, peer IP and
  internal port against `infogate-list.config.xml`, binds the session to the
  `InfoGateChannel` object, and queues a precomposed season-contents-list packet as the
  hello answer. Every failure is answered with `Session_SendFmt(session,"hh",3,failCode)`.
* Two further handlers serve authenticated sessions: cmd 5 (retrieve ranking list) and
  cmd 8 (retrieve time-attack best record). Their success/reply formats are
  `"hcc..."` via precomposed packet and `"hocciqss"`, respectively; failures are
  `"hccE"` (cmd 7) and `"hoE"` (cmd 10).
* `InfoGateChannelMgr::BroadcastChangedRankingList` pushes `"hcq"` (cmd 4,
  seasonContentsType, changedTime) to every authenticated InfoGate session.
* The XML list is loaded with `XmlReader_sv64.dll` interface version **"13"**; the
  default file is created with 4 UTF-8 lines (declared below).
* Commands observed on the live installation: only cmd 1 (many Hello cycles with
  `wid:10080`, `ip:127.0.0.1`, `port:22100`). Commands 4/5/8 were never seen in the
  supplied log set; their wire formats are reconstructed from the code.

---

## 2. Functions

### 2.1 InfoGateChannel.cpp.c (in address order)

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| 0x06F00 | `bool InfoGateChannel::send(InfoGateChannel* this, const char* fmt, ...)` | get session via vtable slot +0x30; `Session_SendPacket`; release ref; log if session NULL |
| 0x06FA0 | `InfoGateChannelMgr* ctor(InfoGateChannelMgr* this)` | vtable `0x6E270`; init lock; allocate splay sentinel (0x30 bytes) at +0x38; zero +0x40/+0x50/+0x58/+0x60/+0x68 |
| 0x07040 | `InfoGateChannelMgr* dtor(InfoGateChannelMgr* this)` | calls sub_07060, returns this |
| 0x07060 | `void sub_7060(InfoGateChannelMgr* this)` | free all tree nodes, sentinel, delete CRITICAL_SECTION, vtable `0x6BB70`, log "finalized" |
| 0x070F0 | `void sub_70F0(InfoGateChannelMgr* this)` | finalize: for each tree node release channel payload, unlink/free all nodes, count=0, log finalized |
| 0x07220 | `bool LoadXmlInfoGateList(const wchar_t* xmlFile, InfoGateEntry*** outList, int* outCount)` | dynamic-load `XmlReader_sv64.dll`, check version "13", parse `<infogate wid=... ip-address=... internal-port=.../>`, build {wid,ip,port} array |
| 0x07830 | `bool RegisterConfigList(InfoGateChannelMgr* mgr, InfoGateEntry** list, int count)` | for each config entry: find/create `InfoGateChannel`, update ip/port or register, log added/changed/complete |
| 0x07A20 | `bool LoadInfoGateList(InfoGateChannelMgr* mgr, const wchar_t* xmlFile)` | wrapper: sub_07220 then sub_07830, free list, log load ok / "[daemon-list], load fail" (startup path; called from `RankingDaemon::initNetwork` at RVA 0x1674A) |
| 0x07B80 | `bool ReloadInfoGateList(InfoGateChannelMgr* mgr, const wchar_t* xmlFile)` | same as 0x07A20 but failure log is "[infogatemgr], infogate load fail; load xml fail"; called from `RankingDaemon::reload` (RVA 0x176C0) at RVA 0x178EA |
| 0x07CE0 | `bool InfoGateChannelMgr::BroadcastChangedRankingList(this, u8 seasonContentsType)` | under lock, for every tree node with a session, `sub_31CD0(channel->session,"hcq",4,seasonContentsType)`; log ok |
| 0x07EB0 | `bool CreateDefaultInfoGateXml(const wchar_t* path)` | CreateFileW(CREATE_NEW), write 4 default XML lines, create missing directories with SHCreateDirectoryExW, log errors |
| 0x081D0 | `void WriteXmlLine(HANDLE h, const wchar_t* fmt, ...)` | vswprintf -> WideCharToMultiByte(CP_UTF8) -> WriteFile |
| 0x083A0 | `int RegisterInfoGate(InfoGateChannelMgr* mgr, InfoGateChannel* ch)` | insert into splay tree keyed by ch->wid (+0x28); return 0 ok / 3 duplicate / 1 null |
| 0x084F0 | `InfoGateChannel* FindInfoGate(InfoGateChannelMgr* mgr, u16 wid)` | tree lookup (AddRef on hit), returns NULL if absent |
| 0x085A0 | `int ReplaceInfoGate(InfoGateChannelMgr* mgr, InfoGateChannel* newCh)` | unlink old node with same wid, insert new, AddRef, release old |
| 0x086F0 | `bool OnAccept(void* port, Session* s)` | log "[infogate], ..., accept" (notice) |
| 0x08740 | `bool OnConnect(void* port, Session* s)` | log assert "connect, invalid call" (should never be called) |
| 0x087C0 | `void OnClose(void* port, Session* s)` | if channel bound: log close with wid, unlink channel (`vtable+0x28`); else log "close without channel" |
| 0x088C0 | `bool InfoGateChannelMgr::PacketHandler(this, Session* s, Packet* p)` | command dispatch, auth check, handle start/end logs |
| 0x08BA0 | `void TreeClear(subtree* t)` | recursive free of all nodes of tree rooted at t->right |
| 0x08C30 | `void TreeFreeNodes(subtree* t, node* n)` | recursive helper used by 0x08BA0/0x08D00 |
| 0x08CA0 | `void TreeLinkLeft(subtree* t, node* n)` | splay-tree insertion/link helper |
| 0x08D00 | `node** TreeErase(subtree* t, node** result, node* first, node* last)` | splay-tree erase range helper |
| 0x08DE0 | `u32* CopyTriples(u32* begin, u32* end, u32* dst)` | copy 3-dword config records |
| 0x08E20 | `wchar_t* InfoGateChannel::GetName(InfoGateChannel* this)` | returns `this+0x50` under lock (asserts on NULL lock) |

### 2.2 InfoGatePacketHandler.cpp.c (in address order)

| RVA | Inferred C++ signature | Request command / purpose |
|---|---|---|
| 0x08F00 | `bool HandleRankingInfoGate_HelloReq(Session* s, Packet* p)` | cmd 1; authenticate infogate |
| 0x095C0 | `bool HandleRankingInfoGate_RetrieveRankingListReq(Session* s, Packet* p)` | cmd 5; send prepared ranking list packet |
| 0x09930 | `bool HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq(Session* s, Packet* p)` | cmd 8; send best record |
| 0x0A5B0 | `void* ClearRankingInfoA(void* p)` | memset-style initializer, structure A (offsets up to 0x3F4) |
| 0x0A690 | `void* ClearRankingInfoB(void* p)` | initializer, structure B (sets u32 at +0x42 to 0x10000) |
| 0x0A790 | `int sub_0A790(void* p)` | `return p->ptr ? 4000 - *p->ptr : 0` (field +8) |
| 0x0A7B0 | `void sub_0A7B0(void* p)` | bump counter at `p+0x5C` or `p+0xA0+idx*0x20`, and short at `p+0x60+idx*8` |
| 0x0A810 | `int sub_0A810(void* p)` | `return p->ptr ? 4000 - *p->ptr : 0` (field +0x10) |
| 0x0A830 | `void sub_0A830(JobContext* p)` | JobContext ctor: vtable `0x6CCC0`, free job list, reset |

### 2.3 Related external functions referenced

| RVA | Module | Role |
|---|---|---|
| 0x1EC30 | RankingDB.cpp | `FindRankingListByKey(SRWLOCK* db, out, u8 seasonContentsType, u8 job)`; key = `(job<<8)|seasonContentsType`; returns refcounted list-info object |
| 0x1E720 | RankingDB.cpp | `RebuildAllRankingLists(db, count, listInfoArray)`; after swap calls BroadcastChangedRankingList for each seasonContentsType; composes list packet via 0x1E3F0 |
| 0x1E3F0 | RankingDB.cpp | composes `"hiccqCicshqsqqq;"` packet using PacketUtil format container |
| 0x31CD0 | Channel.h | `SendFmt(channel, fmt, ...)` = get session + `Session_SendPacket` |
| 0x31D30 | Channel.h | `SendPrecomposed(channel, packetHolder)` = get session + copy `holder->+0x10` into session's queue |
| 0x31DC0 | Channel.h | close/unlink channel's session |
| 0x31A20 / 0x31C90 / 0x6EC0 | Channel.cpp / GamePacketHandler.cpp | Channel vtable: setSession / getSession (AddRef) / getWid |
| 0x212C0 | RankingSeason.cpp | `RankingSeasonManager::FetchCurrentSeasonContentsList` (hello answer packet producer) |
| 0x14280 | RankingBoardManager.cpp | `RankingBoardManager::GetRankingLogSummary` |
| 0x14720 | RankingBoardManager.cpp | `RankingBoardManager::FetchRankingList` (periodic rebuild trigger) |
| 0x2C7D0 / 0x35CC0 / 0x36050 | Packet.cpp / PacketBuffer.cpp | `Packet_Decompose`, `Packet_ComposeFields`, `Packet_DecomposeFields` |
| 0x2E6F0 / 0x2E9C0 | PacketUtil.cpp | BeginRepeat / EndRepeat (C block count patching) |
| 0x1FD0 | ThreadFreePacketPump.cpp | dispatch via secondary handler tables |
| 0x312D0 | Network.cpp | wide string -> `inet_addr` |

---

## 3. Data structures

### 3.1 InfoGateChannelMgr (object at `g_daemon+0x810`, RVA 0xA0B68 for `g_daemon`)

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | vtable* | `0x6E270` (ctor) / `0x6BB70` (dtor) |
| +0x08 | CRITICAL_SECTION | lock protecting tree and registration (40 bytes: +8..+0x2F) |
| +0x30 | splay wrapper | tree object; root pointer is at +0x38 (arg to `FUN_1F280` is `this+0x30`, which reads `[+8]` = +0x38) |
| +0x38 | node* | sentinel/root node of the splay tree keyed by `wid` |
| +0x40 | u64 | count of registered infogates (logged as final-count) |
| +0x50 | fn** | handler table base = RVA `0x9F230` |
| +0x58 | int | command offset = 0 |
| +0x60 | fn** | secondary/fragment handler table base = RVA `0xA0B00` |
| +0x68 | int | command allowed for unauthenticated sessions = 1 |

Vtable at RVA `0x6E270` (each slot = 8-byte function pointer):

| Slot | RVA | Function |
|---|---|---|
| +0x00 | 0x07040 | destructor wrapper |
| +0x08 | 0x3D450 | framework ref/release helper |
| +0x10 | 0x3D450 | framework ref/release helper |
| +0x18 | 0x086F0 | OnAccept |
| +0x20 | 0x08740 | OnConnect (invalid call) |
| +0x28 | 0x087C0 | OnClose |
| +0x30 | 0x088C0 | PacketHandler |

### 3.2 Splay-tree node (allocated 0x30 bytes, shared with RankingList code)

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | node* | left |
| +0x08 | node* | right |
| +0x10 | node* | parent |
| +0x18 | u16 | key (for InfoGate tree: `wid`) |
| +0x20 | void* | payload (`InfoGateChannel*` for manager tree; AddRef'd on insert/lookup) |
| +0x28 | u16 | user field (0 for new InfoGate nodes) |
| +0x29 | u8 | sentinel flag (1 = sentinel) |

`FindInfoGate` (0x084F0) walks from `root->right` comparing `node->key` (u16).
`RegisterInfoGate` (0x083A0) uses `FUN_1F280(manager+0x30, {wid, channel})` to allocate
a node and `FUN_1EEA0` to insert it; on duplicate it returns 3.

### 3.3 InfoGateChannel object (allocated 0x38 bytes from the global allocator at `DAT_7ff6bfa405a0`)

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | vtable* | `0x6E230` |
| +0x04 | int | 1 |
| +0x08 | int | 10 |
| +0x10 | void* | 0 |
| +0x18 | Session* | bound session (Channel base field; GetSession checks this) |
| +0x20 | u16 | 0 |
| +0x21 | u8 | channel flag (used by Channel::GetSession via `+0x21 == 0`) |
| +0x28 | u16 | `wid` (from XML `wid`, decimal) |
| +0x2C | u32 | internal IP in network byte order (`inet_addr`) |
| +0x30 | u16 | internal port (from XML `internal-port`, decimal) |

Vtable at RVA `0x6E230` (InfoGateChannel):

| Slot | RVA | Function / inferred meaning |
|---|---|---|
| +0x00 | 0x06ED0 | constructor (calls Channel base ctor 0x31990) |
| +0x08 | 0x01100 | framework |
| +0x10 | 0x03350 | framework |
| +0x18 | 0x01110 | framework |
| +0x20 | 0x31A20 | `Channel::setSession` (asserts session != 0 and no current session; sets channel+0x18 and session+0xc0) |
| +0x28 | 0x31AE0 | unlink/clear session |
| +0x30 | 0x31C90 | `Channel::getSession` (AddRef if session and flag +0x21 == 0) |
| +0x38 | 0x06EC0 | `return (i16)this->wid` |

### 3.4 Session fields used by this channel

| Offset | Meaning |
|---|---|
| +0x18 | CRITICAL_SECTION protecting outgoing packet queue |
| +0x40 | connection object; `*(in_addr*)(conn+0x10)` = peer IP used for Hello validation |
| +0x68 | session id (u64). high 32 bits = portId (3 for infogate), low 32 = sessionIndex. Logged as `0x0000000300000001` etc. |
| +0xC0 | bound `InfoGateChannel*` (or NULL). Non-NULL + `+0xD0 == 0` means "authenticated" in handlers |
| +0xD0 | u8 status flag; must be 0 for auth |
| +0x108, +0x120 | session send-pool pointers used by `FUN_7ff6bf9d6490` |

### 3.5 Config record (XML list element)

Array of 12-byte records produced by `FUN_7ff6bf9a7220`:
`{u16 wid @0; u32 ip @4; u16 internalPort @8; 2 bytes pad}`.
The live file `D:\service\RankingDaemon\config\infogate-list.config.xml` contains:

```
<?xml version='1.0' encoding='UTF-8'?>
<infogate-list>
    <!-- <infogate wid='[infogate-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->
    <infogate wid='10080' ip-address='127.0.0.1' internal-port='22100'/>
</infogate-list>
```

### 3.6 Packet engine facts used here (from AGENT_BRIEF, verified in disasm)

`Packet_Decompose(packet,fmt,...)` reads from `packet->buffer+2`, max `bufferLength-2`.
Therefore the **first field of every request format string is the command id** (also
read independently by the dispatcher at `buffer+2`).
`Packet_ComposeFields` takes a format string and a *char count*; `PacketUtil`'s format
container holds `"hiccqCicshqsqqq;"` with an index that starts at 2 and is advanced by
the count after each compose call (so the first two chars `h`,`i` are never written by
that maker).

---

## 4. Externally visible behaviour

### 4.1 Command dispatch and auth rules

`InfoGateChannelMgr::PacketHandler(0x088C0)`:

1. If `session == 0` or `packet == 0`: assert (level 0, `InfoGateChannel.cpp,611`)
   `"== CRASH == [%s], %s; handle packet failed; invalid parameter"`.
2. `cmdPtr = (short*)(packet->buffer + 2)`; if NULL (`packet->buffer == 0`):
   level 0, line 618:
   `"[%s], %s; invalid packet; command is null, cmd:0x%p, sessionId:0x%I64X, portId:%u, sessionIndex:%u"`
   (cmd printed as 0, then session id, portId = high dword, sessionIndex = low dword).
3. `cmd = (u16)*cmdPtr`. `wid = getWid(channelOfSession)` via `FUN_7ff6bf9ce010`
   (returns 0 if session has no channel).
4. Handler table: `if (cmd >= mgr->cmdOffset(0)) { idx = cmd - 0; if (table[idx] != 0) dispatch; }`
   Otherwise / NULL slot: level 0, line 620:
   `"[infogate], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d"`.
5. If session has **no** channel (not authenticated):
   * allowed only when `cmd == mgr->unauthCmd(+0x68) == 1`;
   * otherwise level 0, line 643:
     `"[infogate], 0x%.16I64X, %I64d, invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u"`;
     no reply is sent.
   * On allowed cmd: level 1 log line 638 `"... handle start, cmd:%d"`, call handler,
     level 1 log line 640 `"... handle end, cmd:%d"`, return handler result.
6. If session **has** a channel: call framework `sub_1FD0(iocp, session, packet, cmd, cmdOffset=0,
   table1=+0x50, table2=+0x60)`. `sub_1FD0` checks table2 first, then table1; table2 is
   empty in the dump (RVA 0xA0B00 all zeros), so table1 handlers run. No handle start/end
   log in this path (the logs observed on the live install are all pre-auth Hello cycles).

Handler table at RVA `0x9F230`, cmd offset 0 (qwords at `0x9F230 + 8*cmd`):

| cmd | handler RVA | name |
|---|---|---|
| 0 | 0 | (none) |
| 1 | 0x08F00 | `HandleRankingInfoGate_HelloReq` |
| 2,3,4 | 0 | (none) |
| 5 | 0x095C0 | `HandleRankingInfoGate_RetrieveRankingListReq` |
| 6,7 | 0 | (none) |
| 8 | 0x09930 | `HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq` |
| 9..11 | 0 | (none) |

Note: the adjacent static table at RVA `0x9F290` is the *game* port handler table
(cmd 1 -> 0x05710 etc.); it is not used by InfoGate.

### 4.2 Wire-format tables (InfoGate port)

All fields little-endian; `c` = u8, `h`/`E`/`U`/`C` = u16, `i` = u32, `q` = u64,
`o` = 16 raw bytes (GUID/uuid), `s` = u16 charCount + UTF-16LE.

| cmd | direction | format string | fields (type + meaning) | notes |
|---|---|---|---|---|
| 1 | C->S | `hhhh` | h cmd=1; h version (must be **4**); h infogate `wid`; h internal port | Hello request; IP is *not* in packet, taken from socket peer |
| 3 | S->C | `hh` | h cmd=3; h fail code | Hello error answer. Codes: 2 = decompose fail / service unavailable / not capable; 3 = season-list fetch fail; 7 = version mismatch; 9 = IP mismatch; 10 = port mismatch; 11 = session already exists |
| (hello OK) | S->C | *precomposed packet* produced by `RankingSeasonManager::FetchCurrentSeasonContentsList` | UNVERIFIED: exact field list/cmd of that packet | sent by pushing packet at `holder[2]` into session queue under session lock; no fail code |
| 4 | S->C | `hcq` | h cmd=4; c seasonContentsType; q changedTime (Unix time, e.g. `0x64C8CFD0`) | BroadcastChangedRankingList; sent to all authenticated infogate sessions |
| 5 | C->S | `hcc` | h cmd=5; c seasonContentsType; c job | Retrieve ranking list request |
| 7 | S->C | `hccE` | h cmd=7; c seasonContentsType; c job; E fail code (**2**) | ranking-list failure reply |
| (list OK) | S->C | `hiccqCicshqsqqq;` (precomposed in RankingList maker) | see 4.3 below | sent from `listInfo+0x10` via `sub_31D30` |
| 8 | C->S | `hocciq` | h cmd=8; o tid GUID (16 bytes); c seasonContentsType; c job; i rankingPerJob; q guildMemberPcId | Retrieve time-attack best record request |
| 9 | S->C | `hocciqss` | h cmd=9; o tid (echoed); c seasonContentsType; c job; i rankingPerJob; q guildMemberPcId; s rankerName (wchar buf 33); s bestRecord (wchar buf 407) | success reply |
| 10 | S->C | `hoE` | h cmd=10; o tid (echoed); E fail code | best-record failure. Codes: 14 (0xE) service unavailable; 15 (0xF) invalid param / invalid seasonContentsType; 16 (0x10) GetRankingLogSummary fail; 17 (0x11) guild member lookup fail |

### 4.3 Ranking-list reply structure

The packet is precomposed by `FUN_7ff6bf9be3f0` (RVA 0x1E3F0) from the single static
format string at RVA `0x808E0`:

```
hiccqCicshqsqqq;
```

`PacketUtil` format index starts at **2**, so the maker writes:

* first call, count 3 -> chars `c c q`: `c` seasonContentsType, `c` job, `q` changedTime
  (`_time64` at `allocContentsRankingListInfo`, 0x14720-side);
* `PacketUtil_BeginRepeat` writes the 2-byte element count for the `C` at index 5;
* per element, second call, count 9 -> chars `i c s h q s q q q` with values observed in
  assembly at 0x1E58A (index, u8 from `sub_5440`, `sub_8E20` name pointer,
  `sub_1E080` u16, `sub_1E170` u64, `sub_1E260` pointer, top-ranker qword at +0,
  `sub_5530` results x2);
* `PacketUtil_EndRepeat` patches the count, final `;` closes the block.

| position | char | type | meaning |
|---|---|---|---|
| 0 | h | u16 | cmd of ranking-list answer (value UNVERIFIED; not written by this maker) |
| 1 | i | u32 | seasonContentsType (value UNVERIFIED; not written by this maker) |
| 2 | c | u8 | seasonContentsType |
| 3 | c | u8 | job |
| 4 | q | u64 | changedTime |
| 5 | C | u16 | element count |
| per element 0 | i | u32 | entry index (1-based counter in FUN_1E3F0) |
| per element 1 | c | u8 | value of top-ranker byte at +0x94 (`sub_5440`) |
| per element 2 | s | UTF-16 | ranker name (`sub_8E20` -> object+0x50) |
| per element 3 | h | u16 | seasonContentsType (from caller param_2) |
| per element 4 | q | u64 | score/value A (`sub_1E170`) |
| per element 5 | s | UTF-16 | second string (`sub_1E260` result) |
| per element 6 | q | u64 | score/value B (top-ranker struct +0) |
| per element 7 | q | u64 | score/value C (`sub_5530` result 2) |
| per element 8 | q | u64 | score/value D (`sub_5530` result 1) |
| end | `;` | - | end of C block |

UNVERIFIED: exact semantic names of the nine per-entry values and the values of the
first two header fields; the code only proves their types/order.

### 4.4 Per-session / per-channel state

* Session is "authenticated" iff `session->channel(+0xC0) != 0` **and**
  `*(u8*)(session+0xD0) == 0`. `FUN_7ff6bf9ce010` (0x2E010) takes an AddRef on the
  channel for dispatch; if the test fails it returns NULL and the "not authorized"
  rule applies.
* `Channel::setSession` (0x31A20) sets `channel->session(+0x18) = s` and, if
  `s->channel` was NULL, sets `s->channel = channel`.
* `OnClose` (0x087C0) logs `close` with the wid from `vtable+0x38`, then calls
  `vtable+0x28` (unlink session) and releases it.

### 4.5 Config loading, registration, broadcast

* `FUN_7ff6bf9a7220` dynamic-loads `XmlReader_sv64.dll`, gets
  `GetInterfaceVersion`, `CreateXmlReader`, `DestroyXmlReader`; requires
  `_wcsicmp(version,L"13")==0`; calls XML reader vtable slot 0 (init), slot +0x30
  (open file), +0x10 (root), +8 (first child), +0x58 (next sibling), +8 on the child
  (end test), +0x18 (element name), +0x40 (attribute by name: `wid`, `ip-address`,
  `internal-port`), +0x20 (line number). `wid`/port via `_wtoi`, IP via `inet_addr`.
* `FUN_7ff6bf9a83a0` registers a channel in the tree; duplicate -> 3 and log
  "already exists". `FUN_7ff6bf9a7830` decides by lookup: if a channel with that wid
  exists, its IP and port are overwritten and the "ip/port changed" log is emitted;
  otherwise a new `InfoGateChannel` is allocated and registered ("added" log).
* `BroadcastChangedRankingList` holds the manager lock, walks every tree node, and for
  each node with non-NULL payload calls `sub_31CD0(payload,"hcq",4,seasonContentsType)`;
  level-1 log line 373.

### 4.6 Log lines (format strings verbatim, with level and line)

`InfoGatePacketHandler.cpp`:

| Lvl | Line | Format |
|---|---|---|
| 0 | 43 | `[%s], %s; already authed session, session:0x%.16I64X` |
| 0 | 49 | `[%s], %s; failed to decompose packet` |
| 0 | 58 | `[%s], %s; invalid packet version, infogate-id:%d, ranking-infogate-packet-version:%d, client version:%d` |
| 0 | 65 | `[%s], %s; service not available, infogate-packet-version:%d, infogate-id:%d, internal-port:%d` |
| 1 | 70 | `[%s], %s; decomposed packet, infogate-packet-version:%d, infogate-id:%d, internal-port:%d` |
| 0 | 75 | `[%s], %s; register infogate fail, not capable infogate, infogate-id:%d` |
| 0 | 85 | `[%s], %s; register infogate fail, ip validation fail, infogate-id:%d, ip:%s, required-ip:%s ` |
| 0 | 94 | `[%s], %s; register infogate fail, port validation fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ` |
| 0 | 103 | `[%s], %s; register infogate fail, session already exists, old-session:0x%016I64X` |
| 0 | 108 | `== CRASH == [%s], %s; replace infogate channel fail, infogateId:%d` (plus Assert_FailW) |
| 1 | 112 | `[%s], %s; close old session, old-session:0x%016I64X` |
| 0 | 126 | `[%s], %s; register infogate fail, fetch current season contents list fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ` |
| 3 | 134 | `[%s], %s; hello success, infogateId:%d, ip:%s` |
| 0 | 144 | `[%s], %s; 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X` |
| 0 | 158/167/176 | `[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, seasonContentsType:%d` (three call sites; format identical) |
| 0 | 192 | `[%s], %s; 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X` |
| 0 | 208 | `[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s` |
| 0 | 215 | same text with `invalid param, ` |
| 0 | 223 | same text with `invalid season contents type time attack, ` |
| 0 | 234 | same text with `service not available, ` |
| 0 | 242 | same text with `failed to get log summary, ` |
| 0 | 253 | same text with `failed to get guild member, ` |
| 0 | 276 | same text with `send fail, ` |
| 1 | 274 | same text with `send ok, ` |

All these use tag `L"infogate"` and function name as shown; observed on disk e.g.
`InfoGatePacketHandler.cpp,70,(debug),[infogate], HandleRankingInfoGate_HelloReq; decomposed packet, infogate-packet-version:4, infogate-id:10080, internal-port:22100`.

`InfoGateChannel.cpp`:

| Lvl | Line | Format |
|---|---|---|
| 0 | 39 | `[%s], %s; session is null, wid:%d` |
| 1 | 124 | `[infogatemgr], infogate session manager finalized` |
| 0 | 131 | `[infogatemgr], setup infogate list fail, invalid xmlfile` |
| 0 | 152 | `[infogatemgr], setup infogate list fail, %s missing` |
| 0 | 159 | `[infogatemgr], setup infogate list fail, create xmlreader fail` |
| 0 | 166 | `[infogatemgr], setup infogate list fail, xml version mismatch, current-version:%s, load-version:%s` |
| 0 | 172 | `[infogatemgr], setup infogate list fail, init xmlreader fail` |
| 0 | 179 | `[infogatemgr], setup infogate list fail, read xml file fail` |
| 0 | 207 | `[infogatemgr], setup infogate list exception, invalid attribute value, line:%d` |
| 0 | 220 | `[infogatemgr], setup infogate list exception, unknown element '%s', line:%d` |
| 3 | 239 | `[infogatemgr], setup infogate list with xml complete, xml:%s` |
| 0 | 261 | `[infogatemgr], setup infogate list fail, null list` |
| 3 | 279 | `[infogatemgr], infogate #%d's ip/port changed, ip:%s, port:%d` |
| 3 | 288 | `[infogatemgr], infogate #%d added, ip:%s, port:%d` |
| 3 | 294 | `[infogatemgr], setup infogate list complete, infogate-count:%d` |
| 0 | 305 | `[daemon-list], load fail; load xml fail` (only in 0x07A20) |
| 3 | 322 | `[infogatemgr], infogate load ok, final-count:%d, xml:%s` |
| 0 | 333 | `[infogatemgr], infogate load fail; load xml fail` (only in 0x07B80) |
| 3 | 350 | `[infogatemgr], infogate load ok, final-count:%d, xml:%s` |
| 1 | 373 | `[%s], %s; ok, seasonContentsType:%d, changedTime:0x%I64X` |
| 0 | 382 | `== CRASH == [infogatemgr], create infogate list xml fail, invalid parameter` (+Assert_FailW) |
| 0 | 393 | `[infogatemgr], create infogate list xml fail, create file fail` (LogWrite0, appends system error) |
| 0 | 405 | `[infogatemgr], create infogate list xml fail, analyze path fail` |
| 0 | 411 | `[infogatemgr], create infogate list xml fail, not fully qualified file name, xml:%s` |
| 0 | 417 | `[infogatemgr], create infogate list xml fail, make path fail` |
| 0 | 423 | `[infogatemgr], create infogate list xml fail, make directory fail` (LogWrite0) |
| 0 | 430 | `[infogatemgr], create infogate list xml fail, create file fail` (LogWrite0) |
| 0 | 477 | `[infogatemgr], register infogate fail; null infogate parameter` |
| 1 | 493 | `[infogatemgr], infogate registered, wid:%d, ip:%s, port:%d` |
| 0 | 497 | `[infogatemgr], register infogate fail; already exists, req-wid:%d, req-ip:%s, req-port:%d` |
| 0 | 551 | `[infogatemgr], replace infogate fail; null parameter` |
| 3 | 582 | `[infogate], 0x%.16I64X, %I64d, accept` |
| 0 | 588 | `== CRASH == [infogate], 0x%.16I64X, %I64d, connect, invalid call` (+Assert_FailW) |
| 3 | 599 | `[infogate], 0x%.16I64X, %I64d, close` |
| 3 | 604 | `[infogate], 0x%.16I64X, %I64d, close without channel` |
| 0 | 611 | `== CRASH == [%s], %s; handle packet failed; invalid parameter` (+Assert_FailW) |
| 0 | 618 | `[%s], %s; invalid packet; command is null, cmd:0x%p, sessionId:0x%I64X, portId:%u, sessionIndex:%u` |
| 0 | 620 | `[infogate], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d` |
| 1 | 638 | `[infogate], 0x%.16I64X, %I64d, handle start, cmd:%d` |
| 1 | 640 | `[infogate], 0x%.16I64X, %I64d, handle end, cmd:%d` |
| 0 | 643 | `[infogate], 0x%.16I64X, %I64d, invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u` |

Startup sequence observed in logs (line numbers match the table):
`...107,(debug),[infogatemgr], infogate session manager initialized, packet-handler-list:00007FF710FBF230, cmd-offset:0`
(`InfoGateChannel.cpp,107`, emitted from `RankingDaemon.cpp.c` with args table=`0x9F230`, offset=0),
then 239 setup complete, 493 registered, 288 added, 294 complete, 322 load ok, then port 22502 opened.

---

## 5. Algorithms (C-like pseudocode)

### 5.1 `HandleRankingInfoGate_HelloReq` (0x08F00)

```c
bool HelloReq(Session *s, Packet *p) {
    if (s->channel && s->statusFlag == 0) {
        AddRef(s->channel);
        LogWrite(0,"InfoGatePacketHandler.cpp",43,
                 "[%s], %s; already authed session, session:0x%.16I64X",
                 "infogate","HandleRankingInfoGate_HelloReq", s->id);
        return false;                       // no reply
    }
    u16 cmd, version, wid, port;
    if (Packet_Decompose(p,"hhhh",&cmd,&version,&wid,&port) == 0) {
        LogWrite(0,"InfoGatePacketHandler.cpp",49,"[%s], %s; failed to decompose packet",...);
        Session_SendFmt(s,"hh",3,2);          // cmd 3, fail 2
        return false;
    }
    if (version != 4) {
        LogWrite(0,"InfoGatePacketHandler.cpp",58,
                 "[%s], %s; invalid packet version, infogate-id:%d, ranking-infogate-packet-version:%d, client version:%d",
                 "infogate", __func__, wid, 4, version);
        Session_SendFmt(s,"hh",3,7);          // fail 7
        return false;
    }
    if (!g_daemon->serviceAvailable /* +0x800 == 0 */) {
        LogWrite(0,"InfoGatePacketHandler.cpp",65,"... service not available, ...",4,wid,port);
        Session_SendFmt(s,"hh",3,2);
        return false;
    }
    LogWrite(1,"InfoGatePacketHandler.cpp",70,"... decomposed packet, ...",4,wid,port);
    InfoGateChannel *ch = FindInfoGate(g_daemon->infoGateMgr, wid);   // 0x084F0
    if (!ch) { LogWrite(0,...,75,"... not capable infogate, infogate-id:%d",wid);
               Session_SendFmt(s,"hh",3,2); return false; }

    in_addr peer = *(in_addr*)(s->connection + 0x10);
    if (ch->ip != peer.s_addr) {
        wchar_t a[16], b[16];
        wcscpy_s(a,15,IpToWideString(peer));
        wcscpy_s(b,15,IpToWideString(ch->ip));
        LogWrite(0,...,85,"... ip validation fail, infogate-id:%d, ip:%s, required-ip:%s ", wid,a,b);
        Session_SendFmt(s,"hh",3,9); Release(ch); return false;
    }
    if (ch->port != port) {
        LogWrite(0,...,94,"... port validation fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ",
                 wid, IpToWideString(peer), port, ch->port);
        Session_SendFmt(s,"hh",3,10); Release(ch); return false;
    }
    Session *old = ch->vtable->getSession(ch);      // slot +0x30 (AddRef)
    if (old) {
        LogWrite(0,...,103,"... session already exists, old-session:0x%016I64X", old->id);
        InfoGateChannel *nc = AllocInfoGateChannel(); // 0x38 bytes, vtable 0x6E230
        nc->wid=ch->wid; nc->ip=ch->ip; nc->port=ch->port; nc->fields=...;
        if (!ReplaceInfoGate(mgr,nc)) {
            LogWrite(0,...,108,"== CRASH == ... replace infogate channel fail, infogateId:%d", ch->wid);
            Assert_FailW(...);                      // invariant
        }
        CloseChannel(old);                          // sub_31DC0
        LogWrite(1,...,112,"... close old session, old-session:0x%016I64X", old->id);
        Session_SendFmt(s,"hh",3,11);
        Release(old); Release(nc); Release(ch);
        return false;
    }
    PacketHolder holder[5] = {0};                   // local_b8
    if (!RankingSeasonManager__FetchCurrentSeasonContentsList(g_daemon->seasonMgr, holder)) {
        LogWrite(0,...,126,"... fetch current season contents list fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ",
                 wid, IpToWideString(peer), port, ch->port);
        Session_SendFmt(s,"hh",3,3);
        Release(ch); Packet_Release(holder); return false;
    }
    ch->vtable->setSession(ch, s);                  // slot +0x20 (0x31A20)
    CopyPacketToSession(holder[2], s->pool108, s->pool120);   // FUN_7ff6bf9d6490
    EnterCriticalSection(&s->lock18);
    QueuePacket(s, &holder[4]);                     // FUN_7ff6bf9ce4e0: hello OK packet
    LeaveCriticalSection(&s->lock18);
    LogWrite(3,...,134,"[%s], %s; hello success, infogateId:%d, ip:%s",
             "infogate",__func__, ch->wid, IpToWideString(ch->ip));
    Release(ch); Packet_Release(holder);
    return true;
}
```

Notes: IP/required-IP log uses `IpToWideString(peer)` first and `IpToWideString(ch->ip)`
second (assembly 0x9152/0x9169 and 0x91B7/0x91A0). The fail code 2 is used for
decompose failure, service-not-available and not-capable; fail 3 for season-list
failure; 7/9/10/11 as above.

### 5.2 `HandleRankingInfoGate_RetrieveRankingListReq` (0x095C0)

```c
bool RetrieveRankingListReq(Session *s, Packet *p) {
    if (!s->channel || s->statusFlag != 0) {
        LogWrite(0,...,144,"[%s], %s; 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X",
                 "infogate",__func__, s->id, 0, s->id);
        return false;
    }
    AddRef(s->channel); InfoGateChannel *ch = s->channel;
    u16 cmd; u8 season, job;
    if (Packet_Decompose(p,"hcc",&cmd,&season,&job) == 0) {
        LogWrite(0,...,158,"... decompose packet fail, cmd:%d, wid:%d, seasonContentsType:%d",
                 cmd, ch->wid, season);
        Release(ch); return false;                 // no reply
    }
    if (!g_daemon->rankingListDb /* +0x840 */) {
        LogWrite(0,...,167,"[same format]",cmd,ch->wid,season);
        InfoGateChannel__send(ch,"hccE",7,season,job,2);
        Release(ch); return false;
    }
    RankingListInfo *info = NULL;
    FindRankingListByKey(g_daemon->rankingListDb, &info, season, job);  // 0x1EC30
    if (!info) {
        LogWrite(0,...,176,"[same format]",cmd,ch->wid,season);
        InfoGateChannel__send(ch,"hccE",7,season,job,2);
        Release(ch); return false;
    }
    SendPrecomposed(ch, info + 0x10);              // sub_31D30; sends prepared "hiccqCicshqsqqq;" packet
    Release(info); Release(ch);
    return true;
}
```

Note: the first three log call sites use the same text "decompose packet fail, ..."
even for the two later failures (copy/paste in the original binary); the local line
numbers are 158, 167 and 176 respectively.

### 5.3 `HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq` (0x09930)

```c
bool RetrieveBestRecordReq(Session *s, Packet *p) {
    if (!s->channel || s->statusFlag != 0) {
        LogWrite(0,...,192,"... not authed session, session:0x%.16I64X", s->id);
        return false;
    }
    AddRef(s->channel); ch = s->channel;
    u16 cmd; u8 tid[16], season, job; u32 rankingPerJob; u64 guildMemberPcId;
    wchar_t rankerName[33] = {0}, bestRecord[407] = {0};
    if (Packet_Decompose(p,"hocciq",&cmd,tid,&season,&job,&rankingPerJob,&guildMemberPcId) == 0) {
        LogWrite(0,...,208,"... decompose packet fail, cmd:%d, wid:%d, tid:%08X-..., seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
                 cmd, ch->wid, tid..., season, job, rankingPerJob, guildMemberPcId, rankerName, bestRecord);
        Release(ch); return false;                 // no reply
    }
    bool badTid = (all 16 tid bytes == 0);
    bool badJob = (job <= 0);                      // signed char <= 0
    bool badCount = (rankingPerJob <= 0 && guildMemberPcId == 0);
    if (badTid || badJob || badCount) {
        LogWrite(0,...,215,"... invalid param, ...", same args);
        InfoGateChannel__send(ch,"hoE",10,tid,15);
        Release(ch); return false;                 // fail 15
    }
    if (season != 6) {                             // time attack only
        LogWrite(0,...,223,"... invalid season contents type time attack, ...");
        InfoGateChannel__send(ch,"hoE",10,tid,15);
        Release(ch); return false;                 // fail 15
    }
    if (job > 0) {
        if (!g_daemon->rankingBoardMgr /* +0x828 */) {
            LogWrite(0,...,234,"... service not available, ...");
            InfoGateChannel__send(ch,"hoE",10,tid,14);  // fail 14
            Release(ch); return false;
        }
        if (!RankingBoardManager__GetRankingLogSummary(g_daemon->rankingBoardMgr, &localStruct)) {
            LogWrite(0,...,242,"... failed to get log summary, ...");
            InfoGateChannel__send(ch,"hoE",10,tid,16);  // fail 16
            Release(ch); return false;
        }
    } else {
        // job <= 0 is rejected above; the remaining branch is unreachable in practice
    }
    // obtain guild member object by guildMemberPcId (sub_115C0 with flag 1)
    GuildMember *gm = LookupGuildMember(g_daemon->playerMgr /* +0x820 */, guildMemberPcId);
    if (!gm) {
        LogWrite(0,...,253,"... failed to get guild member, ...");
        InfoGateChannel__send(ch,"hoE",10,tid,17);      // fail 17
        Release(ch); return false;
    }
    wcsncpy(rankerName, gm->GetName(), 33);             // 0x8E20 -> gm+0x50
    gm->GetLogSummary(season, bestRecord);              // sub_10FB0
    Release(gm);
    bool ok = SendFmt(ch,"hocciqss",9,tid,season,job,rankingPerJob,guildMemberPcId,rankerName,bestRecord);
    if (!ok) LogWrite(0,...,276,"... send fail, ...");
    else     LogWrite(1,...,274,"... send ok, ...");
    Release(ch);
    return true;
}
```

Decomposition mapping verified in assembly: `tid` at rbp-0x40 (16 bytes), season at
rbp-0x30, job at rbp-0x2F, rankingPerJob (u32) at rbp-0x2C, guildMemberPcId (u64) at
rbp-0x28, cmd at rbp-0x80. OK-reply varargs verified at 0x0A171..0x0A1BF.

### 5.4 XML loader `FUN_7ff6bf9a7220` (0x07220)

```c
bool LoadXmlInfoGateList(const wchar_t *xml, Entry ***out, int *count) {
    if (wcslen(xml) == 0) { LogWrite(0,"InfoGateChannel.cpp",131,
        "[infogatemgr], setup infogate list fail, invalid xmlfile"); return false; }
    *out = 0; *count = 0;
    HMODULE h = LoadLibraryW(L"XmlReader_sv64.dll");
    if (!h) { LogWrite(0,...,152,"... %s missing","XmlReader_sv64.dll"); return false; }
    GetInterfaceVersion = GetProcAddress(h,"GetInterfaceVersion");
    CreateXmlReader     = GetProcAddress(h,"CreateXmlReader");
    DestroyXmlReader    = GetProcAddress(h,"DestroyXmlReader");
    XmlReader *r = CreateXmlReader();
    if (!r) { LogWrite(0,...,159,"... create xmlreader fail"); goto done; }
    const wchar_t *ver = GetInterfaceVersion();
    if (_wcsicmp(ver,L"13")) { LogWrite(0,...,166,
        "... xml version mismatch, current-version:%s, load-version:%s", L"13", ver); goto done; }
    if (!r->Init(r,0,0,0)) { LogWrite(0,...,172,"... init xmlreader fail"); goto done; }
    XmlNode *doc = r->Open(r, xml);                    // vtable +0x30
    if (!doc) { LogWrite(0,...,179,"... read xml file fail"); goto done; }
    XmlNode *node = doc->GetFirstChild(doc);           // +0x10 then +8
    while (node) {
        XmlNode *child = node->GetChild(node);         // +0x58
        if (!child->IsEnd(child)) break;               // +8
        if (_wcsicmp(node->GetName(node), L"infogate") == 0) {  // +0x18
            wchar_t *widS = node->GetAttribute(node, L"wid");       // +0x40
            wchar_t *ipS  = node->GetAttribute(node, L"ip-address");
            wchar_t *portS= node->GetAttribute(node, L"internal-port");
            if (nonempty(widS) && nonempty(ipS) && nonempty(portS)) {
                Entry e = { (u16)_wtoi(widS), inet_addr_w(ipS), (u16)_wtoi(portS) };
                push_entry(&vec, e);                   // with duplicate-replace logic
            } else {
                LogWrite(0,...,207,"... invalid attribute value, line:%d", node->GetLine(node));
            }
        } else {
            LogWrite(0,...,220,"... unknown element '%s', line:%d",
                     node->GetName(node), node->GetLine(node));
        }
        node = node->GetNext(node);                    // +0x10
    }
    if (vec.size) { *out = alloc(vec.size*8); *count = vec.size;
                    for each i: (*out)[i] = alloc(0xC); copy 3 dwords; }
    LogWrite(3,...,239,"[infogatemgr], setup infogate list with xml complete, xml:%s", xml);
    ok = true;
done:
    if (r) { if (doc) r->ReleaseNode(r,doc); DestroyXmlReader(r); }
    FreeLibrary(h); free temp vector;
    return ok;
}
```

### 5.5 `FUN_7ff6bf9a7830` registration from config

```c
bool RegisterConfigList(InfoGateChannelMgr *m, Entry **list, int n) {
    if (!list) { LogWrite(0,...,261,"[infogatemgr], setup infogate list fail, null list"); return false; }
    for (int i=0; i<n; ++i) {
        Entry *e = list[i];
        if (!e) continue;
        InfoGateChannel *ch = FindInfoGate(m, e->wid);  // AddRef if found
        if (!ch) {
            ch = AllocChannel();                        // 0x38 bytes
            init: vtable=0x6E230, +0x04=1, +0x08=10, +0x10=0, +0x18=0, +0x20=0,
                  +0x28=e->wid, +0x2C=e->ip, +0x30=e->port;
            RegisterInfoGate(m, ch);                    // 0x083A0
            LogWrite(3,...,288,"[infogatemgr], infogate #%d added, ip:%s, port:%d",
                     (i16)wid, IpToWideString(ip), (u16)port);
        } else {
            ch->ip = e->ip; ch->port = e->port;
            LogWrite(3,...,279,"[infogatemgr], infogate #%d's ip/port changed, ip:%s, port:%d",
                     (i16)wid, IpToWideString(ip), (u16)port);
        }
        Release(ch);
    }
    LogWrite(3,...,294,"[infogatemgr], setup infogate list complete, infogate-count:%d", n);
    return true;
}
```

### 5.6 `FUN_7ff6bf9a7a20` / `0x07B80` load wrapper

```c
bool LoadInfoGateList(mgr, xml) {
    Entry **list = 0; int n = 0;
    if (!xml) { LogWrite(0,...,131,"... invalid xmlfile"); return false; }
    if (LoadXmlInfoGateList(xml,&list,&n) &&
        RegisterConfigList(mgr,list,n)) {
        for each i: Release(list[i]); free(list);
        LogWrite(3,...,322,"[infogatemgr], infogate load ok, final-count:%d, xml:%s",
                 mgr->count, xml);
        return true;
    }
    LogWrite(0,...,305 /* or 333 for 0x07B80 */,"[...] load fail; load xml fail");
    return false;
}
```

### 5.7 `InfoGateChannelMgr::BroadcastChangedRankingList` (0x07CE0)

```c
bool Broadcast(mgr, u8 seasonContentsType) {
    EnterCriticalSection(&mgr->lock);
    for (node = mgr->root->right; node != mgr->root; node = next(node)) {
        InfoGateChannel *ch = node->payload;           // node+0x20
        if (ch) SendFmt(ch,"hcq",4,seasonContentsType); // sub_31CD0 -> session->SendPacket
    }
    LogWrite(1,...,373,"[%s], %s; ok, seasonContentsType:%d, changedTime:0x%I64X",
             "infogate","InfoGateChannelMgr::BroadcastChangedRankingList",
             seasonContentsType, changedTime /* pseudo-C did not pass this value; see UNVERIFIED */);
    LeaveCriticalSection(&mgr->lock);
    return true;
}
```

The `changedTime` argument is present in the format but the decompiled call at
0x07CE0 passes only three values (tag, func, seasonContentsType); the fourth slot
is whatever happens to be in the varargs stack slot. The live log prints real
timestamps (e.g. `0x64C8CFD0`), so the caller of this function provides it via a
call-site-specific vararg that Ghidra did not recover. UNVERIFIED: exact source.

### 5.8 `InfoGateChannel::send` (0x06F00) and session events

```c
bool InfoGateChannel__send(InfoGateChannel *ch, const char *fmt, ...) {
    Session *s = ch->vtable->getSession(ch);           // +0x30, AddRef
    if (!s) { LogWrite(0,"InfoGateChannel.cpp",39,
              "[%s], %s; session is null, wid:%d","infogate","InfoGateChannel::send",ch->wid);
              return false; }
    Session_SendPacket(s, fmt, va);
    Release(s); return true;
}
void OnAccept(port, s) {
    LogWrite(3,"InfoGateChannel.cpp",582,"[infogate], 0x%.16I64X, %I64d, accept", s->id, 0);
}
void OnClose(port, s) {
    if (s->channel && s->status == 0) {
        AddRef(s->channel); ch = s->channel;
        wid = ch->vtable->getWid(ch);
        LogWrite(3,...,599,"[infogate], 0x%.16I64X, %I64d, close", s->id, wid);
        ch->vtable->unlink(ch, s, 0);                  // +0x28
        Release(ch);
    } else LogWrite(3,...,604,"... close without channel", s->id, 0);
}
```

### 5.9 `FUN_7ff6bf9a7eb0` default XML creation

```c
bool CreateDefaultXml(path) {
    if (!path || !*path) { LogWrite(0,...,382,"== CRASH == ... invalid parameter"); Assert_FailW(...); return false; }
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err != ERROR_PATH_NOT_FOUND) { LogWrite0(...,393,err,"... create file fail"); return false; }
        _wsplitpath_s(path, drive,dir,name,ext);
        if (!all parts) { LogWrite(0,...,411,"... not fully qualified file name, xml:%s",path); return false; }
        _wmakepath_s(dirOnly,0x104,drive,dir,NULL,NULL);
        if (SHCreateDirectoryExW(NULL,dirOnly,NULL) != ERROR_SUCCESS)
            { LogWrite0(...,423,GetLastError(),"... make directory fail"); return false; }
        h = CreateFileW(...same args...);
        if (h == INVALID_HANDLE_VALUE) { LogWrite0(...,430,GetLastError(),"... create file fail"); return false; }
    }
    WriteXmlLine(h, L"<?xml version='1.0' encoding='UTF-8'?>\r\n");
    WriteXmlLine(h, L"<infogate-list>\r\n");
    WriteXmlLine(h, L"    <!-- <infogate wid='[infogate-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->\r\n");
    WriteXmlLine(h, L"</infogate-list>\r\n");
    CloseHandle(h); return true;
}
```

---

## 6. Constants, enums, result codes, strings

| Constant | Value | Where / meaning |
|---|---|---|
| InfoGate listen port | 22502 | config `infogate-listen-port`; portId 3 |
| InfoGate packet version | 4 | HelloReq field 2 must equal 4 |
| XmlReader interface version | L"13" | `_wcsicmp` in 0x07220 |
| XML element | `infogate` | element name compared case-insensitively |
| XML attributes | `wid`, `ip-address`, `internal-port` | 0x07220 (DAT_0x6D1D8 = L"wid") |
| XML default line 1 | `<?xml version='1.0' encoding='UTF-8'?>\r\n` | 0x07EB0 |
| XML default line 2 | `<infogate-list>\r\n` | 0x07EB0 |
| XML default line 3 | `    <!-- <infogate wid='[infogate-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->\r\n` | 0x07EB0 |
| XML default line 4 | `</infogate-list>\r\n` | 0x07EB0 |
| DLL name | `XmlReader_sv64.dll` | LoadLibraryW in 0x07220 |
| Export names | `GetInterfaceVersion`, `CreateXmlReader`, `DestroyXmlReader` | GetProcAddress in 0x07220 |
| Live config | `D:\Service\RankingDaemon\config\infogate-list.config.xml` | built by `_wmakepath_s(configDir,L"infogate-list.config.xml")` in RankingDaemon.cpp |
| Hello fail codes | 2,3,7,9,10,11 | reply `hh`(3,code) |
| Ranking-list fail code | 2 | reply `hccE`(7,season,job,2) |
| Best-record fail codes | 14,15,16,17 | reply `hoE`(10,tid,code) |
| seasonContentsType for time attack | 6 | handler 0x09930 requires == 6 |
| Max rankerName length | 33 wchar (wcsncpy count 0x21) | handler 0x09930 |
| Max bestRecord length | 407 wchar (buffer 0x376[407]) | handler 0x09930 |
| Splay nesting limit | 2 | PacketUtil_BeginRepeat checks depth > 2 |
| Packet buffer capacity | 4000 bytes | framework (Session/PacketUtil) |
| Config field conversion | `_wtoi` for wid/port, `inet_addr` for IP | 0x07220 |
| cmd offset / unauth cmd | 0 / 1 | manager +0x58 / +0x68 |
| Handler table address | RVA 0x9F230 | manager +0x50 |
| Secondary handler table | RVA 0xA0B00 | manager +0x60; zero in dump |
| InfoGateManager object | `g_daemon+0x810` | RankingDaemon.cpp init |
| RankingList DB | `g_daemon+0x840` | SRWLOCK pointer used by 0x095C0 |
| RankingBoardManager | `g_daemon+0x828` | used by 0x09930 |
| PlayerManager | `g_daemon+0x820` | used by 0x09930 |
| Season manager | `g_daemon+0x818` | used by 0x08F00 |
| serviceAvailable flag | `g_daemon+0x800` (u8) | HelloReq checks != 0 |
| ranking-list reply format | `hiccqCicshqsqqq;` @ RVA 0x808E0 | composed in 0x1E3F0 |

---

## 7. Interfaces used from / provided to other subsystems

**Provided (outbound):**

* `OnAccept`, `OnConnect` (assert-only), `OnClose`, `PacketHandler` via manager vtable
  `0x6E270` slots +0x18..+0x30 — installed into the framework by
  `RankingDaemon::initNetwork`.
* `InfoGateChannel::send`, `getWid`, `getSession`, `setSession` via channel vtable
  `0x6E230`.
* `InfoGateChannelMgr::BroadcastChangedRankingList` called from
  `RankingDB.cpp` (0x1E720) whenever ranking lists are rebuilt; one call per
  seasonContentsType (logs show 1,3,4,5,6,7,8,9 every 10 minutes).

**Used (inbound):**

* `RankingSeasonManager::FetchCurrentSeasonContentsList` (0x212C0) — hello OK packet.
* `RankingBoardManager::GetRankingLogSummary` (0x14280) — best-record log summary.
* `FUN_7ff6bf9bec30` (0x1EC30, RankingDB) — lookup of prepared ranking-list packet info
  keyed by `(job<<8)|seasonContentsType`.
* `RankingListInfo+0x10` packet composed by 0x1E3F0 using PacketUtil and format at 0x808E0.
* `sub_31CD0`, `sub_31D30`, `sub_31DC0`, `sub_31A20`, `sub_31C90` (Channel/Channel.h).
* `Session_SendFmt` (0x2E060), `Session_SendPacket` (0x2E0F0), `Packet_Decompose`
  (0x2C7D0), `Packet_Release` (0x2C170).
* Framework splay-tree helpers: `FUN_1F280` (node alloc), `FUN_1EEA0` (insert),
  `FUN_1EC30` (RankingDB lookup), `FUN_7ff6bf9bf280`/`FUN_7ff6bf9beea0`
  (manager tree find/insert), `FUN_7ff6bf9c2870` (erase).
* `FUN_7ff6bf9d12d0` = `inet_addr` wrapper; `IpToWideString` (0x31340).
* `LogWrite`, `LogWrite0`, `Assert_FailW`, `Assert_FailA`, `RefCnt_AddRef/Release`.
* `XmlReader_sv64.dll` exports described in 4.5.

---

## 8. Open questions / UNVERIFIED

1. **UNVERIFIED:** exact content/cmd of the Hello OK packet returned by
   `RankingSeasonManager::FetchCurrentSeasonContentsList`; it is precomposed elsewhere
   and only pushed into the session queue.
2. **UNVERIFIED:** exact semantic meaning of the first two fields (`h`,`i`) and of the
   nine per-entry fields of the ranking-list format `hiccqCicshqsqqq;`; types/order are
   proven, names are inferred from the call sequence in 0x1E3F0.
3. **UNVERIFIED:** the `changedTime` vararg of the Broadcast log at 0x07CE0 — the
   decompiler shows only tag/func/seasonContentsType being passed, but live logs contain
   a real timestamp.
4. **UNVERIFIED:** purpose of `FUN_7ff6bf9a8E20` returning `this+0x50`; it is used as a
   wide-string source for rankerName, but the exact type of `+0x50` was not proven.
5. **UNVERIFIED:** contents of the secondary handler table at RVA `0xA0B00` (all zero in
   the memory dump; may be populated at runtime for fragmented packets).
6. **UNVERIFIED:** meaning of `session+0xD0` flag and `channel+0x21` flag; code only shows
   they must be 0 for an authenticated/usable session.
7. **UNVERIFIED:** precise XmlReader interface vtable slot names (the DLL exports were
   not disassembled in detail); slot numbers above are from observed call sites.
8. **UNVERIFIED:** whether the two near-identical load wrappers (0x07A20 startup and
   0x07B80 reload) differ in any behaviour besides their "load fail" log line; the
   remaining code appears identical. The duplicate log at line 305 ("[daemon-list],
   load fail") in the startup wrapper is likely a copy/paste artifact.
9. **UNVERIFIED:** `sVar7 == 0` failure of HelloReq sends fail code 2 while the other
   "service not available" path also uses 2; this was confirmed from assembly, but the
   intended client-side naming of code 2 is not in the binary.
10. **UNVERIFIED:** whether `LogWrite0` at lines 393/423/430 prints the format string
    before or after the system error text; the framework composes
    `"%s, error: %d, msg: %s"` but argument order in the decompiled signature is
    misleading.

---

## 9. Reconstruction checklist

1. Define `InfoGateChannelMgr` with offsets +8 lock, +0x38 tree root, +0x40 count,
   +0x50 handler table (`{0, H1, 0,0,0, H5, 0,0, H8}`), +0x58 cmdOffset=0,
   +0x60 secondary table, +0x68 unauthCmd=1.
2. Define `InfoGateChannel` with +0x28 wid, +0x2C ip, +0x30 port, +0x18 session;
   implement the 8-slot vtable `0x6E230` and 7-slot manager vtable `0x6E270`.
3. Implement dispatch exactly: cmd from buffer+2, no handler beyond table -> log + return
   false; unauthenticated sessions only cmd 1; handle start/end logs only in that path.
4. Implement HelloReq with the exact order: already-authed check, decompose, version==4,
   serviceAvailable, log, find by wid, IP compare, port compare, existing-session replace,
   season-list fetch, bind session, queue packet, notice log. Send fail codes as in 4.2.
5. Implement RetrieveRankingListReq: auth check, decompose `hcc`, DB lookup by
   `(job<<8)|season`, send precomposed packet or `hccE` with code 2. Keep the three
   (mislabelled) log call sites with line numbers 144/158/167/176.
6. Implement RetrieveTimeAttackBestRecordReq: auth check, `hocciq`, validation
   (tid!=0, job>0, rankingPerJob>0 or pcId!=0), season==6, service availability,
   GetRankingLogSummary, guild-member lookup, wcsncpy/best record, `hocciqss` or `hoE`
   with codes 14/15/16/17, and the send-ok/send-fail logs.
7. Implement XML loading through a pluggable XmlReader interface with version "13",
   element/attribute names as in 4.4, and default file creation with the 4 UTF-8 lines.
8. Implement BroadcastChangedRankingList under the manager lock, `hcq` cmd 4 to every
   bound channel, and the level-1 "ok" log.
9. Reproduce all log format strings verbatim (tables in 4.6) with levels 0/1/3 and the
   line numbers shown; note trailing spaces in the two validation messages.
10. Wire `RankingDaemon::initNetwork`: create manager, call 0x07A20 with
    `<configDir>\infogate-list.config.xml`, create default file if missing, then open
    listen port 3/22502.

Final answer message (to be given outside the report): report path, 10 key findings, unresolved items.
