# REPORT game/world + management channels

Scope: the TCP game/world channel (port 22501 in the live installation) and the management channel
(port 32500), their packet dispatch, all handlers in `GamePacketHandler.cpp.c`, `GameChannel.cpp.c`,
`ManageChannel.cpp.c`, `ManagePacketHandler.cpp.c`, and the job/state interfaces they call.
All addresses below are RVAs (image base `0x7ff6bf9a0000`). Line numbers of log records are decimal
(the hex literals in the pseudo-C are the same numbers).

## 1. Summary

* The daemon hosts **three** listen ports. The game/world channel is created in
  `RankingDaemon::initNetwork` (sub_164B0) with `portId=2`, `portNumber = config+0x44`, and a
  `GameChannelMgr` at RVA `0x808` (contents also stored at daemon `+0x748`). The management
  channel is created first with `portId=1`, `portNumber = config+0x4c`. (Real configuration:
  game port 22501, manage port 32500 — port numbers come from the config, not from code.)
* Both channels use the same framework pattern: a *channel manager* object (vtable-derived) owns
  a **handler table** array indexed by 16-bit command number minus a `cmd-offset`. The command is
  the second `u16` of the received packet buffer (first `u16` is a byte length).
* Game handler table: `data_0009F290` (8-byte stride, `cmd-offset = 0`, no-auth command = 1).
  A second table `data_000A0A50` is a per-command "fragment/async handler" pointer array; all
  entries were zero in the process dump, so all game handlers take the normal IOCP packet-pump
  route. Management table: `data_0009F190` (16-byte stride: handler pointer at +0, flags at +8/+9),
  commands 1..9, only commands 1, 4 and 7 populated.
* Before login, **only game command 1** (`HandleRankingGame_HelloReq`) may be processed; any other
  command on an unauthenticated session is rejected with the
  `invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u` log
  and no reply. Hello authenticates by looking up `(serviceType, cluster-id)` in the XML-driven
  game list and comparing the *remote IP* with the configured `ip-address`.
* Authed game handlers either compute a reply synchronously (hello, ping, retrieve-player-ranking,
  retrieve-pc-ranking-list) or construct a `JobContext` on the stack, call its `Initialize`
  (which decomposes the request), then its vtable `verifyParameter` and `handleJob`, then
  `ReplySuccess`/`ReplyFailure` (insert-ranking-score, insert-player-rating-score,
  load-guild-ranking-result-list, delete-player).
* Management protocol is tiny: command 1 = hello (packet version must be 1 → reply command 2,
  otherwise reply command 3 with reason 6), command 4 = delete-blacklist, command 7 =
  insert-blacklist (both job-backed; require an already-bound manager session).
* Log levels observed in the real logs: `0 = (error)`, `1 = (debug)`, `3 = (notice)`
  (the briefing's "0 = trace" is contradicted by e.g. `Db.cpp,186,(error)` for a level-0 call).

## 2. Functions

### 2.1 `GamePacketHandler.cpp.c` (11 functions)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 05710 | `bool HandleRankingGame_HelloReq(Session* s, Packet* p)` | version/IP validation, register or replace game channel, send hello reply/initial ranking snapshot |
| 05CE0 | `bool HandleRankingGame_PingReq(Session* s, Packet* p)` | echo `(count, clusterId)` and refresh channel idle time |
| 05E40 | `bool RetrievePlayerRankingInfo(Session* s, Packet* p)` | look up player score/rank, send `SendRetrievePlayerRankingInfoOk/Fail` |
| 06330 | `bool RetrievePcRankingResultList(Session* s, Packet* p)` | compose ranking-result-list packet from a `RetrieveRankingResultListJob`; failure ack |
| 067D0 | `bool LoadGuildRankingResultList(Session* s, Packet* p)` | run `LoadGuildRankingResultListJob` synchronously and reply |
| 06950 | `bool InsertPlayerRatingScore(Session* s, Packet* p)` | run `InsertPlayerRatingScoreJob`, update active-job counter |
| 06B10 | `bool InsertRankingScore(Session* s, Packet* p)` | run `InsertRankingScoreJob`, update active-job counter |
| 06CD0 | `bool DeletePlayer(Session* s, Packet* p)` | run `DeletePlayerJob` (no reply) |
| 06DE0 | `void FreeJobList(void* list)` | destroy intrusive list of queue nodes (memory helper) |
| 06E70 | `void ReleaseRef(void** slot)` | `RefCnt_Release` and null the slot |
| 06ED0 | `T* InitObject(T* p)` | set vtable `PTR_FUN_7ff6bfa0e230`, call sub_9D1990 |

### 2.2 `GameChannel.cpp.c` (29 functions)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 03460 | `bool GameChannel::send(GameChannel* this, const char* fmt, ...)` | get bound session via vtable+0x30, `Session_SendPacket(session, fmt, &varargs)`, release |
| 03500 | `bool SendRetrievePlayerRankingInfoOk(GameChannel* ch, u64 tid, Info* info)` | send reply cmd 7 (`"hqQqciiqqisq"`) and debug-log all fields |
| 03690 | `bool SendRetrievePlayerRankingInfoFail(GameChannel* ch, u64 tid, u8 playerType, u64 playerId, u8 seasonType, u16 reason)` | send reply cmd 8 (`"hqQqcE"`) and debug-log |
| 03780 | `GameChannelMgr* GameChannelMgr::ctor()` | vtable `6BBF0`, CRITICAL_SECTION at +8, intrusive list at +0x38, zero tables +0x50/+0x60, +0x68=0 |
| 03820 / 03840 | `~GameChannelMgr` | destructor (releases nodes, deletes CS, sets vtable `6BB70`) |
| 038D0 | `void GameChannelMgr::finalize()` | release all game entries and list nodes; log `[gamemgr], game session manager finalized` |
| 03A10 | `bool LoadGameListXml(const wchar_t* xml, Entry*** out, int* count)` | load `XmlReader_sv64.dll`, check interface version `"13"`, iterate `<game>` elements, parse 4 attributes, allocate `Entry` objects |
| 04090 | `bool ApplyGameList(GameChannelMgr* mgr, Entry** list, int n)` | register new games or update IP/port of existing games; notices |
| 042C0 | `bool GameChannelMgr::loadGameList(const wchar_t* xml)` | load+apply, log `[daemon-list], load fail; load xml fail` on failure |
| 04420 | `bool GameChannelMgr::updateGameList(const wchar_t* xml)` | as above, log `[daemon-list], update fail; load xml fail` |
| 04580 | `bool CreateDefaultGameListXml(const wchar_t* path)` | `CreateFileW` with `CREATE_ALWAYS`, write 4 literal lines, create parent dir with `SHCreateDirectoryExW` on ERROR_PATH_NOT_FOUND |
| 048A0 | `u32 GameChannelMgr::registerGame(Entry* g)` | insert into skip-list keyed `(serviceType@+0x28, id@+0x2a)`, AddRef; returns 3 on duplicate |
| 04A00 | `Entry* GameChannelMgr::FindGame(u16 serviceType, u16 id)` | skip-list lookup under CS; AddRef on hit |
| 04AC0 | `bool GameChannelMgr::replaceGame(Entry* g)` | remove old entry for same key, insert new, AddRef |
| 04C20 | `bool onAccept(mgr, session)` | level-3 log `[game], 0x%.16I64X, %I64d, accept` |
| 04C70 | `bool onConnect(mgr, session)` | assert/crash: `connect, invalid call` |
| 04CF0 | `void onClose(mgr, session)` | log close (with or without channel), unbind session |
| 04DF0 | `bool GameChannelMgr::PacketHandler(mgr, session, packet)` | command extraction, auth check, handler table dispatch/pump |
| 050D0 / 05190 / 052B0 | vector growth / node alloc helpers | `std::vector<Entry*>`-like helpers for the XML list and skip-list nodes |
| 05340 / 053C0 | `AutoLock::lock/unlock` | recursive wrapper over `CRITICAL_SECTION` with asserts |
| 05440 | `bool Player::isBlocked()` | read player `+0x94` under player lock `+0x18` |
| 05530 | `u64 Player::getRanking(u8 seasonContentsType)` | indexed load from player `+0x1E0 + (type-1)*8` for 1..9 |
| 056A0 / 056C0 / 056E0 | destructor / destructor / `PacketUtil_Compose` helper | object and packet-builder helpers |

### 2.3 `ManageChannel.cpp.c` (9 functions)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 10250 | `bool onAccept(mgr, session)` | log `[manage], accepted manager session` (level 3) |
| 10290 | `bool onConnectForbidden(mgr, session)` | log `[manage], connect forbidden` (level 0) |
| 102D0 | `void onClose(mgr, session)` | unbind manager session; log closed / not authed closed |
| 103B0 | `bool ManageChannel::PacketHandler(mgr, session, packet)` | cmd range 1..9, static table `9F190`, flag-driven dispatch |
| 10740 | `void setTls(void* p)` | `TLS[...+0x20] = p` |
| 10760 | `void badDeleteOperator()` | assert `[memory], DO NOT USE THIS DEL OPERATOR` |
| 107B0 | `T* ManageChannel::ctor()` | vtable `78CB8`, call sub_A1070 |
| 107E0 | `T* ManageChannelMgr::ctor()` | vtable `78CD8`, CS at +0x18, zero state, bump global counter `A0B80` |
| 109A0 | `T* ~ManageChannelMgr()` | call sub_109C0 |

### 2.4 `ManagePacketHandler.cpp.c` (1 function)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 28420 | `bool HandleManage_HelloReq(Session* s, Packet* p)` | decompose `"hhh"`, require version 1, allocate/bind manager session object, reply `"h"` cmd 2 or `"hh"` cmd 3 + reason |

### 2.5 Related functions referenced from the handlers

| RVA | Module | Purpose |
|---|---|---|
| 1FD0 / 19D0 / 1C10 | ThreadFreePacketPump.cpp | packet pump dispatch (`PostQueuedCompletionStatus` with event id `0x80`; fallback inline call) |
| 2E010 / 2E060 / 2E090 | Session.cpp | get bound channel / `Session_SendFmt` / `Session_SendPacketPtr` |
| 2C560 / 2C3A0 / 2110 | Packet.cpp, PacketUtil.h | packet buffer compose + repeat handling |
| AD40 / B070 / B2F0 / B540 / B760 | JobContext.cpp | `InsertPlayerRatingScoreJob` Initialize/Reply*/verify/handle |
| CD40 / D050 / D2D0 / D520 / D6F0 | JobContext.cpp | `InsertRankingScoreJob` Initialize/Reply*/verify/handle |
| F3A0 / F510 | JobContext.cpp | `DeletePlayerJob` Initialize/handle |
| FBC0 / FD20 / FF10 / 10130 | JobContext.cpp | `LoadGuildRankingResultListJob` Initialize/compose/Reply* |
| EAB0 / EC10 / ED20 / EDE0 / EF40 / F070 | JobContext.cpp | blacklist jobs (management port) |
| 13BB0 | RankingBoardManager.cpp | `GetRankingWithTopRanker` fills the ranking-info struct at +0x38/+0x3c/+0x40/+0x88/+0x90/+0xa8 |
| 21A30 | RankingSeason.cpp | compose the initial two-season ranking snapshot sent by hello |
| 33B0 | DataManager.cpp | construct a replacement `Entry(serviceType,id,ip,port)` |

## 3. Data structures

### 3.1 Received packet buffer (framework)
`packet+0x08` = pointer `buf` to a 4000-byte-ish buffer:
* `buf[0]` (`u16`) = byte length of the packet including this prefix (checked as `length-2 < 2` → invalid on manage).
* `buf[1]` (`u16`, byte offset 2) = **command number**.
* `buf+2` onward = fields described by the handler's format string; `Packet_Decompose` is always
  called with the command as the first character of the format (`"h..."`) and silently consumes it.
* The pump copies `buf+2` with length `length-2` into a fresh packet, so handlers see a packet
  whose first field is the command.

### 3.2 `Session` (only fields used here)
| Offset | Type | Meaning |
|---|---|---|
| +0x40 | `Connection*` | connection; `+0x10` of it = remote IPv4 address (`in_addr.S_un_b`) used by hello |
| +0x68 | `u64` | session id (appears as `0x0000000200000001` in logs: portId in high 32 bits, sessionIndex in low 32 bits) |
| +0xc0 | `Channel*` | currently bound channel (game `Entry` or manager session object); 0 = not authed |
| +0xd0 | `u8` | "closing/unbound" flag; auth requires `+0xc0 != 0 && +0xd0 == 0` |
| +0xf0 | object* | packet used by the mgt flag+9 branch of the manage dispatcher |
| +0x108, +0x120 | network send contexts | used by `Session_SendPacketPtr` |
| +0x18 | `CRITICAL_SECTION*` | send lock |
| bound object method +0x38 | `u64 GetIdleTime()` | `GetTickCount64() - daemonBaseTime(A0B70+0x38)`; logged as `%I64d` after session id |

### 3.3 `GameChannelMgr` (RVA `6BBF0` vtable; object at daemon+0x808)
| Offset | Type | Meaning |
|---|---|---|
| +0x00 | vptr | `PTR_FUN_7ff6bfa0bbf0`; destructor sets `PTR_LAB_7ff6bfa0bb70` |
| +0x08 | `CRITICAL_SECTION` | protects the game table (28 bytes) |
| +0x30 | lock wrapper | recursive AutoLock state |
| +0x38 | intrusive list head | skip-list/game-entry list; sentinel nodes have `+0x29 = 1` |
| +0x40 | `u64` | number of entries (`final-count` in log) |
| +0x50 | `fn**` | handler table `data_0009F290`: 8-byte pointers indexed `cmd - cmdOffset` |
| +0x58 | `int` | `cmd-offset` = 0 (logged at startup) |
| +0x60 | `fn**` | fragment/async handler table `data_000A0A50` (all zero in dump) |
| +0x68 | `int` | command allowed on an unauthenticated session = 1 |

Vtable slots (verified from the pointer array): `+0x00` sub_3820 (dtor), `+0x18` sub_4C20 (accept),
`+0x20` sub_4C70 (connect = crash stub), `+0x28` sub_4CF0 (close), `+0x30` sub_4DF0 (PacketHandler).

### 3.4 Game `Entry` / bound `GameChannel` object (vtable `6BBB0`)
| Offset | Type | Meaning |
|---|---|---|
| +0x00 | vptr | `PTR_FUN_7ff6bfa0bbb0` (construct) / `PTR_LAB_7ff6bfa0bbb0` |
| +0x04..+0x10 | refcount/base | `+0x0c = 1`, `+0x10 = 10` (ref count), `+0x11..+0x18` zeros |
| +0x28 | `u16` | `serviceType`: 1 = game world, 2 = arena (cluster-id >= 10000) |
| +0x2a | `u16` | `id` = cluster-id or arena-id (the "wid"/world id) |
| +0x2c | `u32` | configured internal IP address (`in_addr`) |
| +0x30 | `u16` | internal port (22-bit max in logs: 20100/21900/22900) |
| +0x38..+0x50 | list links | intrusive skip-list links; `+0x4` slot holds session pointer |
| +0x7 | `u64` | `GetTickCount64() - daemon start time` (created time) |

### 3.5 Game handler table (dumped from RVA `0x9F290`, 8-byte stride)

| cmd | RVA | function |
|---|---|---|
| 0 | 0 | (none) |
| 1 | 05710 | `HandleRankingGame_HelloReq` |
| 2 | 0 | (none) |
| 3 | 05CE0 | `HandleRankingGame_PingReq` |
| 4 | 0 | (none) — hello **reply** uses cmd 3 |
| 5 | 05E40 | retrieve player ranking info |
| 6 | 0 | (none) |
| 7 | 0 | (reply: retrieve ranking info OK) |
| 8 | 0 | (reply: retrieve ranking info FAIL) |
| 9 | 06330 | retrieve pc ranking result list |
| 10 | 0 | (reply for cmd 9, UNVERIFIED) |
| 11 | 0 | (failure ack for cmd 9) |
| 12 | 067D0 | load guild ranking result list |
| 13 | 0 | (reply for cmd 12, UNVERIFIED) |
| 14 | 06950 | insert player rating score |
| 15 | 0 | (none) |
| 16 | 06B10 | insert ranking score |
| 17 | 0 | (reply: insert player rating FAIL) |
| 18 | 06CD0 | delete player |
| 19+ | 0 | (reply cmd 19 / 20 for insert-ranking-score; no server-side handler) |

The fragment table at `0xA0A50` had 24 consecutive zero qwords in the dump; therefore
`FUN_1FD0` always called `FUN_19D0` (normal packet pump) for game commands.

### 3.6 Ranking-info struct used by `SendRetrievePlayerRankingInfoOk` (sub_3500)
Filled by `RankingBoardManager::GetRankingWithTopRanker` (sub_13BB0):

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | `u8` | seasonContentsType (validated 1..9) |
| +0x01 | `u8` | playerType (1 or 2 used by scoring code) |
| +0x08 | `u64` | playerId |
| +0x10 | `u8` | player "job" |
| +0x18 | `u64` | primaryScore |
| +0x28 | 16 bytes | 4x u32 + u64 score key used for the skip-list lookup |
| +0x30 | `u64` | lastAccumulationRequestTime |
| +0x38 | `u32` | ranking |
| +0x3c | `u32` | rankingPerJob |
| +0x40 | `wchar_t[0x21]` | topRankerName (copied with `wcsncpy(...,0x21)`) |
| +0x88 | `u64` | topRankerId (logged; see UNVERIFIED on wire placement) |
| +0x90 | `u64` | topRankerPrimaryScore |
| +0xa8 | `u32` | topRankerRanking |

### 3.7 Job objects (stack-allocated in handlers)
Vtables recovered from the pointers at `0x78530/0x78548/0x78560/0x78578/0x78590/0x6CCC0`:
each job has dtor at slot 0, `verifyParameter(const u16* failReason)` at slot 1 and
`handleJob(u16* failReason, ...)` at slot 2; the handler then calls the class-specific
`ReplySuccess`/`ReplyFailure`. Field layout (from `Initialize` funcs):
* `InsertPlayerRatingScoreJob`: +8 seasonNumber(u32), +0x10 requestId(u64), +0x18 playerId,
  +0x20 scheduleNumber(u16), +0x22 isWin(u8), +0x24 defaultPrimaryScore(u32), +0x28 ratingScore(u8),
  +0x30 requestTime(u64), +0x38 seasonContentsType(u8), +0x3a playerJob(u16), +0x3c seasonType(u16),
  +0x3e playerName, +0x80 guildId, +0x88 job(u16), +0x90 guildName, +0x98 logSummary,
  +0x408/+0x410 accumulated scores, +0x418 isBlock, +0x438 ranking, +0x43c rankingPerJob.
* `InsertRankingScoreJob`: +8 seasonNumber, +0x10 requestId, +0x18 requestTime, +0x20 seasonType(u16),
  +0x22 job(u8), +0x28 primaryScore, +0x30 secondaryScore, +0x38 defaultPrimaryScore,
  +0x40 seasonContentsType(u8), +0x4a playerJob(u16), +0x4c playerType, +0x4e playerName,
  +0x90 job(u16), +0x98 guildId, +0xa0 guildName, +0xe2 logSummary, +0x410/+0x418 accumulated,
  +0x420 isBlock, +0x440 ranking, +0x444 rankingPerJob.
* `LoadGuildRankingResultListJob`: +8 config world id, +0xc clusterId(u16), +0x10 startSearchKey(u64),
  +0x18 list of result objects.
* `DeletePlayerJob`: +8 playerType(u8), +0x10 playerId(u64).

### 3.8 Management channel
Static handler table at `0x9F190`, 16 bytes per command, cmd range 1..9
(`(u16)(cmd-1) > 8` → reject):

| cmd | handler RVA | flag +8 | flag +9 | meaning |
|---|---|---|---|---|
| 1 | 028420 | 0 | 0 | manage hello; no session needed |
| 4 | 028600 (`DeleteBlackListJob::ReplyFailure`) | 1 | 0 | delete blacklist; requires bound mgr session |
| 7 | 0287C0 (`InsertBlackListJob::ReplyFailure`) | 1 | 0 | insert blacklist; requires bound mgr session |

Manager session object allocated with `allocator(0x30, "ManagePacketHandler.cpp")` and bound
to the session via vtable+0x20: vptr `PTR_FUN_7ff6bfa29860`, +0x0c=1, +0x10=10, +0x18=0, +0x20=0,
+0x28=0 (u16), +0x2a=mgt-wid (u16 from hello request), vtable `0x89860`.

## 4. Externally visible behaviour

### 4.1 Game port wire format — requests

| cmd | direction | format string | field list (after the leading `h` = cmd) | notes |
|---|---|---|---|---|
| 1 | C→S | `hhh` | `h` packet-version (=6 required), `h` cluster-id (u16) | `serviceType = 1 + (clusterId >= 10000)`; id = cluster-id |
| 3 | C→S | `hqh` | `q` count(u64), `h` cluster-id(u16) | no range validation; count echoed |
| 5 | C→S | `hqQqc` | `q` tid(u64), `Q` playerType(u8), `q` playerId(u64), `c` seasonContentsType(u8) | validate tid!=0, playerId!=0, season 1..9 |
| 9 | C→S | `hhq` | `h` wid(u16, nonzero), `q` pcdbid(u64, nonzero) | builds a `RetrieveRankingResultListJob` |
| 12 | C→S | `hhq` | `h` clusterId(u16), `q` startSearchKey(u64) | `LoadGuildRankingResultListJob::Initialize` format |
| 14 | C→S | `hiqQqhQiQqchsqcqss` | seasonNumber(i32), requestId(q), requestTime(q), seasonContentsScheduleNumber(h), isWin(Q u8), playerId(q), playerType(i? `Q` at +0x28), playerName(s), defaultPrimaryScore(q), ratingScore(c u8), worldId(q), insertReason(s), job(s), guildId(q), guildName(s), logSummary(s) | see exact argument order in §5.6; validation in job `verifyParameter` |
| 16 | C→S | `hiqqhQqqqchscqss` | seasonNumber(i32), requestId(q), requestTime(q), seasonContentsType(h at +0x20), job(c/u8 at +0x22), playerId(q), playerName(s), defaultPrimaryScore(q), primaryScore(q), secondaryScore(q), worldId(h), insertReason(c/u8), job2(s), guildId(q), guildName(s), logSummary(s) | field names from the initialize log string |
| 18 | C→S | `hQq` | `Q` playerType(u8), `q` playerId(u64) | `DeletePlayerJob` inserts a blacklist entry; no reply |

### 4.2 Game port wire format — replies

| cmd | direction | format string | field list | notes |
|---|---|---|---|---|
| 3 | S→C | `hh` | `h` cmd=3, `h` result code | hello fail: 2=decompose, 5=success fallback, 7=version, 9=IP, 11=session exists |
| (hello OK) | S→C | composed via `"hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;"` | two season blocks, each with `i` season id, `C` count then repeated `ihihqqqCihqqhQ` entries | sent only if `FUN_1A30` (season mgr, sub_21A30) produced a packet; otherwise cmd 3/5 |
| 5 | S→C | `hqh` | `h` cmd=5, `q` count, `h` cluster-id | ping echo |
| 7 | S→C | `hqQqciiqqisq` | `h` cmd=7, `q` tid, `Q` playerType(u8), `q` playerId, `c` seasonContentsType(u8), `i` ranking, `i` rankingPerJob, `q` primaryScore, `q` lastAccumulationRequestTime, `i` topRankerRanking, `s` topRankerName, `q` topRankerPrimaryScore | last `q` sourced from info+0x90; topRankerId (+0x88) is logged but not composed — see UNVERIFIED |
| 8 | S→C | `hqQqcE` | `h` cmd=8, `q` tid, `Q` playerType, `q` playerId, `c` seasonContentsType, `E` failReason(u16) | failReason 2 from 5E40, 6 on invalid params |
| (10?) | S→C | composed `"hihqCihhchiqq;"` | first values observed: `h`=wid, `i`=pcdbid, then repeated ranking entries (`i h h c h i q q`) | reply cmd id UNVERIFIED |
| 11 | S→C | `hhqE` | `h` cmd=11, `h` wid, `q` pcdbid, `E` failReason(u16) | 6=invalid param, 2=compose failure |
| (13?) | S→C | composed `"hihqChqchhihiqq;"` | `h` clusterId, `i` count, `h` season, `q` key, `c` type, repeated `hhihiqq` | reply cmd id UNVERIFIED |
| 14 | S→C | `hhqE` | `h` cmd=14, `h` clusterId, `q` startSearchKey, `E` failReason | `LoadGuildRankingResultListJob::ReplyFailure`; 2=compose fail, 4=already loaded/DB fail |
| 16 | S→C | `hiqQqhQiQcii` | `h` cmd=16, `i` seasonNumber, `q` requestId, `Q` playerType? (1 byte at +0x38 = seasonContentsType in log), `q` playerId, `h` scheduleNumber, `Q` isWin, `q` playerId(?), `i` playerType, `i` job, `i` ranking, `i` rankingPerJob | field order taken from compose call; names partly UNVERIFIED |
| 17 | S→C | `hiqQqhQcE` | `h` cmd=17, `i` seasonNumber, `q` requestId, `Q` seasonContentsType, `q` playerId, `h` scheduleNumber, `Q` isWin, `c` playerType, `E` failReason | `InsertPlayerRatingScoreJob::ReplyFailure` (6 invalid param) |
| 19 | S→C | `hiqqhQqcii` | `h` cmd=19, `i` seasonNumber, `q` requestId, `q` requestTime, `h` seasonContentsType, `Q` job, `q` playerId, `c` playerType, `i` ranking, `i` rankingPerJob | `InsertRankingScoreJob::ReplySuccess` |
| 20 | S→C | `hiqqhQcE` | `h` cmd=20, `i` seasonNumber, `q` requestId, `q` requestTime, `h` seasonContentsType, `Q` job, `c` playerType, `E` failReason | `InsertRankingScoreJob::ReplyFailure` |
| 18 | — | — | no reply | `DeletePlayerJob` only writes to DB/blacklists |

### 4.3 Management port wire format

| cmd | direction | format string | field list | notes |
|---|---|---|---|---|
| 1 | C→S | `hhh` | `h` cmd, `h` mgt-wid, `h` packet-version | version must be 1 |
| 2 | S→C | `h` | `h` cmd=2 | hello OK; manager session object created/bound |
| 3 | S→C | `hh` | `h` cmd=3, `h` failReason | 1=decompose fail, 6=version mismatch |
| 4 | C→S | `hqqQ` | `h` cmd, `q` tid, `q` playerId, `Q` playerType(u8) | `DeleteBlackListJob::Initialize` |
| 5 | S→C | `hq` | `h` cmd=5, `q` tid | delete OK |
| 6 | S→C | `hqE` | `h` cmd=6, `q` tid, `E` failReason | delete FAIL |
| 7 | C→S | `hqqQ` | `h` cmd, `q` tid, `q` playerId, `Q` playerType(u8) | `InsertBlackListJob::Initialize` |
| 8 | S→C | `hq` | `h` cmd=8, `q` tid | insert OK |
| 9 | S→C | `hqE` | `h` cmd=9, `q` tid, `E` failReason | insert FAIL |

### 4.4 File formats (game list)

`game-list.config.xml` is loaded with `XmlReader_sv64.dll`; required interface version string `"13"`
(`GetInterfaceVersion`, case-insensitive compare `_wcsicmp`). Structure (verbatim from the live file,
which was read only):

```
<?xml version='1.0' encoding='UTF-8'?>
<game-list>
    <!-- <game service-type='[1:game or 2:arena]' id='[cluster-id or arena-id + 10000]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->
    <game service-type='1' id='7801' ip-address='127.0.0.1' internal-port='20100'/>
    <game service-type='2' id='17801' ip-address='127.0.0.1' internal-port='21900'/>
</game-list>
```

Parsed element: `game`; attributes: `service-type`, `id` (Ghidra names the second attribute with the
literal at `DAT_7ff6bfa0aa24` — verified to be `id` from the real XML), `ip-address`, `internal-port`.
All four must be non-empty strings, otherwise
`[gamemgr], setup game list exception, invalid attribute value, line:%d`. Unknown elements produce
`unknown element '%s', line:%d`. The source stores `(u16 serviceType, u16 id, u32 ip, u16 port)` in a
6-byte-packed vector record; duplicate keys in the XML are resolved by overwriting the earlier one
(vector insertion with a compare on the 4-byte key).

Default file written by sub_4580 when loading fails (four `WriteFile`-style calls via sub_81D0,
each line includes `\r\n`):

```
<?xml version='1.0' encoding='UTF-8'?>\r\n
<game-list>\r\n
    <!-- <game service-type='[1:game or 2:arena]' id='[cluster-id or arena-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->\r\n
</game-list>\r\n
```

`CreateFileW(path, 0x40000000 /*GENERIC_WRITE*/, 0, NULL, CREATE_ALWAYS=1, FILE_ATTRIBUTE_NORMAL=0x80, NULL)`.
On `ERROR_PATH_NOT_FOUND (3)` it splits the path (`_wsplitpath_s`), creates the drive+directory with
`SHCreateDirectoryExW`, and retries.

### 4.5 Log lines (verbatim format, source line, level)

`GameChannel.cpp`:

| line | lvl | format |
|---|---|---|
| 38 | 1 | `[game-channel], SendRetrievePlayerRankingInfoOk, ret:%s, tid:0x%I64X, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, primaryScore:0x%I64X, lastAccumulationRequestTime:0x%I64Xranking:%d, rankingPerJob:%d, topRankerName:%s, topRankerId:0x%I64X, topRankerPrimaryScore:0x%I64X, topRankerRanking:%d` |
| 89 | 1 | `[game-channel], SendRetrievePlayerRankingInfoFail, ret:%s, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d, failReason:%d` |
| 118 | 1 | `[gamemgr], game session manager initialized, packet-handler-list:%p, cmd-offset:%d` |
| 135 | 1 | `[gamemgr], game session manager finalized` |
| 142 (0x8e) | 0 | `[gamemgr], setup game list fail, invalid xmlfile` |
| 163 | 0 | `[gamemgr], setup game list fail, %s missing` |
| 170 | 0 | `[gamemgr], setup game list fail, create xmlreader fail` |
| 183 | 0 | `[gamemgr], setup game list fail, init xmlreader fail` |
| 190 | 0 | `[gamemgr], setup game list fail, read xml file fail` |
| 177 | 0 | `[gamemgr], setup game list fail, xml version mismatch, current-version:%s, load-version:%s` |
| 219 | 0 | `[gamemgr], setup game list exception, invalid attribute value, line:%d` |
| 233 | 0 | `[gamemgr], setup game list exception, unknown element '%s', line:%d` |
| 253 | 3 | `[gamemgr], setup game list with xml complete, xml:%s` |
| 275 | 0 | `[gamemgr], setup game list fail, null list` |
| 289 / 296 | 3 | `[gamemgr], game serviceType:%d, id:%d's ip/port changed, ip:%s, port:%d` / `... id:%d added, ip:%s, port:%d` |
| 302 | 3 | `[gamemgr], setup game list complete, game-list-count:%d` |
| 330 / 358 | 3 | `[gamemgr], game load ok, final-count:%d, xml:%s` (load / update) |
| 313 | 0 | `[daemon-list], load fail; load xml fail` |
| 341 | 0 | `[daemon-list], update fail; load xml fail` |
| 366 | 0 | `== CRASH == [gamemgr], create game list xml fail, invalid parameter` |
| 389 | 0 | `[gamemgr], create game list xml fail, analyze path fail` |
| 401 | 0 | `[gamemgr], create game list xml fail, make path fail` |
| 407 | 0 | `[gamemgr], create game list xml fail, make directory fail` |
| 395 | 0 | `[gamemgr], create game list xml fail, not fully qualified file name, xml:%s` |
| 377 / 414 | 0 | `[gamemgr], create game list xml fail, create file fail` |
| 462 | 0 | `[gamemgr], register game fail; null world parameter` |
| 480 | 1 | `[gamemgr], game registered, serviceType:%d, id:%d, ip:%s, port:%d` |
| 484 | 0 | `[gamemgr], register game fail; already exists, req-serviceType:%d, req-id:%d, req-ip:%s, req-port:%d` |
| 542 | 0 | `[gamemgr], replace game fail; null parameter` |
| 575 | 3 | `[game], 0x%.16I64X, %I64d, accept` |
| 581 | 0 | `== CRASH == [game], 0x%.16I64X, %I64d, connect, invalid call` |
| 590 / 595 | 3 | `[game], 0x%.16I64X, %I64d, close` / `close without channel` |
| 609 / 615 | 1 | `[game], 0x%.16I64X, %I64d, handle start, cmd:%d` / `handle end, cmd:%d` |
| 634 | 0 | `[game], 0x%.16I64X, %I64d, invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u` |
| 619 | 0 | `[game], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d` |
| 602 | 0 | `== CRASH == [%s], %s; handle packet failed; invalid parameter` (tag `game`, func `GameChannelMgr::PacketHandler`) |

`GamePacketHandler.cpp`:

| line | lvl | format |
|---|---|---|
| 43 | 0 | `[%s], %s; already authed session, session:0x%.16I64X` |
| 49 | 0 | `[%s], %s; failed to decompose packet` |
| 144 | 0 | `[%s], %s; ping failed; decompose failed` (ping handler) |
| 65 | 0 | `[%s], %s; service not available, ranking-game-packet-version:%d, cluster-id:%d` |
| 70 | 1 | `[%s], %s; decomposed packet, ranking-game-packet-version:%d, cluster-id:%d` |
| 76 | 0 | `[%s], %s; register game fail, not capable world, cluster-id:%d` |
| 86 | 0 | `[%s], %s; register game fail, ip validation fail, cluster-id:%d, ip:%s, required-ip:%s ` (trailing space is in the literal) |
| 95 | 0 | `[%s], %s; register game fail, session already exists, old-session:0x%016I64X` |
| 100 | 0 | `== CRASH == [%s], %s; replace world channel fail, worldId:%d` |
| 104 | 1 | `[%s], %s; close old session, old-session:0x%016I64X` |
| 128 | 3 | `[%s], %s; hello success, cluster-Id:%d, ip:%s` |
| 157 | 1 | `[%s], %s; ping received, cluster-id:%d, count:%I64d` |
| 165 / 259 / 326 / 351 / 376 / 401 | 0 | `[game], 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X` (sub_5E40/6330/67D0/6950/6B10/6CD0) |
| 185 / 275 | 0 | `[game], 0x%.16I64X, %I64d, failed to decompose packet` |
| 193 | 0 | `[game], 0x%.16I64X, %I64d, invalid param, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d` |
| 216 | 0 | `[game], 0x%.16I64X, %I64d, has no score, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d` |
| 223 | 0 | `[game], 0x%.16I64X, %I64d, failed to get ranking with top ranker, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d` |
| 231 | 0 | `[game], 0x%.16I64X, %I64d, failed to compose response packet, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d` |
| 275 | 0 | `[game], 0x%.16I64X, %I64d, invalid param, cmd:%d, wid:%d, pcdbid:0x%I64X` |
| 292 | 0 | `[game], 0x%.16I64X, %I64d, failed to compose packet` |
| 298 | 0 | `[game], 0x%.16I64X, %I64d, failed to compose response packet` |
| 316 | 0 | `[game], 0x%.16I64X, %I64d, sent retrieve pc ranking result list failure ack, cmd:%d, wid:%d, pcdbid:0x%I64X, failReason:%d` |
| 58 | 0 | `[%s], %s; invalid packet version, cluster-id:%d, ranking-game-packet-version:%d, client version:%d` |

`ManageChannel.cpp` / `ManagePacketHandler.cpp`:

| line | lvl | format |
|---|---|---|
| ManageChannel 21 | 3 | `[manage], accepted manager session, session-id:0x%I64X` |
| ManageChannel 27 | 0 | `[manage], connect forbidden, session-id:0x%I64X` |
| ManageChannel 40 | 0 | `[manage], closed, mgt-wid:%d, session-id:0x%I64X` |
| ManageChannel 45 | 0 | `[manage], not authed session closed, session-id:0x%I64X` |
| ManageChannel 57 | 0 | `== CRASH == [manage], handle packet failed; invalid parameter` |
| ManageChannel 63 | 0 | `[manage], handle packet failed; invalid packet size, size:%d, session-id:0x%I64X` (logged value = length-2) |
| ManageChannel 71 | 0 | `[manage], handle packet failed; packet command out of range, cmd:%d, session-id:0x%I64X` |
| ManageChannel 78 | 0 | `[manage], handle packet failed; handler not exists, cmd:%d, session-id:0x%I64X` |
| ManageChannel 87 / 89 / 108 / 110 / 100 / 102 | 1 | `[manage], handle begin/end, cmd:%d, session-id:0x%I64X[, mgt-wid:%d]` |
| ManageChannel 115 | 0 | `[manage], handle packet fail; unknown handler type, cmd:%d, session-id:0x%I64X` |
| ManagePacketHandler 30 | 0 | `[manage], handle hello fail; decompose fail, session-id:0x%I64X, mgt-wid:%d, packet-version:%d` |
| ManagePacketHandler 36 | 0 | `[manage], handle hello fail; packet version mismatch, require-packet-version:%d, session-id:0x%I64X, mgt-wid:%d, packet-version:%d` |
| ManagePacketHandler 46 | 3 | `[manage], handle hello ok, session-id:0x%I64X, mgt-wid:%d, packet-version:%d` |

## 5. Algorithms (C-like pseudocode)

### 5.1 `GameChannelMgr::PacketHandler` (sub_04DF0)
```c
bool PacketHandler(GameChannelMgr* mgr, Session* s, Packet* p) {
  if (!s || !p) { LogWrite(0, "GameChannel.cpp",602, CRASH_INVALID_PARAM, "game", "GameChannelMgr::PacketHandler");
                  Assert_FailW(...); return false; }
  u16* buf = *(u16**)(p+8);
  if (!buf) { log("invalid packet; command is null, cmd:0x%p, sessionId:0x%I64X, portId:%u, sessionIndex:%u",
                 0, s->id, (u32)(s->id>>32), (u32)s->id); return false; }
  int cmd = (short)buf[1];                       // signed load, compared as int
  Channel* ch = GetBoundChannel(s);              // sub_2E010; returns NULL if !authed
  u64 idle = ch ? ch->GetIdleTime() : 0;         // vtable +0x38
  int idx = cmd - mgr->cmdOffset;                // cmdOffset = 0
  if (cmd >= mgr->cmdOffset && mgr->handlers[idx] != NULL) {
     if (!ch) {
        if (cmd == mgr->noAuthCmd /* == 1 */) {
           log1("[game], 0x%.16I64X, %I64d, handle start, cmd:%d", s->id, idle, cmd);
           bool ok = mgr->handlers[idx](s, p);
           log1("... handle end, cmd:%d", s->id, idle, cmd);
           return ok;
        }
        log0("... invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u",
             s->id, idle, cmd, (u32)(s->id>>32), (u32)s->id);
        return false;
     }
     void* async = mgr->fragmentHandlers[idx];    // table at +0x60, all zero in dump
     HANDLE iocp = g_alertSender ? *(HANDLE*)(g_alertSender+0xd8) : NULL;
     bool ok = async ? PumpWithHandler(iocp,s,p,cmd,async)
                     : PumpNormal(iocp,s,p,cmd,mgr->cmdOffset,mgr->handlers,mgr->fragmentHandlers);
     Release(ch); return ok;
  }
  log0("[game], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d", s->id, idle, cmd);
  return false;
}
```
`PumpNormal` (sub_19D0) copies `buf+2`, `len-2` into a fresh packet, creates an IOCP completion
key with event id `0x80` and calls `PostQueuedCompletionStatus`; on failure it calls
`handler(session, copiedPacket)` inline. `sub_2E010` also AddRefs the bound channel.

### 5.2 `HandleRankingGame_HelloReq` (sub_05710 — RVA 05710)
```c
bool HelloReq(Session* s, Packet* p) {
  if (s->channel && !s->closing) { log0("already authed session"); return false; }
  u16 cmd, version=0, clusterId=0;
  if (!Packet_Decompose(p,"hhh",&cmd,&version,&clusterId)) { log0("failed to decompose"); goto fail_2; }
  if (version != 6) {
     log0("invalid packet version, cluster-id:%d, ranking-game-packet-version:%d, client version:%d",
          clusterId, 6 /*required*/, version);
     goto fail_7;
  }
  if (!g_daemon->serviceAvailable /* +0x800 */) {
     log0("service not available, ranking-game-packet-version:%d, cluster-id:%d", 6, clusterId);
     goto fail_2;
  }
  log1("decomposed packet, ranking-game-packet-version:%d, cluster-id:%d", 6, clusterId);
  int serviceType = 1 + (clusterId >= 10000);
  Entry* e = GameChannelMgr_FindGame(g_daemon->gameMgr, (u16)serviceType, clusterId);
  if (!e) { log0("register game fail, not capable world, cluster-id:%d", clusterId); goto fail_2; }
  if (e->ip != *(u32*)((char*)s->connection + 0x10)) {
     wchar_t remote[16], required[16];
     wcscpy_s(remote,15, IpToWideString(s->connection->ip));
     wcscpy_s(required,15, IpToWideString(e->ip));
     log0("... ip validation fail, cluster-id:%d, ip:%s, required-ip:%s ", clusterId, remote, required);
     SendFmt(s,"hh",3,9); Release(e); return false;
  }
  Channel* old = e->GetSession(e);                 // vtable +0x30
  if (old) {
     log0("... session already exists, old-session:0x%016I64X", old->id);
     Entry* replacement = DataManager_CreateEntry(alloc, e->serviceType, e->id, e->ip, e->port);
     if (!GameChannelMgr_ReplaceGame(g_daemon->gameMgr, replacement)) {
        log0("== CRASH == ... replace world channel fail, worldId:%d", e->id);
        Assert_FailW(...);
     }
     old->Close(old, s, 0);                         // sub_31DC0
     log1("close old session, old-session:0x%016I64X", old->id);
     SendFmt(s,"hh",3,11);
     Release(replacement); Release(old); Release(e); return false;
  }
  e->Bind(e, s);                                   // vtable +0x20; sets s->channel/+d0
  Packet* snap = BuildInitialRankingSnapshot(g_daemon->seasonMgr, 2 /*seasons*/,
                                             "hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;");
  if (snap) Session_SendPacketPtr(s, snap); else SendFmt(s,"hh",3,5);
  log3("hello success, cluster-Id:%d, ip:%s", e->id, IpToWideString(e->ip));
  Release(e); return true;
fail_2:  SendFmt(s,"hh",3,2); return false;
fail_7:  SendFmt(s,"hh",3,7); return false;
}
```
On the success path the snapshot packet is produced only if `FUN_1A30` returns non-null; all
entries are enumerated under the season manager's two locks and composed with `FUN_56E0`.

### 5.3 `HandleRankingGame_PingReq` (sub_05CE0)
```c
bool PingReq(Session* s, Packet* p) {
  u16 cmd, cluster; u64 count=0;
  if (!Packet_Decompose(p,"hqh",&cmd,&count,&cluster)) {
     log0("ping failed; decompose failed", "game","HandleRankingGame_PingReq"); return true; }
  Session_SendFmt(s,"hqh",5,count,cluster);
  Channel* ch = GetBoundChannel(s);
  if (ch) { ch->idle = GetTickCount64() - g_bootTime; Release(ch); }
  log1("ping received, cluster-id:%d, count:%I64d", cluster, count);
  return true;
}
```

### 5.4 Retrieve-player-ranking-info (sub_05E40)
```c
bool RetrievePlayerRankingInfo(Session* s, Packet* p) {
  if (!authed(s)) { log0("not authed session", s->id, 0, s->id); return false; }
  Channel* ch = GetBoundChannel(s);
  u16 cmd=0, season=0; u8 type=0; u64 tid=0, playerId=0;
  Info info = {0};                                   // 0xb0 bytes, zeroed
  if (!Packet_Decompose(p,"hqQqc",&cmd,&tid,&type,&playerId,&season)) {
     log0("failed to decompose packet"); reason=2; goto fail; }
  if (tid==0 || playerId==0 || (u8)(season-1)>8) {
     log0("invalid param, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d",
          cmd,tid,type,playerId,season); reason=6; goto fail; }
  info.seasonContentsType=season; info.playerType=type; info.playerId=playerId;
  Player* pl = PlayerManager_Find(g_daemon->playerMgr, type, playerId);
  if (!pl) { if (tid) SendOk(ch, tid, &info); goto done; }   // all-zero info
  if (type==1 || type==2) info.isBlock = Player_IsBlocked(pl);
  Score* sc = Player_GetScore(pl, type);
  if (*(u128)sc == ZERO_SENTINEL(A1008,A1010,A1018)) { SendOk(ch,tid,&info); goto done; }
  info.rankingPerJob = Player_GetRanking(pl, season);
  if (!RankingBoardManager_GetRankingWithTopRanker(g_daemon->boardMgr,&info)) {
     log0("failed to get ranking with top ranker, ..."); reason=2; goto fail; }
  if (tid && !SendOk(ch,tid,&info)) {
     log0("failed to compose response packet, ..."); reason=2; goto fail; }
done: Release(pl); Release(ch); return true;
fail: SendFail(ch,tid,type,playerId,season,reason); ...
}
```

### 5.5 Retrieve-pc-ranking-result-list (sub_06330)
```c
bool RetrievePcRankingResultList(Session* s, Packet* p) {
  if (!authed(s)) { log0("not authed session"); return false; }
  u16 cmd=0, wid=0; u64 pcdbid=0; u16 failReason=2;
  PacketUtil b; ComposeInit(&b, "hihqCihhchiqq;", 2);
  if (!Packet_Decompose(p,"hhq",&cmd,&wid,&pcdbid)) { log0("failed to decompose packet"); goto ack; }
  if (wid==0 || pcdbid==0) { log0("invalid param, cmd:%d, wid:%d, pcdbid:0x%I64X",
                                  cmd, ch->wid, pcdbid); failReason=6; goto ack; }
  if (!b.vtbl[1](&b,&failReason) || !b.vtbl[2](&b,&failReason)) goto ack;
  RetrieveRankingResultListJob job; job.result = &list;
  Compose(&b, 2 /*argument count*/, wid, pcdbid);
  if (!job.buildReplies(&b, &outPacket)) { log0("failed to compose packet"); goto ack; }
  if (!Finalize(&b, &outPacket)) { log0("failed to compose response packet"); goto ack; }
  Session_SendPacketPtr(s, &outPacket); ... return true;
ack:
  Session_SendFmt(s,"hhqE",11,wid,pcdbid,failReason);
  log0("sent retrieve pc ranking result list failure ack, cmd:%d, wid:%d, pcdbid:0x%I64X, failReason:%d",
       11, wid, pcdbid, failReason);
  return true;
}
```

### 5.6 Job-backed game handlers (sub_067D0, 06950, 06B10, 06CD0)
All four follow this skeleton (differences noted):
```c
bool Handler(Session* s, Packet* p) {
  if (!authed(s)) { log0("not authed session", s->id,0,s->id); return false; }
  Job job;           // on stack, vtable installed by ctor, local failReason = 1
  if (!Job__Initialize(&job, &p)) return false;       // decomposes request, logs "initialize ok"
  if (counted) { InterlockedIncrement(&g_activeJobs); }  // DAT_A0C00, only 06950/06B10
  u16 reason = 1;
  if (job.verifyParameter(&reason) && job.handleJob(&reason)) job.ReplySuccess(&job,&s);
  else                                                  job.ReplyFailure(&job,&s,reason);
  if (counted) InterlockedDecrement(&g_activeJobs);
  Release(boundChannel); return true;
}
```
* 067D0 = `LoadGuildRankingResultListJob` (Initialize `"hhq"`; failure reply cmd 14 `"hhqE"`,
  success composed `"hihqChqchhihiqq;"` with `FUN_56E0` seq values 2 and 10).
* 06950 = `InsertPlayerRatingScoreJob` (Initialize `"hiqQqhQiQqchsqcqss"`; failure reply cmd 17
  `"hiqQqhQcE"`, success cmd 16 `"hiqQqhQiQcii"`; increments global `A0C00`).
* 06B10 = `InsertRankingScoreJob` (Initialize `"hiqqhQqqqchscqss"`; failure cmd 20 `"hiqqhQcE"`,
  success cmd 19 `"hiqqhQqcii"`; increments global `A0C00`).
* 06CD0 = `DeletePlayerJob` (Initialize `"hQq"`; calls `verifyParameter` and `handleJob` only —
  **no reply packet**).
* Job validation ranges (from `verifyParameter`):
  `InsertRankingScoreJob`: seasonNumber!=0, requestId!=0, requestTime!=0,
  `1 <= seasonContentsType <= 8`, `playerJob != 0`, `playerId != 0`, `1 <= job <= 9`; else reason=6.
  `InsertPlayerRatingScoreJob`: seasonNumber!=0, requestId!=0, requestTime!=0,
  `1 <= seasonContentsType <= 9`, schedule!=0, `seasonType` in 1..2, playerId!=0,
  `playerType <= 1`, `playerName` buffer non-null, `1 <= job <= 10`; else reason=6.
  `LoadGuildRankingResultListJob`: fail reason 4 if already loaded (`+0xc == 0`); `handleJob`
  sets reason 4 on DB failure.

### 5.7 `GameChannel::send` and reply helpers
```c
bool GameChannel__send(GameChannel* ch, const char* fmt, ...) {
  Session* s = ch->vtable[0x30/8](ch);             // GetSession
  if (!s) { log0("session is null, wid:%d", ch->id); return false; }
  bool ok = Session_SendPacket(s, fmt, &varargs);  // first vararg is cmd
  Release(s); return ok;
}
// sub_3500: if (info) GameChannel__send(ch,"hqQqciiqqisq",7,
//   tid, info[1], info[8], info[0], info[0x38], info[0x3c], info[0x18], info[0x30],
//   info[0xa8], (wchar_t*)info+0x40, info[0x90]); log1("SendRetrievePlayerRankingInfoOk ...")
// sub_3690: if (tid && playerId) GameChannel__send(ch,"hqQqcE",8,
//   tid, playerType, playerId, seasonType, failReason); log1("SendRetrievePlayerRankingInfoFail ...")
```

### 5.8 Game-list XML loader (sub_03A10, 04090, 042C0, 04580)
```c
bool LoadGameListXml(path, Entry*** out, int* n) {
  if (!path || !*path) { log0("invalid xmlfile"); return false; }
  HMODULE h = LoadLibraryW(L"XmlReader_sv64.dll"); if (!h) { log0("%s missing",...); return false; }
  CreateXmlReader = GetProcAddress(h,"CreateXmlReader"); ...
  XmlReader* r = CreateXmlReader();
  if (_wcsicmp(GetInterfaceVersion(), L"13")) { log0("xml version mismatch, current-version:13, load-version:%s"); ... }
  if (!r->init(0,0,0)) { log0("init xmlreader fail"); ... }
  XmlNode* doc = r->read(path); if (!doc) { log0("read xml file fail"); ... }
  walk doc/root/children: for each element named "game":
      s = attr("service-type"), id = attr(<id literal>), ip = attr("ip-address"), port = attr("internal-port");
      if all non-empty: push_back({_wtoi(s),_wtoi(id),InetAddr(ip), (u16)_wtoi(port), ...});
      else log0("invalid attribute value, line:%d", node->line());
    for unknown elements: log0("unknown element '%s', line:%d", node->name(), node->line());
  allocate result array of pointers, one `Entry` (12 bytes) per record, log3("setup game list with xml complete")
}
bool ApplyGameList(mgr, list, n) {
  for i in 0..n-1: rec=list[i];
     if (!(e=FindGame(mgr, rec->serviceType, rec->id))) {
        e = new Entry; e->serviceType=..., e->id=..., e->ip=..., e->port=...;
        e->ref=1; e->vptr=6BBB0; e->idle=...; registerGame(mgr,e);
        log3("game serviceType:%d, id:%d added, ip:%s, port:%d", ...);
     } else {
        e->ip = rec->ip; e->port = rec->port;
        log3("game serviceType:%d, id:%d's ip/port changed, ip:%s, port:%d", ...);
     }
     Release(e);
  log3("setup game list complete, game-list-count:%d", n);
}
```
`FindGame` and `registerGame` walk a skip-list under `mgr->lock` using the 4-byte composite key
`(serviceType<<16)|id` stored at node `+0xc` (signed compare `<` / `<`).
`replaceGame` removes the node with the same key and inserts the new object.

### 5.9 Management dispatcher (sub_103B0)
```c
bool Manage_PacketHandler(mgr, s, p) {
  if (!s || !p) { log0(CRASH_INVALID_PARAM); Assert_FailW(...); return false; }
  u16* buf = *(u16**)(p+8);
  u16 sizeMinus2 = buf[0]-2;
  if (sizeMinus2 < 2) { log0("invalid packet size, size:%d, session-id:0x%I64X", sizeMinus2, s->id); return false; }
  u16 cmd = buf[1];
  if ((u16)(cmd-1) > 8) { log0("packet command out of range, cmd:%d, ..."); return false; }
  Entry16* e = &table[cmd*16];
  if (!e->fn) { log0("handler not exists, cmd:%d, ..."); return false; }
  Channel* ch = GetBoundChannel(s);
  bool handled = false;
  if (!e->flag8) {
     log1("handle begin, cmd:%d, session-id:0x%I64X", cmd,s->id);
     handled = e->fn(s,p);
     log1("handle end, ...");
  } else {
     if (!ch) { log0("unknown handler type, cmd:%d, ..."); }
     else if (!e->flag9) {
        log1("handle begin, cmd:%d, session-id:0x%I64X, mgt-wid:%d", cmd,s->id,ch->wid);
        e->fn(s,p);
        log1("handle end, ...");
     } else {
        Packet* alt=NULL; ResolveAltPacket(s,p,&alt);       // sub_2B7AA0
        if (alt) { log1("handle begin ... mgt-wid"); e->fn(s,alt); log1("handle end ..."); Release(alt); }
     }
     handled = true;
  }
  Release(ch); return handled;
}
```

### 5.10 Management hello (sub_28420)
```c
bool Manage_HelloReq(Session* s, Packet* p) {
  u16 cmd=0,mgtWid=0,version=0;
  if (!Packet_Decompose(p,"hhh",&cmd,&mgtWid,&version)) {
     log0("handle hello fail; decompose fail, session-id:0x%I64X, mgt-wid:%d, packet-version:%d",
          s->id,mgtWid,version);
     Session_SendFmt(s,"hh",3,1); return false;
  }
  if (version == 1) {
     ManagerChannel* c = alloc(0x30, "ManagePacketHandler.cpp");
     c->ref=1; c->base=10; c->wid=0; c->mgtWid=mgtWid; c->vptr=&VT_89860;
     c->Bind(c, s);                                  // vtable +0x20
     Session_SendFmt(s,"h",2);
     log3("handle hello ok, session-id:0x%I64X, mgt-wid:%d, packet-version:%d", s->id,mgtWid,version);
     Release(c); return true;
  }
  log0("handle hello fail; packet version mismatch, require-packet-version:%d, session-id:0x%I64X, mgt-wid:%d, packet-version:%d",
       1,s->id,mgtWid,version);
  Session_SendFmt(s,"hh",3,6); return false;
}
```

### 5.11 Management blacklist jobs
```c
// sub_28600 / sub_287C0 (same shape)
bool HandleBlacklist(Session* s, Packet* p) {
  if (!authed(s)) { log0("ManagePacketHandler.cpp", "not authed session, session:0x%.16I64X", s->id); return false; }
  Job j; u16 reason=1;
  if (Job__Initialize(&j,&p) /* "hqqQ": cmd,tid,playerId,playerType */) {
     if (!j.verify || !j.handle) { Session_SendFmt(s,"hqE", DELETE?6:9, j.tid, reason);
        log1("delete/insert black list job fail, tid:0x%I64X, playerId:0x%I64X, playerType:%d, failReason:%d",...); }
     else Session_SendFmt(s,"hq", DELETE?5:8, j.tid);
  }
  return true;
}
// DeleteBlackListJob::handleJob: default reason 3; if DB ret value == 2 -> reason 7.
```

## 6. Constants, enums, result codes, strings

* Game packet version required by hello: **6**.
* Management packet version required by hello: **1**.
* XmlReader interface version string: **"13"**.
* Arena/cluster boundary: `clusterId >= 10000` → `serviceType=2`, else `serviceType=1`.
* `cmd-offset` for game manager: **0**; no-auth command: **1**.
* Management command range: **1..9** (`(cmd-1) u16 <= 8`).
* Hello fail reasons: **2** decompose, **5** snapshot fallback (success code in the OK packet),
  **7** bad version, **9** IP mismatch, **11** session already exists.
* Retrieve-player-ranking fail reasons: **2** (decompose / GetRankingWithTopRanker / compose failure),
  **6** invalid param.
* Retrieve-pc-ranking fail reasons: **2** compose failure, **6** invalid param.
* Invalid-param bound checks (unsigned byte arithmetic): `seasonContentsType-1 <= 8` (game query,
  insert-ranking) or `<= 9` (insert-player-rating); `job-1 <= 8` or `<= 9`; blacklist playerType
  not explicitly range-checked in the handlers.
* Blacklist DB failure reasons: **3** default, **7** when DB return value is 2.
* Job invalid-parameter fail reason: **6**.
* Empty score sentinel: three qwords at globals `0xA1008`, `0xA1010`, `0xA1018`.
* IOCP event id used by the packet pump: **0x80** (`[packet-pump] ... event-id:0x80`).
* DLL: `XmlReader_sv64.dll`; exports `GetInterfaceVersion`, `CreateXmlReader`, `DestroyXmlReader`.
* Log tags: `game`, `gamemgr`, `game-channel`, `job context`, `manage`, `daemon-list`, `db`.
* Global counters: `A0B80` manage manager instances, `A0C00` active insert-score jobs,
  `A0B68` `g_daemon`, `A0B70` daemon start time, `A0B98` alert sender, `A0B68+0x800` ready flag.

## 7. Interfaces used from / provided to other subsystems

Provided:
* `GameChannelMgr::PacketHandler` is vtable slot +0x30 of the port callback object and is the
  single entry point for all game packets.
* `ManageChannel::PacketHandler` (sub_103B0) is the management entry point.
* Handler objects (`Entry`, manager session) implement `Bind`/`Close`/`GetSession`/`GetIdleTime`
  through vtable slots +0x20/+0x28/+0x30/+0x38; `Session_SendFmt` / `Session_SendPacketPtr` are the
  only reply primitives.
* `GameChannel::send` (sub_3460) is the channel-level compose-and-send helper used by both
  Send* helpers.

Used:
* `ThreadFreePacketPump` (`FUN_1FD0` → `FUN_19D0`/`FUN_1C10`) for asynchronous handler execution.
* `PlayerManager` (`FUN_15C0` lookup, `FUN_5440` isBlocked, `FUN_5530` ranking, `FUN_10E70` score).
* `RankingBoardManager::GetRankingWithTopRanker` (sub_13BB0) and `RankingSeason` (sub_21A30).
* `JobContext` job classes for all insert/load/delete operations; `RankingDB` stored procedures
  are invoked from their `handleJob` methods.
* `XmlReader_sv64.dll` for the game list; `SHCreateDirectoryExW`/`CreateFileW` for default file.

## 8. Open questions / UNVERIFIED

* **UNVERIFIED:** exact command id and field semantics of the two *composed* success replies
  (`"hihqCihhchiqq;"` from sub_6330 and `"hihqChqchhihiqq;"` from
  `LoadGuildRankingResultListJob`). The code passes `(wid, pcdbid)` / `(clusterId, startKey)` as the
  first two varargs to `FUN_56E0`, whose second parameter appears to be a *format-character count*
  (2), not a command; the first `h` therefore seems to be an echo of `wid`/`clusterId`. A reply
  command id was not located in the assembly. Reconstruct by copying the exact compose sequence.
* **UNVERIFIED:** whether the final `q` of `"hqQqciiqqisq"` carries `topRankerId` (+0x88) or
  `topRankerPrimaryScore` (+0x90). Assembly writes `[info+0x90]` into the final vararg slot; the
  debug log labels `+0x88` as topRankerId and `+0x90` as topRankerPrimaryScore, suggesting a
  decompiler/log-label mismatch. Emit exactly `[info+0x90]`.
* **UNVERIFIED:** the precise per-field names of the reply formats `"hiqQqhQiQcii"` / `"hiqQqhQcE"`
  / `"hiqqhQqcii"` / `"hiqqhQcE"`; only the compose argument offsets (documented in §4.2/§5.6) are
  certain.
* **UNVERIFIED:** pre-login restrictions on the management port beyond the two callbacks
  (`onAccept`, `onConnectForbidden`): the actual decision to call `connect forbidden` is inside
  framework code not included in the supplied decompilation.
* **UNVERIFIED:** the XML literal at `DAT_7ff6bfa0aa24` was inferred to be `id` from the live
  `game-list.config.xml`; the pointer was not dereferenced to a string during this analysis.
* **UNVERIFIED:** where/how the management manager object's handler table pointer is installed —
  the table at `0x9F190` is referenced only inside sub_103B0; no initialization site was found in
  the supplied files (game/infogate managers install theirs at RVA 16870/16667).
* **UNVERIFIED:** `LogWrite` level 0 is treated as `(error)` here because real log lines from
  level-0 call sites are labelled `(error)`; the briefing's level table says `0 = trace`.
* **UNVERIFIED:** the contents of the initial hello snapshot (`FUN_1A30`/sub_21A30) were only
  described, not re-derived field-by-field; use the format string verbatim.
* **UNVERIFIED:** which of the two C++ record formats `hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;`
  (hello) is sent with which leading command value; the composed builders never show an explicit
  command constant.

## 9. Reconstruction checklist

1. Implement the packet field engine exactly as described in the briefing (`h/q/Q/c/i/E/s/C/o/P`).
2. Define `Session` with the offsets in §3.2; auth predicate `channel != 0 && closing == 0`.
3. Define `GameChannelMgr` with the layout in §3.3 and the vtable in §3.3; install static handler
   table `9F290`, fragment table `A0A50`, `cmdOffset=0`, `noAuthCmd=1`; log line 118 at startup.
4. Implement `GameChannelMgr::PacketHandler` with the exact command extraction and three failure
   logs (lines 602/609/615/618/619), and the packet-pump copy (`len-2`, `buf+2`).
5. Implement the game handler table and all 11 functions of `GamePacketHandler.cpp` in address
   order, preserving validation order and result codes (§5.2–5.6).
6. Implement `GameChannel::send`, `SendRetrievePlayerRankingInfoOk/Fail` with the exact vararg order
   from §5.7; note the missing separator in the `lastAccumulationRequestTime:0x%I64Xranking:%d`
   log format (it is in the original).
7. Implement XML load/create with the exact element/attribute names, version check `"13"`, default
   file bytes, and every `[gamemgr]` log line from §4.5.
8. Implement the game record layout (serviceType@+0x28, id@+0x2a, ip@+0x2c, port@+0x30) and the
   skip-list key `(serviceType,id)` for find/register/replace.
9. Implement the management dispatcher with the 16-byte table at `0x9F190` (cmd 1/4/7 only) and
   the flags-driven branches; implement management hello with reply cmd 2/3.
10. Implement the four job classes with the `"hhq"`-style `Initialize` formats, verify ranges and
    `ReplySuccess`/`ReplyFailure` formats and result codes from §4.2/§4.3.
11. Reproduce all log strings verbatim, including the trailing space in
    `required-ip:%s ` and the typo `lastAccumulationRequestTime:0x%I64Xranking:%d`.
12. Treat every item in §8 as a place where the C++ reconstruction must be validated against
    packet captures or additional decompilation before assuming a field name.
