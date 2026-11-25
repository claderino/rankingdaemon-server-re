# REPORT JobContext.cpp / RankingDB.cpp — asynchronous jobs and SQL Server access

Scope: `C:\serverside_re\ranking\analysis\decomp\JobContext.cpp.c`, `RankingDB.cpp.c`,
`Db.cpp.c`, plus the callers in `ThreadFreePacketPump.cpp.c`, `GameChannel.cpp.c`,
`GamePacketHandler.cpp.c`, `InfoGatePacketHandler.cpp.c`, `ManagePacketHandler.cpp.c`
and `AccumulateSeasonInterimScoreJobTimer.cpp.c`. All RVAs below are image-base
relative (image base `0x7ff6bf9a0000`). Everything is read-only analysis; `D:\service\`
was not touched.

## 1. Summary

* There are **11 concrete job classes** in `JobContext.cpp.c` (32 functions total):
  `RetrieveRankingResultListJob`, `InsertPlayerRatingScoreJob`, `InsertRankingScoreJob`,
  `DeleteBlackListJob`, `InsertBlackListJob`, `DeletePlayerJob`,
  `LoadGuildRankingResultListJob`, plus four unnamed helpers/destructors and the two
  management-side `ReplyFailure` shims that are compiled into this translation unit.
* Jobs are **not** queued as work items: they are instantiated on the stack inside the
  packet handler, `Initialize()`d from the incoming packet, then `verifyParameter()`
  (vtable slot `+0x8`) and `handleJob()` (vtable slot `+0x10`) are invoked directly via
  the vtable; `ReplySuccess()` / `ReplyFailure()` send the answer (`Session_SendFmt` or
  `Session_SendPacketPtr`). See `GamePacketHandler.cpp.c:595-618, 682-690, 765-773,
  824-836` and `JobContext.cpp.c:1981-2044, 2083-2098`.
* `ThreadFreePacketPump` is used to hand the **incoming network packet** to a
  thread-free handler (`FUN_7ff6bf9a1fd0` in `GameChannel.cpp.c:1241` /
  `InfoGateChannel.cpp.c:1344`); its completion-queue event id is hard-coded **0x80**
  (`FUN_7ff6bf9a19d0`, `ThreadFreePacketPump.cpp.c:318, 332, 350`). The string
  `L"job context"` is the **log tag** of every JobContext log line, not a pump tag.
* All database access goes through `RankingDB`, which uses one ODBC connection pool
  (`Db.cpp`, DB id **1** in every call). For each call: `Db::AcquireTransaction` →
  `Prepare` → `BindParam` (return value first) → optionally `SQLBindCol` → `Execute` →
  optional `SQLFetch` loop → release transaction. All stored procedures are called as
  `{?=CALL dbo.usp_<Name>(...)}` with `?=1` bound as an OUTPUT int `dbRetValue`.
* The two "insert score" calls both invoke **the same stored procedure**
  `dbo.usp_InsertPlayerSeasonScore` with 21 parameters and differ only in which job
  fields are bound. All score inserts/updates write `ranking` and `rankingPerJob` back
  into the job (`+0x438/+0x43c` and `+0x440/+0x444`) and those are echoed in the reply.
* Fail reasons observed: `2,3,4,5,6,7,8,9,0x10,0x11,0x12,0x14`. Reply command ids:
  `0x10/0x11` (player rating), `0x13/0x14` (ranking score), `5/6` (delete black list),
  `8/9` (insert black list), `0x0e` (guild list failure), `2` (guild list success).

## 2. Functions

### 2.1 JobContext.cpp.c (32 functions)

| RVA | inferred C++ signature | purpose |
|---|---|---|
| 0A920 | `bool RetrieveRankingResultListJob::verifyParameter()` | reject already-loaded job (`worldId==0 || playerId==0`) |
| 0A990 | `bool RetrieveRankingResultListJob::handleJob(short* fail, wchar_t* session, void* ctx)` | call `RankingDB::RetrieveRankingResultList` |
| 0AA00 | `bool RetrieveRankingResultListJob::verifyResultInfo(ResultInfo*)` | season still active check |
| 0AB80 | `bool sub_0AB80(this, PacketBuilder*)` | compose ranking-list reply body (unnamed helper; probably `ReplySuccess` body) |
| 0AD40 | `bool InsertPlayerRatingScoreJob::Initialize(Packet**)` | decompose `"hiqQqhQiQqchsqcqss"` |
| 0B070 | `void InsertPlayerRatingScoreJob::ReplySuccess(Session**)` | `Session_SendFmt(..., "hiqQqhQiQcii", 0x10, ...)` |
| 0B2F0 | `void InsertPlayerRatingScoreJob::ReplyFailure(Session**, short fail)` | `Session_SendFmt(..., "hiqQqhQcE", 0x11, ...)` |
| 0B540 | `bool InsertPlayerRatingScoreJob::verifyParameter(short* fail)` | field-range validation, fail=6 |
| 0B760 | `bool InsertPlayerRatingScoreJob::handleJob(short* fail, wchar_t* session, void* ctx)` | full insert/update pipeline |
| 0CD40 | `bool InsertRankingScoreJob::Initialize(Packet**)` | decompose `"hiqqhQqqqchscqss"` |
| 0D050 | `void InsertRankingScoreJob::ReplySuccess(Session**)` | `"hiqqhQqcii"`, cmd `0x13` |
| 0D2D0 | `void InsertRankingScoreJob::ReplyFailure(Session**, short fail)` | `"hiqqhQcE"`, cmd `0x14` |
| 0D520 | `bool InsertRankingScoreJob::verifyParameter(short* fail)` | field-range validation, fail=6 |
| 0D6F0 | `bool InsertRankingScoreJob::handleJob(short* fail, wchar_t* session, void* ctx)` | same pipeline as above, shifted offsets |
| 0EAB0 | `bool DeleteBlackListJob::Initialize(Packet**)` | decompose `"hqqQ"` |
| 0EC10 | `void DeleteBlackListJob::ReplySuccess(Session**)` | `"hq"`, cmd `5` |
| 0ED20 | `bool DeleteBlackListJob::handleJob(short* fail, ...)` | `RankingDB::DeleteBlackList` |
| 0EDE0 | `bool InsertBlackListJob::Initialize(Packet**)` | decompose `"hqqQ"` |
| 0EF40 | `void InsertBlackListJob::ReplySuccess(Session**)` | `"hq"`, cmd `8` |
| 0F070 | `bool InsertBlackListJob::handleJob(short* fail, ...)` | blacklist + delete all scores |
| 0F3A0 | `bool DeletePlayerJob::Initialize(Packet**)` | decompose `"hQq"` |
| 0F510 | `bool DeletePlayerJob::handleJob(short*, ...)` | blacklist + delete all scores (no reply helpers) |
| 0F880 | `void ~RetrieveRankingResultListJob()` | releases intrusive result list, sets final vtable |
| 0F970 | `bool LoadGuildRankingResultListJob::verifyParameter()` | reject `clusterId==0` |
| 0F9D0 | `bool LoadGuildRankingResultListJob::handleJob(...)` | `RankingDB::LoadGuildRankingResultList` |
| 0FA40 | `bool LoadGuildRankingResultListJob::verifyResultInfo(info*)` | season still active check |
| 0FBC0 | `bool LoadGuildRankingResultListJob::Initialize(Packet**)` | decompose `"hhq"`, copy daemon world id |
| 0FD20 | `bool sub_0FD20(this, PacketBuilder*)` | compose guild-list reply body |
| 0FF10 | `void LoadGuildRankingResultListJob::ReplySuccess(Session**)` | `Session_SendPacketPtr`, format `"hihqChqchhihiqq;"`, cmd `2` |
| 10130 | `void LoadGuildRankingResultListJob::ReplyFailure(Session**, short fail)` | `"hhqE"`, cmd `0x0e` |
| 28600 | `bool DeleteBlackListJob::ReplyFailure(Session* manage, Packet*)` | manage-side shim, `"hqE"`, cmd `6` |
| 287C0 | `bool InsertBlackListJob::ReplyFailure(Session* manage, Packet*)` | manage-side shim, `"hqE"`, cmd `9` |

### 2.2 RankingDB.cpp.c (23 functions)

| RVA | inferred signature | SQL / purpose |
|---|---|---|
| 17C40 | `RankingDB::LoadActivatedSeason(int* dbRet, SeasonMgr*, wchar_t*, void*)` | `usp_LoadActivatedSeason` |
| 189A0 | `void sub_189A0(list-node*)` | free a season-info list node at `+0x148` |
| 189F0 | `RankingDB::LoadResultSeason(int*, SeasonMgr*, wchar_t*, void*)` | `usp_LoadResultSeason` |
| 196E0 | `RankingDB::LoadSeasonResultSchedule(int*, char isActivated, int seasonNumber, SeasonMgr*)` | `usp_LoadSeasonResultSchedule(?)` |
| 19F40 | `RankingDB::LoadLastAccumulateSeasonScoreTaskTime(int*, TaskState*, wchar_t*, void*)` | `usp_LoadLastAccumulateSeasonScoreTaskTime` |
| 1A370 | `RankingDB::LoadSeasonScorePerJob(int*, short*, int seasonNumber, void*, ScoreMgr*)` | `usp_LoadSeasonScorePerJob(?, ?, ?)` |
| 1B350 | `RankingDB::AccumulateSeasonInterimScore(int*, __time64 taskTime, wchar_t*, void*)` | `usp_AccumulateSeasonInterimScore(?)` |
| 1B640 | `RankingDB::InsertPlayerRatingScore(int*, Job*, wchar_t*, void*)` | `usp_InsertPlayerSeasonScore` (21 params) |
| 1BFD0 | `RankingDB::InsertRankingScore(int*, Job*, wchar_t*, void*)` | same SP, different field mapping |
| 1C900 | `RankingDB::DeleteBlackList(int*, BlacklistJob*, wchar_t*, void*)` | `usp_DeleteBlackList(?, ?)` |
| 1CB80 | `RankingDB::InsertBlackList(int*, playerType, wchar_t* playerId, void*)` | `usp_InsertBlackList(?, ?)` |
| 1CE10 | `RankingDB::RetrieveRankingResultList(int*, RetrieveJob*, wchar_t*, void*)` | `usp_RetrieveRankingResultList(?, ?)` |
| 1D710 | `RankingDB::LoadGuildRankingResultList(int*, GuildJob*, wchar_t*, void*)` | `usp_LoadGuildRankingResultList(?, ?, ?)` |
| 1E010 | `node* sub_1E010(a,b,node* data)` | allocate 0x18-byte intrusive list node, store data at `+0x10` |
| 1E080/1E170/1E260 | getters under critical section | `u16 @+0x92`, `u64 @+0x98`, `&obj+0xa0` |
| 1E350/1E370 | packet/list-object destructor helpers | vtable swap + `Packet_Release` |
| 1E3F0 | `bool sub_1E3F0(packetBuilder, seasonType, contentsType, ..., bool includeList, int* list)` | build one guild ranking element |
| 1E650 | `void sub_1E650(SRWLOCK*)` | free all ranking-list nodes |
| 1E720 | `bool sub_1E720(SRWLOCK*, int count, short* infos)` | rebuild ranking lists, broadcast changed lists |
| 1EC30 | `node* sub_1EC30(SRWLOCK*, node** out, u8 type, u8 job)` | find ranking list by `{type,job}` key |

### 2.3 Db.cpp.c wrapper (used API)

| RVA | name / role |
|---|---|
| 32530 | `Db::Init(connectionString)` — allocate env/connection-pool object (40 slots) |
| 326B0 | `Db::Release(dbId)` — `0` = all, `1..0x28` = individual pools |
| 327B0 | `Db::AcquireTransaction(int* dbRet, ...)` — pops statement from pool id **1** |
| 328D0 | `Db::ReleaseTransaction(tx)` — `SQLFreeStmt(...,0/2/3)` + pool push |
| 329A0 | `DbTimeToEpoch(short[6])` — `tm` → `_mktime64` |
| 32A30/32BA0/33380/333B0 | `SQLGetDiagRecW` diagnostic dump (`"%s: [%d] %s, %s"`) |
| 32BE0 | `Db::InitODBC()` — `SQLAllocHandle(SQL_HANDLE_ENV)`, ODBC v3 |
| 32CC0 | `DbConnection::CloseAll(tx)` |
| 32D70 | `DbTransaction::Prepare(tx, sql)` — `SQLPrepareW(stmt, sql, SQL_NTS)` |
| 32E20 | `DbTransaction::BindParam(tx, idx, ioType, ptr, bufLen, colSize, sqlType, cType, indicator)` — `SQLBindParameter` |
| 32F60 | `DbTransaction::Execute(tx)` — `SQLExecute` |
| 32FE0 | `DbTransaction::Fetch(tx)` — `SQLFetch` |
| 33070/33120/33230/332C0 | connect / statement setup / teardown |
| 32D70, 32E20, 32F60, 32FE0 | return **1** on success (`SQL_SUCCESS=0` or `SQL_SUCCESS_WITH_INFO=1`), **0** on `SQL_NO_DATA`/failure, **-1** from Fetch on ODBC error |

## 3. Data structures

### 3.1 Job object layouts (offsets from `this`)

`InsertPlayerRatingScoreJob` (size ≥ `0x41c`; from decompose order at `0AD40`, DB binds at `1B640`, replies at `0B070/0B2F0`):

| off | type | meaning (evidence) |
|---|---|---|
| 0x00 | vtable ptr | slots: `+0x08` verifyParameter, `+0x10` handleJob |
| 0x08 | `int` | rankingSeasonNumber (SP param 2) |
| 0x10 | `uint64` | requestId (SP param 3) |
| 0x18 | `uint64` | playerId (SP param 7, reply `q`) |
| 0x20 | `int16` | worldId (SP param 13) |
| 0x22 | `int8` | insertReason (SP param 14) |
| 0x24 | `int32` | ratingScore (SP param 11; widened to i64/u64 by SQL layer) |
| 0x28 | `int8` | isWin (SP param 12) |
| 0x30 | `uint64` | defaultPrimaryScore (SP param 10) |
| 0x38 | `int8` | seasonContentsType (SP param 5; also selects player-type group) |
| 0x3a | `int16` | seasonContentsScheduleNumber (SP param 6) |
| 0x3c | `uint64` | requestTime, decomposed as `Q` (SP param 4 is a `SQL_C_TYPE_TIMESTAMP` built from this value) |
| 0x3e | `wchar_t[0x21]` | playerName (SP param 9, 0x42-byte buffer) |
| 0x80 | `uint64` | guildId (SP param 16, nullable) |
| 0x88 | `int16` | playerType/job selector (SP param 15; verified 1..10, handler uses `*(char*)+0x88` as SP-ish type) |
| 0x90 | `uint64` | job id (SP param 15 for ranking job / 15 here) — `UNVERIFIED: +0x88 vs +0x90 naming; see §8` |
| 0x98 | `wchar_t[0x21]` | guildName (SP param 17, 0x322-byte buffer) |
| 0x400 | `uint64` | extra accumulated value (SP param 18; not shown in logs) |
| 0x408 | `uint64` | accumulatedPrimaryScore (SP param 19) |
| 0x410 | `uint64` | accumulatedSecondaryScore (SP param 20) |
| 0x418 | `uint8` | isBlock (SP param 21, `SQL_C_BIT`) |
| 0x420..0x428 | bytes | work buffer for score triple / log summary |
| 0x438 | `int32` | ranking (reply) |
| 0x43c | `int32` | rankingPerJob (reply) |

`InsertRankingScoreJob` (from `0CD40`, `1BFD0`, `0D050/0D2D0`):

| off | type | meaning |
|---|---|---|
| 0x08 | `int` | rankingSeasonNumber |
| 0x10 | `uint64` | requestId |
| 0x18 | `uint64` | playerId |
| 0x20 | `int16` | worldId |
| 0x22 | `int8` | insertReason |
| 0x28 | `uint64` | defaultPrimaryScore (SP param 10) |
| 0x30 | `uint64` | primaryScore (SP param 11) |
| 0x38 | `uint64` | secondaryScore (SP param 12) |
| 0x40 | `uint64` | requestTime (timestamp source) |
| 0x48 | `int8` | seasonContentsType (SP param 5) |
| 0x4a | `int16` | seasonContentsScheduleNumber (SP param 6) |
| 0x4c | `int16` | playerType (SP param 8) |
| 0x4e | `wchar_t[0x21]` | playerName (SP param 9) |
| 0x90 | `int16` | job (SP param 15) |
| 0x98 | `uint64` | guildId (SP param 16, nullable) |
| 0xa0 | `wchar_t[0x40]` | guildName (SP param 17, 0x320-byte buffer) |
| 0xe2 | `wchar_t[0x191]` | logSummary (SP param 17 of rating job / guild name length here; see §8) |
| 0x408/0x410/0x418/0x420 | `uint64/uint64/uint64/uint8` | accumulated values / isBlock (SP params 18-21) |
| 0x440/0x444 | `int32` | ranking / rankingPerJob |

`RetrieveRankingResultListJob`: `+0x08` `int16` worldId (a request "already loaded" flag),
`+0x10` `uint64` playerId, `+0x18` intrusive list head of result records, `+0x20` list
count. Result record (built at `1CE10`): 7 qwords: `{u64 seasonNumber, u64 playerId,
short seasonContentsType, short worldId, u64 score, u64 lastModTime, u64 ...}`.
`+0x28` of a result record compared with `season->+0x110` in `verifyResultInfo`.

`LoadGuildRankingResultListJob`: `+0x08` `int32` worldId (copied from
`g_daemon->+0x728->+0x5c`), `+0x0c` `int16` clusterId, `+0x10` `uint64` startSearchKey,
`+0x18` intrusive list head, `+0x20` count. Guild result row = 7 qwords built at
`1D710` from columns 1..10.

`DeleteBlackListJob` / `InsertBlackListJob`: `+0x08` `uint64` tid (transaction id),
`+0x10` `uint64` playerId, `+0x18` `int8` playerType. The manage-side
`ReplyFailure` shims treat the first argument as a `Session*` (`session @+0xc0`,
authed flag `+0xd0`, id `+0x68`) and the second as packet payload.

`DeletePlayerJob`: `+0x08` `int8` playerType, `+0x10` `uint64` playerId.

`DbTransaction` (`Db.cpp`): `+0x00` dbId (1), `+0x08` connection handle,
`+0x10` statement handle, `+0x18` "cols bound" flag, `+0x19` "prepared" flag,
`+0x20/+0x28` intrusive pool links.

### 3.2 Vtables / dispatch

Job vtables are anonymous `PTR_FUN_*` / `PTR_LAB_*` tables in `.rdata`
(`0xA0CCD8`, `0xA0CCA8`, `0xA18530`, `0xA18548`, `0xA18560`, `0xA18578`, `0xA18590`).
Slot `+0x00` destructor, `+0x08` `verifyParameter(short* fail)`, `+0x10`
`handleJob(short* fail, ...)` (as invoked at `GamePacketHandler.cpp.c:608-610,
684-686, 767-769, 831-833`). `UNVERIFIED: exact vtable slot→symbol map was not
recovered; showfn.py does not annotate these .rdata addresses`.

## 4. Externally visible behaviour

### 4.1 Wire replies (format strings verbatim, in bind order)

`Session_SendFmt(session, fmt, cmd, ...)` composes a packet beginning `h cmd` then the
format string; the first `h` in the listed format is the value after the command.

| job | cmd (u16) | format string | values (`c`=u8, `h`=u16, `i`/`q`/`Q`=u32/u64, `E`=u16) |
|---|---|---|---|
| InsertPlayerRatingScoreJob reply OK | `0x10` | `"hiqQqhQiQcii"` | seasonNumber, requestId, requestTime, contentsType, playerId, playerType, playerName, worldId, insertReason, ranking(+0x438), rankingPerJob(+0x43c) |
| InsertPlayerRatingScoreJob reply FAIL | `0x11` | `"hiqQqhQcE"` | same through playerName, then isWin, failReason |
| InsertRankingScoreJob reply OK | `0x13` | `"hiqqhQqcii"` | seasonNumber, requestId, requestTime, contentsType, playerId, playerType, playerName, worldId, insertReason, ranking(+0x440), rankingPerJob(+0x444) |
| InsertRankingScoreJob reply FAIL | `0x14` | `"hiqqhQcE"` | same through playerName, then contentsType-ish field, failReason |
| DeleteBlackListJob OK | `5` | `"hq"` | tid(+8) |
| DeleteBlackListJob FAIL (manage) | `6` | `"hqE"` | tid, failReason |
| InsertBlackListJob OK | `8` | `"hq"` | tid(+8) |
| InsertBlackListJob FAIL (manage) | `9` | `"hqE"` | tid, failReason |
| LoadGuildRankingResultListJob OK | `2` | `"hihqChqchhihiqq;"` | built by `FUN_7ff6bf9a2110`, sent with `Session_SendPacketPtr`; one element per result via `FUN_7ff6bf9a56e0(pkt,10,...)` |
| LoadGuildRankingResultListJob FAIL | `0x0e` | `"hhqE"` | clusterId, startSearchKey, failReason |
| RetrieveRankingResultListJob OK | `UNVERIFIED: cmd` | body built by `FUN_7ff6bf9aab80`: `FUN_7ff6bf9a56e0(pkt,8,result+8,result+0xc)` repeated; header `FUN_7ff6bf9a56e0(pkt,2,...)` in the sibling guild path |

### 4.2 Result codes / fail reasons

| value | where set | meaning |
|---|---|---|
| 2 | both insert-job handlers (board/player failure), blacklist job handlers | generic internal failure (ranking board / add player / delete score) |
| 3 | `DeleteBlackListJob::handleJob`, `InsertBlackListJob::handleJob` | default DB-failure code for blacklist operations |
| 4 | all job `handleJob` before DB call | DB failure (also used as initial "dbRetValue" marker) |
| 5 | `sub_0A??`/manage shim initial value | initial `failReason` in manage-side `ReplyFailure` |
| 6 | both `verifyParameter` and player-type mismatch | invalid parameter |
| 7 | `DeleteBlackListJob::handleJob` when `dbRetValue==2` | delete black list: duplicate/missing row |
| 8 | `InsertBlackListJob::ReplySuccess` cmd; `uVar10=8` when `dbRetValue==2` | insert black list success cmd / dbRetValue-2 case |
| 9 | `InsertBlackListJob::ReplyFailure` cmd | insert black list failure cmd |
| `0x10` | `InsertPlayerRatingScoreJob::handleJob` | expired ranking season |
| `0x11` | both insert-job handlers | blocked player (`isBlock != 0`) |
| `0x12` | both insert-job handlers when `dbRetValue==2` | DB duplicate/precondition failure |
| `0x14` | `InsertRankingScoreJob::handleJob` | expired ranking season (ranking-score variant) |

`dbRetValue` is the OUTPUT value of stored procedure parameter 1; `0` means stored
procedure success, `2` is the only special non-zero value treated specially by the jobs.

### 4.3 SQL text (verbatim)

```text
{?=CALL dbo.usp_LoadActivatedSeason}
{?=CALL dbo.usp_LoadResultSeason}
{?=CALL dbo.usp_LoadSeasonResultSchedule(?)}
{?=CALL dbo.usp_LoadLastAccumulateSeasonScoreTaskTime}
{?=CALL dbo.usp_LoadSeasonScorePerJob(?, ?, ?)}
{?=CALL dbo.usp_AccumulateSeasonInterimScore(?)}
{?=CALL dbo.usp_InsertPlayerSeasonScore(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)}   (21 '?' total)
{?=CALL dbo.usp_DeleteBlackList(?, ?)}
{?=CALL dbo.usp_InsertBlackList(?, ?)}
{?=CALL dbo.usp_RetrieveRankingResultList(?, ?)}
{?=CALL dbo.usp_LoadGuildRankingResultList(?, ?, ?)}
```

`UNVERIFIED: the stored procedures' internal T-SQL and the meaning of the numeric
`dbRetValue` values (other than `0` and `2`) cannot be recovered from the binary.`

### 4.4 Log lines (format strings verbatim)

Tag is always `L"job context"` (or `L"db"` in RankingDB); function name is shown.

JobContext.cpp (line numbers in parentheses):

* `(0x2d)` `[%s], %s; already loaded, worldId:%d, playerId:0x%I64X`
* `(0x39)` `[%s], %s; failed to retrieve ranking result list, dbRetValue:%d`
* `(0x43)` `== CRASH == [%s], %s; invalid param, worldId:%d, playerId:%d`
* `(0x49)` `== CRASH == [%s], %s; failed to get ranking season mgr for verify result info, worldId:%d, playerId:%d`
* `(0x9e)`, `(0x328)`, `(0x450)`, `(0x3bd)` `== CRASH == [%s], %s; invalid param, packet:%p`
* `(0xba)` `[%s], %s; initialize ok, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d`
* `(0xb6)`, `(0x1d3)`, `(0x2d3)`, `(0x334)`, `(0x3c8)`, `(0x45b)` `[%s], %s; failed to decompose packet, packet:%p`
* `(0xc2)`, `(0xdc)`, `(0x2df)`, `(0x340)`, `(0x49c)`, `(0x4b6)` `== CRASH == [%s], %s; invalid param, session:%p`
* `(0xd4)` `[%s], %s; insert player season score ok, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d, ranking:%d, rankingPerJob:%d`
* `(0xeb)` `[%s], %s; insert player season score fail, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d, failReason:%d`
* `(0xfe)` `[%s], %s; failed to insert player rating score, invalid param, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d`
* `(0x10b)` `== CRASH == [%s], %s; failed to insert player season score, invalid ranking board manager, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d`
* `(0x114)` `== CRASH == [%s], %s; failed to get ranking season mgr, <same field list as 0x10b>`
* `(0x119)` `[%s], %s; is expired ranking season, <same field list>`
* `(0x123)` `[%s], %s; failed to insert player season score, dbRetValue:%d, <same field list>`
* `(0x12e)` `[%s], %s; failed to insert player season score, blocked player, <same field list>`
* `(0x136)` `[%s], %s; failed to insert player season score, invalid player type, <same field list>`
* `(0x144)` `[%s], %s; is not rankable score, <same field list>`
* `(0x14b)` `== CRASH == [%s], %s; failed to delete old score, <same field list>`
* `(0x175)` `[%s], %s; failed to add player, <same field list>`
* `(0x19f)` `[%s], %s; failed to insert ranking board, <same field list>`
* `(0x1a1)` `[%s], %s; failed to update ranking board, <same field list>, oldScore:%016I64X %016I64X %016I64X`
* `(0x1bd)` `== CRASH == [%s], %s; insert ranking score job initialize fail, invalid param, packet:%p`
* `(0x1df)` `== CRASH == [%s], %s; insert ranking score job, reply success, invalid session, session:%p`
* `(0x1ef)` `[%s], %s; insert ranking score ok, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:0x%I64X, primaryScore:0x%I64X, secondaryScore:0x%I64X, worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d, ranking:%d, rankingPerJob:%d`
* `(0x1f7)` `== CRASH == [%s], %s; insert ranking score job reply failure, invalid session, session:%p`
* `(0x205)` `[%s], %s; insert ranking score job fail, <insert-ranking-field-list>, failReason:%d`
* `(0x212)` `[%s], %s; failed to insert ranking score, invalid param, <insert-ranking-field-list>`
* `(0x21f)` `== CRASH == [%s], %s; invalid ranking board manager, <insert-ranking-field-list>`
* `(0x226)` `== CRASH == [%s], %s; failed to get ranking season mgr, <insert-ranking-field-list>`
* `(0x22b)` `[%s], %s; is expired ranking season, <insert-ranking-field-list>`
* `(0x235)` `[%s], %s; failed to insert ranking score, dbRetValue:%d, <insert-ranking-field-list>`
* `(0x240)` `[%s], %s; failed to insert player season score, blocked player, <insert-ranking-field-list>`
* `(0x24e)` `[%s], %s; is not rankable score, <insert-ranking-field-list>`
* `(0x255)` `== CRASH == [%s], %s; failed to delete old score, <insert-ranking-field-list>`
* `(0x281)` `[%s], %s; failed to add player, <insert-ranking-field-list>`
* `(0x2ad)` `[%s], %s; failed to insert ranking board, <insert-ranking-field-list>`
* `(0x2af)` `[%s], %s; failed to update ranking board, <insert-ranking-field-list>, oldScore:%016I64X %016I64X %016I64X`
* `(0x2c7)`, `(0x2c7)`, `(0x328)` `== CRASH == [%s], %s; invalid param, packet:%p`
* `(0x2d7)`, `(0x338)` `[%s], %s; initialize ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x2e5)` `[%s], %s; delete black list job ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x2f3)` `[%s], %s; delete black list job fail, tid:0x%I64X, playerId:0x%I64X, playerType:%d, failReason:%d`
* `(0x314)` `[%s], %s; failed to delete black list job, dbRetValue:%d, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x346)` `[%s], %s; insert black list job ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x354)` `[%s], %s; insert black list job fail, tid:0x%I64X, playerId:0x%I64X, playerType:%d, failReason:%d`
* `(0x375)` `[%s], %s; failed to insert black list job, dbRetValue:%d, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x37b)` `[%s], %s; failed to insert black list job, invalid ranking board manager, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x382)` `[%s], %s; failed to insert black list job, invalid ranking season manager, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x38d)` `[%s], %s; failed to insert black list job, failed to get activated season info, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x3a2)` `[%s], %s; failed to delete player score, tid:0x%I64X, playerId:0x%I64X, playerType:%d`
* `(0x3cc)` `[%s], %s; initialize ok, playerType:%d, playerId:0x%I64X`
* `(0x3dd)` `[%s], %s; delete player job, failed to insert black list, dbRetValue:%d, playerType:%d, playerId:0x%I64X`
* `(0x3e3)` `[%s], %s; delete player job, invalid ranking board manager, playerType:%d, playerId:0x%I64X`
* `(0x3e9)` `[%s], %s; delete player job, invalid ranking season manager, playerType:%d, playerId:0x%I64X`
* `(0x3f4)` `[%s], %s; delete player job, failed to get activated season info, playerType:%d, playerId:0x%I64X`
* `(0x3fa)` `[%s], %s; delete player job, failed to get player, playerType:%d, playerId:0x%I64X`
* `(0x406)` `[%s], %s; delete player job, failed to delete score, playerType:%d, playerId:0x%I64X`
* `(0x40a)` `[%s], %s; delete player job, delete score ok, seasonContentsType:%d, playerType:%d, playerId:0x%I64X`
* `(0x421)` `[%s], %s; already loaded, clusterId:%d, startSearchKey:0x%I64X`
* `(0x42d)` `[%s], %s; failed to retrieve ranking result list, dbRetValue:%d`
* `(0x437)` `== CRASH == [%s], %s; invalid param, clusterId:%d, startSearchKey:0x%I64X`
* `(0x43d)` `== CRASH == [%s], %s; failed to get ranking season mgr for verify result info, clusterId:%d, startSearchKey:0x%I64X`
* `(0x450)` `== CRASH == [%s], %s; invalid param, packet:%p`
* `(0x461)` `[%s], %s; initialize ok, clusterId:%d, startSearchKey:%d`
* `(0x49c)` `== CRASH == [%s], %s; invalid param, session:%p`
* `(0x4ae)` `[%s], %s; reply success, clusterId:%d, startSearchKey:%d`
* `(0x4b6)` `== CRASH == [%s], %s; invalid param, session:%p`
* `(0x4c0)` `[%s], %s; replay fail, clusterId:%d, startSearchKey:%d, failReason:%d` (typo "replay" is in the binary)
* Manage shims additionally emit `[manage], not authed session, session:0x%.16I64X` (`ManagePacketHandler.cpp:38/51`).

RankingDB.cpp (all tag `L"db"` unless noted):

* `== CRASH == [%s], %s; invalid parameter, seasonManager:0x%p` (0x18, 0x9a, 0x11b)
* `== CRASH == [%s], %s; invalid parameter, scoreManager:0x%p` (0x1d1)
* `[%s], %s; failed to acquire transaction, dbId:%d` (0x1e, 0xa0, 0x121, 0x185, 0x1d7, 0x267, 0x29b, 0x302, 0x357, 0x37e, 0x3a5, 0x3f4)
* `[%s], %s; failed to prepare sql, query:%s` (0x24, 0xa6, 0x127, 0x18b, 0x1dd, 0x26d, 0x2a1, 0x308, 0x35d, 0x384=900, 0x3ab, 0x3fa)
* `[%s], %s; failed to bind sql` (0x93, 0x114, 0x17c, 0x1ca, 0x25f, 0x293, 0x2fa, 0x34f, 0x376, 0x39d, 0x3ec, 0x43d)
* `[%s], %s; failed to execute stored procedure, dbRetValue:%d` (0x60, 0xe1, 0x157, 0x1ac, 0x21b, 0x289, 0x2ee, 0x343, 0x36c, 0x393, 0x3cb, 0x41c)
* `[%s], %s; failed to fetch` (0x71, 0xf2, 0x165, 0x1b5, 0x227, 0x3d8, 0x429)
* `[%s], %s; sql no data` (0x1b9, level 1)
* `[%s], %s; failed to add activated season info, rankingSeasonNumber:%d` (0x83)
* `[%s], %s; failed to add result season info, rankingSeasonNumber:%d` (0x104)
* `[%s], %s; failed to load activated season result schedule, rankingSeasonNumber:%d` (0x88)
* `[%s], %s; failed to load result season result schedule, rankingSeasonNumber:%d` (0x109)
* `[%s], %s; failed to add result schedule, rankingSeasonNumber:%d, rankingResultScheduleNumber:%d` (0x171)
* `[%s], %s; failed to add player, playerType:%d, seasonContentsType:%d, rankingSeasonNumber:%d, playerId:0x%I64X, playerName:%s, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, worldId:%d, job:%d, guildId:0x%I64X, guildName:%s, lastModificationLogId:0x%I64X, lastModificationTime:0x%I64X, logSummary:%s` (0x236)
* `[%s], %s; failed to insert score, <same field list>` (0x24b)
* `[%s], %s; insert player season score ok, <InsertPlayerRatingScoreJob field list without ranking>` (0x2f5, level 1)
* `[%s], %s; insert ranking score ok, <InsertRankingScoreJob field list without ranking>` (0x34a, level 1)
* Db.cpp diagnostics: `DbTransaction::BindCol(), Not initialized` (source\Db.cpp:0x11e), `SQLBindCol(%d, %d, %d, %p, %p)`, `SQLBindParameter(%d, %d, %d, %d, %d, %d, %p, %d, %p)`, `SQLPrepare(%s)`, `SQLExecute()`, `SQLFetch()`, `Invalid DB ID, %d, %p`, `%s: [%d] %s, %s`.

## 5. Algorithms (C-like pseudocode)

### 5.1 `RetrieveRankingResultListJob` (0A920-0AB80, 0F880)

```
bool verifyParameter(this):
    if (this->worldId == 0 || this->playerId == 0) { log(0,"[job context]...already loaded, worldId:%d, playerId:0x%I64X",...); return false; }
    return true;

bool handleJob(this, short* fail, wchar_t* session, void* ctx):
    int dbRet=0; *fail = 4;
    dbRet = RankingDB::RetrieveRankingResultList(&dbRet, this, session, ctx); // returns bool
    if (!ok) { log(... "dbRetValue:%d", dbRet); return false; }
    return true;

bool verifyResultInfo(this, info):                       // 0AA00
    assert(info != 0);
    seasonMgr = g_daemon->seasonManager;                 // +0x818
    assert(seasonMgr != 0);
    season = seasonMgr->getSeasonByNumber(info->seasonNumber); // sub_0C1950(info+8)
    return season != 0 && season->lastAccumulatedTime(+0x110) >= info->time(+0x28);

bool sub_0AB80(this, packet):
    ensureCapacity(packet, 2); PacketUtil_BeginRepeat(pkt, pktBuilder);
    for (node = this->results.head.next; node != head; node = node->next):
        info = node->result;
        if (info && verifyResultInfo(this, info)):
            ensureCapacity(...);
            compose(pkt, "hh", ...);                      // FUN_7ff6bf9a56e0(pkt,8, info->+8, info->+0xc)
            incRepeatCount(pkt);
    PacketUtil_EndRepeat(pkt); return true;

~RetrieveRankingResultListJob():                          // 0F880
    set vtable; for each result node: release node->result (RefCntObject.h:419);
    clear list; release sentinel; set final vtable.
```

### 5.2 `InsertPlayerRatingScoreJob` (0AD40-0B760)

```
bool Initialize(this, Packet** pp):
    assert(pp && *pp);
    int n=0;
    n = Packet_Decompose(*pp, "hiqQqhQiQqchsqcqss", &n,
          &this->seasonNumber(+8), &this->requestId(+0x10), &this->requestTime(+0x3c),
          &this->playerId(+0x18), &this->worldId(+0x20), &this->insertReason(+0x22),
          &this->ratingScore(+0x24), &this->isWin(+0x28), &this->defaultPrimaryScore(+0x30),
          &this->seasonContentsType(+0x38), &this->scheduleNumber(+0x3a),
          this->playerName(+0x3e), 0x21, &this->guildId(+0x80), &this->field88(+0x88),
          &this->field90(+0x90), this->guildName(+0x98), 0x21,
          this->logSummary(+0xda), 0x191);
    if (n) log(1, "initialize ok, ..."); else log(0, "failed to decompose packet, packet:%p");
    return n != 0;

bool verifyParameter(this, short* fail):
    if (seasonNumber==0 || requestId==0 || defaultPrimaryScore(+0x30)==0 ||
        seasonContentsType < 1 || > 9 || scheduleNumber==0 ||
        field3c < 1 || > 2 || playerId(+0x18)==0 ||
        isWin(+0x28) > 1 || worldId(+0x20)==0 ||
        field88 < 1 || > 10):
           log(... "failed to insert player rating score, invalid param, ..."); *fail=6; return false;
    return true;

bool handleJob(this, short* fail, wchar_t* session, void* ctx):
    boardMgr = g_daemon->boardManager(+0x828); assert(boardMgr); *fail = 2 if null;
    seasonMgr = g_daemon->seasonManager(+0x818); assert(seasonMgr);
    if (FUN_9C20E0(seasonMgr, seasonNumber) == 1): log("is expired ranking season"); *fail=0x10; return false;
    *fail = 4;
    int dbRet=0; ok = RankingDB::InsertPlayerRatingScore(&dbRet, this, session, ctx);
    if (!ok): log("failed to insert player season score, dbRetValue:%d,...");
              if (dbRet==2) *fail=0x12; return false;
    if (isBlock(+0x418)): log("blocked player"); *fail=0x11; return false;
    group = mapPlayerType(seasonContentsType(+0x38)): <1->0; 1..7->1; 8->2; 9->1;
    if ((short)group != field3c): log("invalid player type"); *fail=6; return false;
    player = FUN_9B15C0(g_daemon->scoreManager(+0x820), &scores, field3c, playerId(+0x18));
    if (player) (scores0,scores1,scores2) = FUN_9B0E70(player, localBuf, seasonContentsType);
    rankable = FUN_9C2200(seasonMgr, seasonNumber, accumulatedPrimary(+0x408));
    if (!rankable):
       log(1,"is not rankable score,...");
       if (scores != g_defaultScore(+0xA1008,+0xA1010,+0xA1018)):
           if (!player || !RankingBoardManager::DeleteScore(boardMgr, player, type, &scores)):
               assert(log "failed to delete old score"); *fail=2; goto done;
           FUN_9B0AD0(player, type, &g_defaultScore, 0);
           ok = FUN_9B0B70(player, type, defaultPrimaryScore(+0x30), playerName,
                           worldId(+0x20), field88, field90(+0x90), guildName(+0x98), 0);
    else:
       if (!player): build 0x3f8-byte playerData from fields, call FUN_9B1880(...) to AddPlayer;
                     if failed: assert "failed to add player"; *fail=2; goto done;
       if (scores == default): ok = RankingBoardManager::InsertScoreForRatingScoreType(
                 boardMgr, player, +0x38, +0x3c, playerId, field88,
                 +0x408, +0x410, +0x30, +0x400, +0x420, &ranking(+0x438), &perJob(+0x43c));
       else: ok = RankingBoardManager::UpdateScoreForRatingScoreType(
                 boardMgr, player, +0x38, &scores, +0x408, +0x410, +0x30, +0x400,
                 playerName, worldId, (char)field88, +0x90, guildName,
                 &ranking(+0x438), &perJob(+0x43c), L"");
    if (!ok): log("failed to insert/update ranking board,... oldScore:..."); *fail=2; goto done;
    InterlockedIncrement(&g_daemon->counter(+0xbc0));
done: if (player) RefCnt_Release(player,...); return *fail==0;   // success => true

void ReplySuccess(this, Session** s):
    assert(*s);
    Session_SendFmt(*s, "hiqQqhQiQcii", 0x10, seasonNumber, requestId, requestTime,
        contentsType, playerId, playerType, playerName, worldId, insertReason,
        ranking(+0x438), rankingPerJob(+0x43c));
    log(1, "insert player season score ok, ... ranking:%d, rankingPerJob:%d");

void ReplyFailure(this, Session** s, short fail):
    assert(*s); Session_SendFmt(*s,"hiqQqhQcE",0x11,... fail);
    log(1, "insert player season score fail, ... failReason:%d");
```

### 5.3 `InsertRankingScoreJob` (0CD40-0EAB0)

Same algorithm with these differences: decompose `"hiqqhQqqqchscqss"`; fields at
`+0x40` requestTime, `+0x48` contentsType, `+0x4a` scheduleNumber, `+0x4c` playerType,
`+0x4e` playerName, `+0x28/0x30/0x38` primary/secondary/default scores, `+0x90` job,
`+0xa0` guildId, `+0xe2` guildName, `+0x410/0x418/0x420` accumulated scores/isBlock,
`+0x440/+0x444` ranking/perJob. Expired season → `*fail=0x14`. The ranking-board call
always uses hard-coded playerType `1` for lookup (`FUN_9B15C0(..., '\x01', playerId)`),
and passes `+0x4e/+0x20/+0x90/+0xa0/+0xe2` to `UpdateScoreForRatingScoreType`.
`verifyParameter`: `seasonNumber==0 || requestId==0 || requestTime(+0x40)==0 ||
contentsType-1 > 8 || scheduleNumber==0 || playerId==0 || worldId==0 || field90-1 > 8`
→ fail=6. Replies: cmd `0x13`/`0x14` with `"hiqqhQqcii"` / `"hiqqhQcE"`.

### 5.4 Blacklist / delete-player jobs (0EAB0-0F880)

```
DeleteBlackListJob::Initialize: assert(packet); Packet_Decompose(*pp,"hqqQ",&n,&tid,&playerId,&playerType);
handleJob: int dbRet=0; *fail=3; ok=RankingDB::DeleteBlackList(&dbRet,this,...);
           if(!ok) { if(dbRet==2) *fail=7; log("failed to delete black list job, dbRetValue:%d,..."); }
ReplySuccess: Session_SendFmt(*s,"hq",5,tid); log("delete black list job ok,...");

InsertBlackListJob::handleJob:
    *fail=3; ok=RankingDB::InsertBlackList(&dbRet, playerType(+0x18), (wchar_t*)playerId(+0x10), ctx);
    if(!ok) { if(dbRet==2) *fail=8; log("failed to insert black list job, dbRetValue:%d,..."); return false; }
    boardMgr = g_daemon->+0x828; if(!boardMgr) { log(0x37b); *fail=2; return false; }
    seasonMgr = g_daemon->+0x818; if(!seasonMgr) { log(0x382); *fail=2; return false; }
    u8 count=0; short seasons[64]; if(!FUN_9C17D0(seasonMgr,&count,seasons)) { log(0x38d); *fail=2; return false; }
    if (playerType==1) player = FUN_9B15C0(scoreMgr, &p, 1, playerId);
    if (player) for(i=0;i<count;i++):
         scores=FUN_9B0E70(player,&local,seasons[i*6]);
         if (scores != g_defaultScore) if(!RankingBoardManager::DeleteScore(boardMgr,player,seasonType,&scores)):
              log(0x3a2); *fail=2; release(player); return false;
    release(player); return true;
ReplySuccess: Session_SendFmt(*s,"hq",8,tid); log("insert black list job ok,...");

DeletePlayerJob::handleJob:
    int dbRet=0; ok=RankingDB::InsertBlackList(&dbRet, playerType(+8), playerId(+0x10), ctx);
    if(!ok) { log("delete player job, failed to insert black list, dbRetValue:%d,..."); return false; }
    boardMgr/seasonMgr checks; FUN_9C17D0 get activated seasons;
    player = FUN_9B15C0(scoreMgr,&p, playerType(+8), playerId(+0x10));
    if(!player) { log(0x3fa); return false; }
    for each season: if scores != default: if (!DeleteScore) { log(0x406); return false; }
                      else log(1,"delete score ok, seasonContentsType:%d,...");
    return true;   // no reply helpers in this TU
```

Manage-side shims `28600/287C0`: check session `+0xc0 != 0 && authed(+0xd0)==0`,
`RefCnt_AddRef`, initialize the job from the packet, call `verifyParameter` then
`handleJob`; on failure `Session_SendFmt(manage,"hqE",6|9,tid, failReason)`; on success
call the job's `ReplySuccess`; else log `[manage], not authed session, session:0x%.16I64X`.

### 5.5 Guild/ranking list jobs

```
LoadGuildRankingResultListJob::Initialize: decompose "hhq" -> +0xc clusterId, +0x10 startSearchKey;
    +8 = g_daemon->+0x728->+0x5c (worldId); log "initialize ok, clusterId:%d, startSearchKey:%d".
verifyParameter: if (clusterId==0) log "already loaded, clusterId:%d, startSearchKey:0x%I64X"; return false;
handleJob: int dbRet=0; *fail=4; ok=RankingDB::LoadGuildRankingResultList(&dbRet,this,...);
    if(!ok) log("failed to retrieve ranking result list, dbRetValue:%d");
verifyResultInfo: season = seasonMgr->getSeasonByNumber(info->+0x18);
    return season && season->+0x110 >= info->+0x30;
sub_0FD20: FUN_7ff6bf9a56e0(pkt,2,clusterId,startSearchKey); BeginRepeat;
    for info in list: if verifyResultInfo: compose(pkt,10, info->seasonType(*short), *(u64*)(info+4)); incRepeat;
    EndRepeat.
ReplySuccess: build packet "hihqChqchhihiqq;" cmd 2; if build fails -> ReplyFailure(2) else Session_SendPacketPtr;
    log(1,"reply success, clusterId:%d, startSearchKey:%d").
ReplyFailure: Session_SendFmt(*s,"hhqE",0xe, clusterId, startSearchKey, fail);
    log(1,"replay fail, clusterId:%d, startSearchKey:%d, failReason:%d").
```

### 5.6 `RankingDB` common skeleton (applies to all 11 procedures)

```
bool RankingDB__X(int* dbRet, ...):
    tx = Db::AcquireTransaction(dbRet, ...); if(!tx){ *dbRet=1; log("failed to acquire transaction, dbId:1"); return false; }
    tx->bindColUsed=false; SQLSetStmtAttrW(tx->stmt, 0,0,0);             // reset
    if (!Prepare(tx, SQL_TEXT)) { log("failed to prepare sql, query:%s"); goto release; }
    if (!BindParam(tx,1, SQL_PARAM_OUTPUT=4, dbRet, 0,0, SQL_INTEGER=4, SQL_C_SLONG=-16, &ind)) goto bindFail;
    ... per-procedure BindParam calls (§5.7) ...
    ... per-procedure SQLBindCol calls (§5.7) ...
    if (!Execute(tx)) { log("failed to execute stored procedure, dbRetValue:%d", *dbRet); goto release; }
    while ((rc = Fetch(tx)) == 1):                                       // 1=row, 0=no data, -1=error
        clear bound buffers; convert SQL_C_TYPE_TIMESTAMP buffers with sub_0D29A0;
        store row into managers/list;
    if (rc == -1) log("failed to fetch");
    if (rc == 0 && *dbRet == 0) log(1,"sql no data") only in LoadLastAccumulate...;
release: SQLSetStmtAttrW(tx->stmt,0,0,0); Db::ReleaseTransaction(tx); return *dbRet==0;
bindFail: log("[%s], %s; failed to bind sql"); goto release;
```

ODBC type constants observed (numeric values as encoded in the binary):
`SQL_C_SLONG = -16 (0xfffffff0)`, `SQL_C_SSHORT = -15 (0xfffffff1)`,
`SQL_C_SBIGINT = -25 (0xffffffe7)`, `SQL_C_WCHAR = -8 (0xfffffff8)`,
`SQL_C_BIT = -7 (0xfffffff9)`, `SQL_C_TYPE_TIMESTAMP = 93 (0x5d)`;
`SQL_PARAM_OUTPUT = 4`, `SQL_PARAM_INPUT = 1`; SQL types `SQL_INTEGER=4`,
`SQL_SMALLINT=5`, `SQL_BIGINT=-5`, `SQL_WVARCHAR=-9`, `SQL_TIMESTAMP=11`,
`SQL_BIT=-7`. `SQL_SUCCESS=0`, `SQL_SUCCESS_WITH_INFO=1`, `SQL_NO_DATA=2/100`,
`SQL_ERROR=-1` (Db::Fetch maps 0/1→1, 2/100→0, -1→-1).

### 5.7 Stored-procedure parameter and column maps

**LoadActivatedSeason / LoadResultSeason** (`17C40`/`189F0`): no inputs beyond
`?=1` OUTPUT. Twelve bound columns (identical in both):
1 `SQL_C_SLONG` → `int seasonNumber`; 2 `SQL_C_WCHAR`, buffer `0x102` bytes → season name;
3 `SQL_C_SSHORT` → short; 4 `SQL_C_SLONG` → int; 5 `SQL_C_SSHORT` → short;
6 `SQL_C_SBIGINT` → int64; 7/8/9 `SQL_C_TYPE_TIMESTAMP`, 16-byte `SQL_TIMESTAMP_STRUCT` →
`sub_0D29A0` converts to `__time64`; 10 `SQL_C_SSHORT`; 11/12 `SQL_C_TYPE_TIMESTAMP` →
times. For each row: `RankingSeasonManager::AddActivatedSeason` (`17C40`) or
`AddResultSeason` (`189F0`) with the row struct; on failure log `0x83`/`0x104`, else
call `RankingDB::LoadSeasonResultSchedule(dbRet, 1|0, seasonNumber, seasonMgr)`.
Loop ends when schedule load fails or `Fetch` returns no data; `*dbRet!=0` aborts.

**LoadSeasonResultSchedule** (`196E0`): `?=1` OUTPUT, `?=2` INPUT `SQL_C_SLONG`/
`SQL_INTEGER` = 32-bit season number (the `param_3` argument). Columns:
1 `SQL_C_SLONG` seasonNumber; 2 `SQL_C_SSHORT` scheduleNumber; 3 `SQL_C_WCHAR`
buffer `0x102`; 4/5 `SQL_C_TYPE_TIMESTAMP` (16-byte) → times; 6 `SQL_C_SSHORT`;
7 `SQL_C_BIT` (3-byte buffer). Each row → `RankingSeasonManager::AddResultSchedule(
seasonMgr, isActivated(char), &row)`; failure logs
`0x171` with seasonNumber and scheduleNumber. Uses `SQLSetStmtAttrW(stmt,0,0,0)`
before release; note this function does **not** log "failed to execute" with a
`dbRetValue:` argument unless prepare/bind fails (it still logs the format at 0x157).

**LoadLastAccumulateSeasonScoreTaskTime** (`19F40`): `?=1` OUTPUT only. Columns:
1 `SQL_C_TYPE_TIMESTAMP` (16 bytes) → `sub_0D29A0`; 2 `SQL_C_WCHAR` (small buffer).
If converter result `>0` and `*dbRet==0`: `*(longlong*)(taskState+0xb0) = epoch`,
`*(longlong*)(taskState+0xb8) = _time64(NULL)`. One fetch; `SQL_NO_DATA` logs
`[db] [db], sql no data` (level 1).

**LoadSeasonScorePerJob** (`1A370`): `?=1` OUTPUT; `?=2` INPUT `SQL_C_SLONG` = `short* param_2 + 4`
(seasonContentsType); `?=3` INPUT `SQL_C_SLONG` = `g_daemon->+0x728->+0x58`;
`?=4` INPUT `SQL_C_SSHORT` = 16-bit season number. Result columns:
1 `SQL_C_SLONG` seasonNumber; 2 `SQL_C_SBIGINT` playerId; 3 `SQL_C_WCHAR` playerName
(36 wchar); 4 `SQL_C_SBIGINT` accumulatedPrimary; 5 `SQL_C_SBIGINT` accumulatedSecondary;
6 `SQL_C_SSHORT` worldId; 7 `SQL_C_SSHORT` job; 8 `SQL_C_SBIGINT` guildId;
9 `SQL_C_WCHAR` guildName (36 wchar); 10 `SQL_C_SBIGINT` lastModificationLogId;
11 `SQL_C_TYPE_TIMESTAMP` lastModificationTime; 12 `SQL_C_WCHAR` logSummary (408 wchar).
Each row: find/create player via `FUN_9B15C0`/`FUN_9B1880` using `param_4` score manager,
call `RankingBoardManager::InsertScoreForRatingScoreType(...)`, then
`FUN_9B0B70(...)` to write name/world/guild fields. Assert-logs `0x236`/`0x24b` on
failure; `failed to fetch` at `0x227`.

**AccumulateSeasonInterimScore** (`1B350`): `?=1` OUTPUT; `?=2` INPUT
`SQL_C_TYPE_TIMESTAMP` (buffer 16, column size 19) built with `_localtime64_s` from the
`__time64` argument. No result columns. Called from
`AccumulateSeasonInterimScoreJobTimer::HandleEvent` with the timer's `+0x38` base time.

**InsertPlayerRatingScore** (`1B640`) / **InsertRankingScore** (`1BFD0`): OUTPUT `?=1`
int plus 20 INPUTs in this exact order (row: index, C type, SQL type, source). Both
bind the SQL timestamp from `requestTime` via `_localtime64_s`:

| # | rating-job source (`param_2`) | ranking-job source | C type | SQL type |
|---|---|---|---|---|
|1|`&dbRet`|`&dbRet`|`SQL_C_SLONG`|`SQL_INTEGER`|
|2|`+0x08` seasonNumber|`+0x08`|`SQL_C_SLONG`|`SQL_INTEGER`|
|3|`+0x10` requestId|`+0x10`|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|4|timestamp from `+0x3c`|from `+0x40`|`SQL_C_TYPE_TIMESTAMP` (16/19)|`SQL_TIMESTAMP`|
|5|`+0x38` contentsType→i16|`+0x48`→i16|`SQL_C_SSHORT`|`SQL_SMALLINT`|
|6|`+0x3a` scheduleNum→i32|`+0x4a`→i32|`SQL_C_SLONG`|`SQL_INTEGER`|
|7|`+0x18` playerId|`+0x18`|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|8|`+0x3c`→i16|`+0x4c`|`SQL_C_SSHORT`|`SQL_SMALLINT`|
|9|`+0x3e` playerName wchar[33]|`+0x4e`|`SQL_C_WCHAR` colSize 32, buf 0x42|`SQL_WVARCHAR`|
|10|`+0x80` guildId→int64|`+0x28` primaryScore|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|11|`+0x24` ratingScore→int64|`+0x30` primaryScore|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|12|`+0x28` isWin→int64|`+0x38` secondaryScore|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|13|`+0x20` worldId|`+0x20`|`SQL_C_SSHORT`|`SQL_SMALLINT`|
|14|`+0x88` job|`+0x22` insertReason|`SQL_C_SSHORT`|`SQL_SMALLINT`|
|15|`+0x90` job|`+0x90` job|`SQL_C_SBIGINT`|`SQL_BIGINT`|
|16|`+0x98` guildId nullable|`+0xa0`|`SQL_C_WCHAR` colSize 32, buf 0x42 / 0x40|`SQL_WVARCHAR`|
|17|`+0xda` guildName nullable|`+0xe2`|`SQL_C_WCHAR` colSize 0x190/400, buf 0x322/0x320|`SQL_WVARCHAR`|
|18|`+0x400`|`+0x408`|`SQL_C_SBIGINT`|`SQL_BIGINT` (OUTPUT: `ioType=4`)|
|19|`+0x408`|`+0x410`|`SQL_C_SBIGINT`|`SQL_BIGINT` (OUTPUT)|
|20|`+0x410`|`+0x418`|`SQL_C_SBIGINT`|`SQL_BIGINT` (OUTPUT)|
|21|`+0x418` isBlock|`+0x420` isBlock|`SQL_C_BIT`|`SQL_BIT` (OUTPUT)|

Nullable string parameters 16/17 bind a NULL pointer and set the indicator to
`SQL_NULL_DATA = -1` when the first `wchar_t` is 0; otherwise indicator = column-size
(0x42 or 0x190 / 0x40 or 0x320). Note parameters 18-20 are bound with
`InputOutputType=4` (OUTPUT) even though the caller initialized them from job fields —
the stored procedure can write updated accumulated scores back into the job object.

**DeleteBlackList / InsertBlackList**: `?=1` OUTPUT; `?=2` `SQL_C_SBIGINT`/
`SQL_BIGINT` = playerId (rating job `+0x10`, blacklist job `+0x10` cast to wchar ptr for
`InsertBlackList`'s `param_3`); `?=3` `SQL_C_SSHORT`/`SQL_SMALLINT` = playerType from
`+0x18` (`DeleteBlackList`) or the `param_2` low byte (`InsertBlackList`). No result
columns. `dbRet==0` → success.

**RetrieveRankingResultList** (`1CE10`): `?=1` OUTPUT; `?=2` `SQL_C_SBIGINT` = job
`+0x10` playerId; `?=3` `SQL_C_SSHORT` = constant `1` (local `local_118`, never read from
the job — `UNVERIFIED: intended field). Columns: 1 `SQL_C_SBIGINT` → record+0;
2 `SQL_C_SLONG`; 3,4,5,6 `SQL_C_SSHORT`; 7,8 `SQL_C_SLONG`; 9 `SQL_C_TYPE_TIMESTAMP`
→ `sub_0D29A0`; 10,11 `SQL_C_SBIGINT`. Each row builds an 0x38-byte record with
`sub_1E010(...)`, pushes it onto the job's intrusive list at `+0x18`, increments `+0x20`.

**LoadGuildRankingResultList** (`1D710`): `?=1` OUTPUT; `?=2` `SQL_C_SSHORT` = job
`+0xc` clusterId; `?=3` `SQL_C_SLONG` = job `+0x8` worldId; `?=4` `SQL_C_SBIGINT` =
job `+0x10` startSearchKey. Columns: 1 `SQL_C_SBIGINT`; 2 `SQL_C_SLONG`; 3,4,5,6
`SQL_C_SSHORT`; 7 `SQL_C_SLONG`; 8 `SQL_C_TYPE_TIMESTAMP` → time; 9 `SQL_C_SBIGINT`;
10 `SQL_C_SBIGINT`. Same list-insertion pattern (record size 0x38).

### 5.8 Db wrapper details

```
AcquireTransaction(dbRet,...):                 // 327B0, Db id 1
  if (g_dbPool == 0) { log("Invalid DB ID, %d, %p",1,0); return NULL; }
  EnterCriticalSection; pop statement from g_dbPool[1].freeList; LeaveCriticalSection;
  if (pool empty) alloc 0x28-byte DbTransaction (vtable=1, stmt=0, flags=0);
  if (!DbConnection::connect(tx, g_henv=DAT_...0c48, dsn, param_4)) { ReleaseTransaction(tx); return NULL; }
  return tx;

Prepare(tx, sql):  // 32D70
  if (!tx->stmt) log("Not initialized"); else if (tx->prepared) log("Already called");
  rc = SQLPrepareW(tx->stmt, sql, SQL_NTS=-3); return rc==0||rc==1;

BindParam(tx, idx, ioType, ptr, bufLen, colSize, sqlType, cType, indicator): // 32E20
  rc = SQLBindParameter(tx->stmt, idx, ioType, cType, sqlType, colSize, 0, ptr, bufLen, indicator);
  return rc==0||rc==1;   // else log SQLBindParameter(...)

SQLBindCol is called directly (no wrapper) with (stmt, col, cType, buffer, bufferLen, indicator);
  success = rc==0||rc==1; failures log "SQLBindCol(%d, %d, %d, %p, %p)".

Execute(tx): rc=SQLExecute(); return rc==0||rc==1; else log "SQLExecute()".
Fetch(tx):    rc=SQLFetch(); if rc==-1 log "SQLFetch()" and return -1;
              if rc==1 log "SQLFetch()" and return 1;
              if rc==0 return 1; else return 0;       // SQL_NO_DATA
ReleaseTransaction(tx): // 28D0
  EnterCriticalSection(pool->cs); SQLFreeStmt(stmt, SQL_CLOSE=0);
  if (tx->colsBound) SQLFreeStmt(stmt, SQL_UNBIND=2), flag=0;
  if (tx->paramReset) SQLFreeStmt(stmt, SQL_RESET_PARAMS=3), flag=0;
  push tx onto pool->freeList; LeaveCriticalSection;
```

## 6. Constants, enums, result codes, strings

See §4.2 for fail reasons and §4.3/4.4 for SQL and log strings. Additional constants:

* `dbId` = **1** in every `RankingDB` error log (verified in assembly at
  `1B640/1BFD0/1C900/1CB80/1CE10/1D710/17C40/189F0/196E0/19F40/1A370/1B350`).
* `SQL_NTS = -3` (`SQLPrepareW` length). `SQL_NULL_DATA = -1`. `SQL_CLOSE=0`,
  `SQL_UNBIND=2`, `SQL_RESET_PARAMS=3`. ODBC env handle OV_ODBC3=3.
* Timestamps are `SQL_TIMESTAMP_STRUCT` (16 bytes), converted to epoch with
  `sub_329A0` (`tm_year = short - 0x76c`, `tm_mon = month - 1`, `_mktime64`).
* Player-name buffers: 0x21 wchar (0x42 bytes); guild-name buffers 0x21 wchar in the
  rating job and 0x40/0x190 wchar in the ranking job; logSummary 0x191 wchar.
* `SQL_C_TYPE_TIMESTAMP` column-size for parameters is 0x10 with buffer length 0x13.
* Default score triple used for "not rankable" comparisons is at globals
  `DAT_7ff6bfa41008 / +0x10 / +0x18`.
* `[job context]` is the literal log tag for **all** JobContext logs; the "packet-pump"
  tag is `[packet-pump]` and uses event id `0x80`.

## 7. Interfaces used from / provided to other subsystems

* **From packet handlers**: jobs are stack-allocated with vtable, `Initialize()` from
  incoming `Packet`, `verifyParameter(&fail)`, `handleJob(&fail, session, ctx)`, then
  `ReplySuccess`/`ReplyFailure`. Game-side jobs also bump/reset a global counter
  `DAT_7ff6bfa40c00` around `InsertPlayerRatingScoreJob`/`InsertRankingScoreJob`.
* **To network peers**: `Session_SendFmt` (game channel: cmds 0x10/0x11/0x13/0x14)
  and `Session_SendPacketPtr` (guild list cmd 2); manage channel reply helpers use
  `Session_SendFmt` with cmds 5/6/8/9.
* **To ranking/season managers**: `RankingSeasonManager::AddActivatedSeason`,
  `AddResultSeason`, `AddResultSchedule`, season lookup `sub_0C1950/0C20E0/0C2200`,
  activated-season list `sub_0C17D0`; `RankingBoardManager::DeleteScore`,
  `InsertScoreForRatingScoreType`, `UpdateScoreForRatingScoreType`;
  `PlayerManager` helpers `sub_0B15C0` (find), `sub_0B1880` (add), `sub_0B0E70`
  (get score triple), `sub_0B0AD0`/`sub_0B0B70` (set player fields).
* **To timers**: `AccumulateSeasonInterimScoreJobTimer::HandleEvent` calls
  `RankingDB::AccumulateSeasonInterimScore` then reschedules with
  `FUN_7ff6bf9d8680(timer, interval*1000, this)`; interval from
  `g_daemon->+0x728->+0x74`.
* **ThreadFreePacketPump**: `FUN_7ff6bf9a1fd0(iocp, session, packet, cmd,
  channel->+0x58, channel->+0x50 handler table, channel->+0x60 fragment table)`
  posts a completion with `PostQueuedCompletionStatus(iocp, 0, pumpItem, NULL)` and
  event id 0x80; fallback calls handler inline. Execute path logs
  `[packet-pump], handle start/end, %I64u, session:0x%016I64X, command:%d`.

## 8. Open questions / UNVERIFIED

* `UNVERIFIED: mapping of `requestTime` vs `playerType` between the decompose format
  and the long log format strings` — Ghidra's register tracking in the log calls
  conflicts with the decompose order; the SQL binding addresses (assembly) are
  authoritative and were used in §3/§5.
* `UNVERIFIED: exact semantics of `+0x88`, `+0x90`, `+0x400` in the two insert jobs`
  — they are clearly "job selector" / "job id" / extra accumulated score, but the
  names in the log strings ("job", "playerType", "accumulated...") do not line up 1:1.
* `UNVERIFIED: stored-procedure parameter names and dbRetValue meanings` — only
  `0` (success) and `2` (special) are observable.
* `UNVERIFIED: exact vtable slot→function map for the job classes` — `.rdata`
  vtable addresses were not resolved by `showfn.py`.
* `UNVERIFIED: how RetrieveRankingResultListJob is instantiated` — no direct call to
  its `verifyParameter` (0A920) was found; `sub_0AB80` is referenced from RVA `065A6`
  only. It is likely invoked through a vtable from `InfoGatePacketHandler`.
* `UNVERIFIED: the third parameter of `usp_RetrieveRankingResultList` is a literal 1`
  in the assembly; it may be a "ranking board kind" constant rather than a job field.
* `UNVERIFIED: some SQLBindCol buffer lengths for columns 2/3/4/5 of
  LoadActivatedSeason/LoadResultSeason` were taken from the inlined assembly
  (`0x102`, `0`, etc.) and should be checked against a live ODBC trace.
* `UNVERIFIED: RetrieveRankingResultListJob reply command id` — built by a helper that
  composes a packet whose cmd is set outside `JobContext.cpp.c`.

## 9. Reconstruction checklist

1. Define job structs with exactly the offsets in §3; use fixed-size `wchar_t` arrays.
2. Implement `Initialize` with the exact format strings in §5.2/§5.3/§5.4/§5.5;
   reject null packet and failed decompose with the same logs.
3. Implement `verifyParameter` with the exact signed/unsigned ranges (`<1 || >9`,
   `<1 || >2`, `<1 || >10`, `>1` for isWin) and fail code 6.
4. Implement `handleJob` with the check order in §5: board manager → season manager →
   expired season → DB call → blocked player → player-type mapping → score lookup →
   rankability → player add → insert/update → counter increment.
5. Bind every SQL parameter in the exact order/type of §5.7; remember `?=1` is an
   OUTPUT int and SP parameters 18-20 of the insert calls are OUTPUT too.
6. Convert timestamp columns with the `tm`-based helper before storing into managers.
7. Store `ranking`/`rankingPerJob` from the board-manager call into the job and echo
   them in the success reply; send the failure command with the exact `failReason`.
8. Emit the log strings verbatim (§4.4), with tag `L"job context"` / `L"db"` and the
   correct source line numbers.
9. Use the `Db` transaction API (acquire/prepare/bind/execute/fetch/release) with
   DB id 1 and return conventions from §5.8; treat `Fetch` -1/0/1 as error/no-data/row.
10. Keep the guild/ranking list record layout (7 qwords) and the intrusive list
    insertion via `sub_1E010` so that `sub_0AB80`/`sub_0FD20` can iterate it.
