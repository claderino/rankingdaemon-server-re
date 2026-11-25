# REPORT ranking core and daemon orchestration

Scope: `RankingDaemon.cpp`, `RankingBoardManager.cpp`, `RankingSeason.cpp`, `RankingList.cpp`,
`PlayerManager.cpp`, `SkipListEx.cpp`, `SkipListExNode.cpp`, `SkipListExManager.cpp`,
`SkipListExNodePool.cpp`, `AccumulateSeasonInterimScoreJobTimer.cpp`.
All RVAs are relative to image base `0x7ff6bf9a0000` (packed `0.0.210.92`, MSVC 2010, x64).
`g_daemon` = `DAT_7ff6bfa40b68`; `g_config` is at `g_daemon+0x728`; the "platform" globals
`DAT_7ff6bfa405a0` (memory mgr) and `DAT_7ff6bfa40598` (secondary allocator) are used for all
allocations. `DAT_7ff6bfa40b70` = global daemon base object (holds process start tick at `+0x38`
and network config at `+0x20`). Cross-references to other reports: `REPORT_datareader.md`
(reward-group XML), `REPORT_channels.md` (wire packets), `REPORT_jobs_db.md` (jobs + SQL),
`REPORT_infogate.md` (infogate replies), `REPORT_crypto.md` (config key table).
Read-only live evidence used: `D:\service\RankingDaemon\bin\rankingd.config.xml` and logs in
`D:\log\RankingDaemon\` (most recently `rankingd(20261124-070029,21992)20261124-07.log`;
also a 2023 log with an active season). Nothing on `D:\` was written, started or stopped.

## 1. Summary

The daemon is a single `RankingDaemon` object held in the global `g_daemon`. Its `initialize()`
builds the performance counter (`ranking_<pid>`), the DB, the `DataManager` (reward-group XML),
the player hash table, one `RankingBoardManager` with 9 `SRWLOCK`s and up to 10 boards (one
`SkipListExManager` per active `seasonContentsType`), and the ranking-list-manager lock.
`initNetwork()` registers three ports (manage=1, world/game=2, infogate=3) in the order
manage → infogate → game; `openListenPort()` later opens them in the order manage → infogate →
game. `onStart()` loads all data from the DB, opens the ports and starts the 1-second housekeeping
timer, then sets `g_daemon+0x800 = 1` ("Ready").

The in-memory ranking board is a **doubly linked skip list** (`SkipListEx`) with a **3×u64
unsigned key** `{k0,k1,k2}` compared lexicographically **ascending**; descending score is obtained
by how callers encode the score, not by reversing the comparison. Each player record is inserted
into the same node twice: into board 0 (global ranking) and into board `mapJob(job)` (per-job).
Node storage is pre-allocated in a pool with a geometric level distribution; when a board is full
(`max-ranking-count`) a new node displaces the tail only if its key sorts **before** the tail's.
The board offers `Insert/Remove/Update/Search/LookUp(rank N)/FindRanker`, with `span[]` arrays used
to convert between ranks and node pointers.

Seasons are kept in three std::map/set structures inside a `RankingSeasonManager` (a
`CRITICAL_SECTION[4]`-plus-vectors object) passed as the lock at `g_daemon+0x818`. Two maps
(activated seasons keyed by `rankingSeasonNumber`, result seasons keyed likewise) each hold
`RankingSeasonInfo` (0x168 bytes), each carrying a vector of `RankingSeasonResultScheduleInfo`
(0x120 bytes) at `+0x148..+0x158`, from which `reward-group-id` is selected by determine-time.
A `std::set<i64>` at `+0xc0/+0xc8` holds pending accumulate-task base times (unix seconds).

Two periodic timers drive the daemon: `AccumulateSeasonInterimScoreJobTimer` (aligned to the
`accumulate-season-interim-score-period`, default 600 s; calls
`usp_AccumulateSeasonInterimScore`) and `RankingListMaker` (1 s, then
`ranking-list-update-period` = 600000 ms; calls `RankingBoardManager::FetchRankingList`, which
composes per-contents/per-job packets and broadcasts them to infogates).

## 2. Functions

### 2.1 RankingDaemon.cpp (RVA 0x15310–0x17BF0)

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| `0x15310` | `bool CooldownJob::HandleEvent(void*)` | cooldown watchdog; re-arms timer or forces shutdown state 8 |
| `0x15490` | `bool RankingDaemon::startCooldown(int period)` | starts cooldown (period=5000 ms, duration=5000 ms) |
| `0x15570` | `PerfCountersCtor(void*)` | vtable `0xA010A0`, ref=1 |
| `0x155B0` | `RankingDaemon::RankingDaemon(int, wchar_t**, ...)` | allocates object (229 qwords), sets `g_daemon`, calls base ctor `0xC8C80` |
| `0x156D0` | `RankingDaemon::~RankingDaemon()` | delegates to `0x156F0` |
| `0x156F0` | `void RankingDaemon::Release()` | releases 25 perf counters, timer object, closes handle, resets `g_daemon` |
| `0x157F0` | `void RankingDaemon::ShowVersion()` | `--version`: five `wprintf` lines (see §4) |
| `0x15920` | `void RankingDaemon::FailedEventObjectHandler(EventObject*)` | logs unknown event ids (id 3 and 5 are expected) |
| `0x15A00` | `void RankingDaemon::createPerfCounters()` | registers 10 global counters `0xA0B80..0xA0F00` with perf mgr at `+0x848` |
| `0x15BC0` | `bool RankingDaemon::initLog(...)` | loads config, sets log dir, builds media, validates `+0x30`/`+0x50` |
| `0x15E10` | `bool RankingDaemon::initialize()` | cert file, perf counter `ranking_%d`, DB init, DataManager, world-id check, managers |
| `0x164B0` | `bool RankingDaemon::initNetwork()` | `Network::Initialize`, port setup 1/3/2, game/infogate lists |
| `0x16AB0` | `bool RankingDaemon::onStart()` | `loadAllDataFromDB` → `openListenPort` → `startTimer` → Ready |
| `0x16B30` | `bool RankingDaemon::loadAllDataFromDB()` | result/activated seasons, resume, timers, board init, season score load |
| `0x170E0` | `bool RankingDaemon::openListenPort()` | opens ports 1, 3, 2 |
| `0x17290` | `bool RankingDaemon::startTimer()` | adds 1-second housekeeping timer |
| `0x17350` | `void RankingDaemon::shutdown()` | closes ports 2/3/1, releases board/season/player/channel/timer/perf objects |
| `0x176C0` | `bool RankingDaemon::reload(int argc)` | argc=1: reload game-list + infogate-list |
| `0x17980` | `bool RankingDaemon::cooldown()` | clears Ready flag, starts cooldown job (5000 ms) |
| `0x17AA0` | `bool BuildPacket(...)` | constructs `PacketUtil` request from vtable `0xA2C570` |
| `0x17BC0` | `void FormatWide(wchar_t*, size_t, wchar_t*, ...)` | `vswprintf_s` wrapper (0x100) |
| `0x17BF0` | `void ClearStmt(StmtHandle*)` | `SQLSetStmtAttrW`, `sub_D28D0`, zero handle |

### 2.2 RankingBoardManager.cpp (RVA 0x12850–0x15290)

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| `0x12850` | `bool RankingBoardManager::Initialize(u8 count, InitData*)` | validates 1..9 contents types, creates one `SkipListExManager` per board |
| `0x12CE0` | `bool InsertScoreForRatingScoreType(player, contentsType, playerType, playerId, job, scoreTriple, outRank, outRankPerJob, outScores)` | insert one player into boards 0 and mapJob(job) |
| `0x132B0` | `bool UpdateScoreForRatingScoreType(player, contentsType, oldKey, newKey, ...)` | remove old key, insert new key, update player record + log summary |
| `0x13BB0` | `bool GetRankingWithTopRanker(Info*)` | search rank, reward-group lookup, fetch top ranker, fill name/reward |
| `0x14280` | `bool GetRankingLogSummary(Info*)` | LookUp for ranker name + `bestRecord` string |
| `0x14720` | `bool FetchRankingList()` | gather all board contents into 0xC0-byte records, call list maker, free |
| `0x14B30` | `ContentsRankingListInfo* allocContentsRankingListInfo(int, void*)` | allocate `count*0xC0` plus `count*(maxIndex+1)` 32000-byte buffers |
| `0x14D20` | `void freeContentsRankingListInfo(int, void*)` | release buffers + array (asserts on mismatch) |
| `0x14E90` | `int GetMaxIndexForContents(u8 contentsType)` | 1,3,4,5,6,7,9→9; 8→2; else 0 |
| `0x14EF0` | `int MapJobToBoardIndex(short job)` | 1→1,2→2,3→3,4→0,5→4,6→5,7→6,8→7,9→8,10→9, else 0 |
| `0x14F80` | `bool DeleteScore(player, contentsType, oldKey)` | remove old key from both boards, zero player score |
| `0x15220` | `void CloseHandleIfSet(HANDLE*)` | cleanup helper |
| `0x15290` | `RefCntObjectCtor` | vtable `0xA1EC98`, ref handling |

### 2.3 RankingSeason.cpp (RVA 0x1FBF0–0x236D0)

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| `0x1FBF0` | `int RankingSeasonManager::AddActivatedSeason(CRITICAL_SECTION*, SeasonInfo*)` | insert activated season; return 0 ok /1 alloc /2 null /3 duplicate |
| `0x20640` | `int RankingSeasonManager::AddResultSeason(CRITICAL_SECTION*, SeasonInfo*)` | insert result season (same result codes) |
| `0x20DD0` | `int RankingSeasonManager::AddResultSchedule(CRITICAL_SECTION*, bool isActivated, ResultScheduleInfo*)` | insert 0x120-byte schedule into season's vector |
| `0x212C0` | `bool RankingSeasonManager::FetchCurrentSeasonContentsList(lock, Packet*)` | compose `hCcc;` with `(contentsType, listIndex)` pairs; logs "packet compose fail" |
| `0x21690` | `u16 RankingSeasonManager::GetRewardGroupId(lock, ranking)` | find season by rank, first schedule with `now < determineTime`, read `u16` at `+0x118` |
| `0x217D0` | `bool GetActivatedSeasonContentsList(lock, u8* count, void* out)` | fill 0xC-byte records `{u16 type, int seasonNumber, u8 contentsType}` (max 10) |
| `0x21950` | `SeasonInfo* FindSeasonEither(lock, int seasonNumber)` | search activated then result map |
| `0x21A30` | `bool ComposeSeasonsForHello(lock, Packet*)` | two repeat blocks: season/schedules valid at `now`, uses packet helper indices 6/7 |
| `0x21E00` | `int FindSeasonIndexByNumber(lock, short)` | find activated season by number; return int at season+0x1c |
| `0x21F00` | `void RankingSeasonManager::pushTaskBaseTime(lock, i64 taskTime)` | insert into `std::set<i64>` at `+0xC0`; logs `taskBaseTime:0x%I64X` |
| `0x22010` | `bool RankingSeasonManager::ResumeAccumulateSeasonScore(lock, db*, session, ctx)` | replay pending task times via DB, recurse until set empty |
| `0x220E0` | `bool IsSeasonExpiredForTime(lock, seasonNumber)` | returns `now > season.resultExpirationTime(+0x120)` |
| `0x22200` | `bool IsSeasonRankableAtRequestTime(lock, seasonNumber, requestTime)` | `now <= expiration(+0x120) && season.endTime(+0x110) <= requestTime` |
| `0x22330` | `int RankingSeasonManager::checkLastAccumulateSeasonScoreTask(lock, db*, session, ctx)` | loads last task time from DB, queues schedules in `(last, loaded]` window |
| `0x224F0..0x233A0` | STL set/vector helpers | red-black tree insert/erase, vector growth, set insert/erase |
| `0x23650`, `0x236D0` | set/map compare helpers | `<`/`<=` comparators |

### 2.4 SkipListEx / Node / Manager / NodePool

| RVA | Module | Inferred C++ signature | Purpose |
|---|---|---|---|
| `0x23750` | SkipListEx | `bool SkipListEx::Init()` | validate node pool, index 0..10, alloc head node at level 15 |
| `0x24080` | SkipListEx | `bool RemoveNode(Node*)` | unlink from all levels, decrement size/level, fix spans |
| `0x24600` | SkipListEx | `Node* FindRanker(int rank)` | 1-based rank → node via spans; validates 1..size |
| `0x246E0` | SkipListEx | `Node* GetTail()` | tail at `+0x20`, verifies its fwd is NULL |
| `0x26090` | SkipListEx | `Node* completeSearchNode(Manager*, key*, value, index)` | SearchNode on list[index] then list[0], logs error codes |
| `0x23820` | SkipListExNode | `bool InsertNode(this, Node*, outRank*)` | predecessor search, duplicate check, link at all levels, set spans, update tail/size |
| `0x24820` | SkipListExNode | `Node* SearchNode(this, key*, outRank*)` | predecessor search, exact 3-key match, 1-based rank |
| `0x24A90` | SkipListExNode | `Node* FindRankerBySpan(this, rank)` | rank walk using span[] |
| `0x26220` | SkipListExNode | `void completeRemoveNode(Manager*, Node*, bool toPool)` | remove from both lists, optionally deallocate |
| `0x26350/0x263E0` | SkipListExNode | `int GetSpan(L,t)`, `bool SetSpan(L,t,v)` | guarded span access; `skipListType` must be <2 |
| `0x264A0/0x26530` | SkipListExNode | `Node* GetFwdNode(L,t)`, `bool SetFwdNode(L,t,p)` | guarded forward-pointer access |
| `0x265C0/0x26650` | SkipListExNode | `Node* GetBwdNode(L,t)`, `bool SetBwdNode(L,t,p)` | guarded backward-pointer access |
| `0x266E0..0x26E60` | SkipListExNode | 16 ctors `Node(level 0..15)` | vtable `0xA259E0`, set level and inline array pointers |
| `0x26EE0` | SkipListExNode (pool part) | `bool NodePool::Init(Cfg*)` | validate params, compute geometric level counts, pre-allocate nodes |
| `0x27DA0` | SkipListExNode (pool part) | `Node* NodePool::AllocNode(u8 level)` | pop free list or allocate `0x78+0x28*level` bytes |
| `0x24D40` | SkipListExManager | `bool SkipListExManager::Init(Cfg*)` | alloc node pool (0x150), `maxIndex+1` skip lists (0x30 each) |
| `0x24FD0` | SkipListExManager | `bool Insert(key*, outRank*)` | dual-list insert (0 then index) |
| `0x25240` | SkipListExManager | `bool Remove(key*)` | dual-list remove + pool free |
| `0x25370` | SkipListExManager | `bool Update(oldKey*, newKey*, outRank*)` | remove old (no free), insert new, copy key into node |
| `0x256E0` | SkipListExManager | `bool Search(key*, outRank*)` | dual-list search |
| `0x25950` | SkipListExManager | `bool LookUp(args*, NodeInfo* out, int* count)` | read `count` nodes starting at rank `startRank` from list `index` |
| `0x25B90` | SkipListExManager | `bool isInitialized()` | validates cfg 0..15/0..100/>=1/1..10, pool and all lists non-null |
| `0x25CD0` | SkipListExManager | `Node* CreateNode(key*, value, index)` | `rand()`-based random level, sets 3 keys/value/index |
| `0x25D90` | SkipListExManager | `bool insertNode(index, node, outRank*)` | full-board tail eviction, then `InsertNode` |
| `0x282C0` | SkipListExNodePool | `bool Deallocate(Node*)` | zero key/span, push onto per-level free list, bump counters |
| `0x283F0` | SkipListExNodePool | `NodePoolCtor` | vtable `0xA29860` |

### 2.5 RankingList.cpp, PlayerManager.cpp, timer

| RVA | Module | Inferred C++ signature | Purpose |
|---|---|---|---|
| `0x1ED40` | RankingList | `bool RankingListMaker::HandleEvent()` | `FetchRankingList`, duration/interval log, re-arm timer |
| `0x1EEA0..0x1FBA0` | RankingList | STL `std::map` helpers + two `CRITICAL_SECTION`s | internal list-manager storage |
| `0x1E720` | RankingDB.cpp but source `RankingList.cpp` | `bool RankingListMaker::Make(lock, count, Info*)` | build per-(contents,index) packets, swap map, broadcast infogates |
| `0x1E3F0` | RankingDB.cpp but source `RankingList.cpp` | `bool ComposeOneList(packet, contentsType, index, outputs, has, counts)` | compose wire block with `hiccqCicshqsqqq;`-style helpers |
| `0x109C0` | PlayerManager | `~PlayerManager()` | release 10 buckets, ref-count assert |
| `0x10AD0` | PlayerManager | `bool SetScore(player, contentsType, 3×u64, requestTime)` | store 3 scores at `+0xF0+ct*0x18`, time at `+0x1E0+ct*8` |
| `0x10B70` | PlayerManager | `void UpdateInfo(player, contentsType, logId, name, job, guild, summary, logSummary)` | update metadata if logId newer |
| `0x10D80` | PlayerManager | `bool SetBestRecord(player, contentsType, wchar*)` | copy 0x191 wchar into `+0x230+ct*8` |
| `0x10E70` | PlayerManager | `bool GetScore(player, contentsType, u64[3])` | guarded copy |
| `0x10FB0` | PlayerManager | `bool GetBestRecord(player, contentsType, wchar*)` | guarded copy (used by `GetRankingLogSummary`) |
| `0x110F0` | PlayerManager | `bool PlayerManager::Initialize(int hashCount)` | allocate 3 vectors of `hashCount` entries |
| `0x11360` | PlayerManager | `void PlayerManager::Release()` | clear buckets/vectors |
| `0x115C0` | PlayerManager | `Player* FindPlayer(this, playerType, u64 playerId, out)` | `playerId % hashCount`, red-black tree lookup |
| `0x11880` | PlayerManager | `Player* AddPlayer(this, playerType, contentsType, info, out)` | allocate 0x280-byte record, fill fields, insert in per-type bucket |
| `0x12680` | PlayerManager | `u64 GetPlayerId(player)` | `+0x48` under lock |
| `0x12760` | PlayerManager | `u8 GetPlayerType(player)` | `+0x40` under lock |
| `0x2910` | AccumulateTimer | `bool AccumulateSeasonInterimScoreJobTimer::HandleEvent()` | call DB SP, align next task time, re-arm |
| `0x2B70`, `0x2B90`, `0x2C40` | AccumulateTimer | timer dtor, datareader log callback wrapper, level map | levels 0→2,1→1,2→0 |

## 3. Data structures

### 3.1 `RankingDaemon` (global `g_daemon`)

| Off | Type | Meaning |
|---|---|---|
| `+0x000` | vptr | `0xA1ECA0` (runtime), `0xA2A710` (released) |
| `+0x718` | `TimerManager*` | `DAT_...40b70+0x718`, used by `AddTimer` (`0xD8680`) |
| `+0x728` | `DaemonConfig*` | config object; see §3.2 |
| `+0x730` | `u16` | cached service world id (`config+0x50`) |
| `+0x740` | `void*` | manage port object (vtable `0xA1ED58`) |
| `+0x748` | `GameChannelMgr*` (= `+0x808`) | game session manager |
| `+0x750` | `InfoGateChannelMgr*` (= `+0x810`) | infogate session manager |
| `+0x800` | `bool` | **service-available flag**; 1 on `onStart`, 0 on `cooldown` |
| `+0x808` | `GameChannelMgr*` | created by `0xA3780`, packet handlers `0xA3F290`, cmd offset 0 |
| `+0x810` | `InfoGateChannelMgr*` | created by `0xA6FA0`, handlers `0xA3F230`, cmd offset 0 |
| `+0x818` | `CRITICAL_SECTION*` | ranking season manager (`RankingSeasonManager`) |
| `+0x820` | `PlayerManager*` | 0x38-byte vector-based hash manager |
| `+0x828` | `RankingBoardManager*` | 9 SRWLOCKs + board array at `+0x48` |
| `+0x830` | timer object* | `RankingListMaker`, vtable `0xA1EC00` |
| `+0x838` | timer object* | `AccumulateSeasonInterimScoreJobTimer`, vtable `0xA1EC50` |
| `+0x840` | `SRWLOCK*` | ranking-list-manager lock (guards map of composed packets) |
| `+0x848` | perf counter object* | 10 named counters; counter name `ranking_<pid>` |
| `+0x850` | log media object* | `LogMedia` (0x508 bytes) |

Global `g_cooldown = DAT_7ff6bfa40b60`: `+0x38` running flag, `+0x3c` period (5000 ms),
`+0x40` deadline (`GetTickCount64()`-based), `+0x48` duration (5000).
Global `DAT_7ff6bfa40b70 = g_platform`: `+0x20` daemon state (1=stopping,2=?,7/8=shutdown → timers
skip work), `+0x38` process-start tick, `+0x718` timer manager.
Global perf counters `0xA0B80,0xA0BC0,0xA0C00,0xA0C40,0xA0DC0,0xA0E00,0xA0E40,0xA0E80,0xA0EC0,0xA0F00`
are incremented by board insert/update/delete, reward lookup, etc.

### 3.2 Config (`DaemonConfig`, at `g_daemon+0x728`)

Option table (RVA `0x9F768`, entries of 5 qwords: name, type, default, comment, struct offset):
types 1=int, 2=i64, 3=float, 5=IP, 6/7/8=path/string. Numeric defaults are the int table at
`0x698E8..0x6991C`.

| Off | Key | Type | Default | Shipped value | Valid range (from use) |
|---|---|---|---|---|---|
| `+0x08` | root-path | string | – | `D:\Service\RankingDaemon\` | required |
| `+0x10` | cert-file | string | – | `D:\service\DBConfig\RankingDaemon.cfg` | required (used by DB init) |
| `+0x18` | data-path | string | – | `D:\service\RankingDaemon\data\` | required |
| `+0x20` | log-path | string | – | `D:\log\RankingDaemon\` | required |
| `+0x28` | config-path | string | – | `D:\Service\RankingDaemon\config\` | required |
| `+0x30` | worker-thread | int | 0 | 0 | >=0 (0=auto) |
| `+0x34` | max-world | int | 100 | 3000 | >0 |
| `+0x38` | dump-type | int | 1 | 2 | 0..2 |
| `+0x40` | timer-interval | int | 1000 | 1000 | >0 |
| `+0x44` | world-listen-port | u16 | 12510 | 22501 | 1..65535 |
| `+0x48` | infogate-listen-port | u16 | 12520 | 22502 | 1..65535 |
| `+0x4c` | manage-listen-port | u16 | 32510 | 32500 | 1..65535 |
| `+0x50` | service-world-id | u16 | 11050 | 10090 | **must be != 0** (else `invalid config world id`) |
| `+0x54` | max-ranking-list-count-per-contents | int | 10 | 10 | >0 |
| `+0x58` | max-ranking-count | int | 100000 | 100000 | >=1; used as skip-list board capacity (`maxNodeCount`) |
| `+0x5c` | max-search-count-one-time | int | 1000 | 1000 | >0 |
| `+0x60` | skip-list-ex-max-level | int | 15 | 11 | 0..15 validated (nodes exist for all 16 levels) |
| `+0x64` | skip-list-ex-prob | int | 36 | 36 | 0..100 validated |
| `+0x68` | skip-list-ex-max-node-count | int | 100000 | 100000 | >=1 validated |
| `+0x6c` | pc-list-hash-count | int | 10 | 10 | >0 (PlayerManager::Initialize) |
| `+0x70` | ranking-list-update-period | int | 600000 | 600000 | >0 (timer, ms) |
| `+0x74` | accumulate-season-interim-score-period | int | 600 | 600 | >0 (timer, seconds) |

`timer-max-time` (default 30 s) is logged by the config dumper but no daemon-side field was
isolated for it.

`max-ranking-count` is used as the skip-list `maxNodeCount` (board capacity). The `maxIndex`
field checked as 1..10 in `SkipListExManager::Init` is **hard-coded** to 9 (or 2 for contents
type 8) by `loadAllDataFromDB`; `config->maxRankingListCountPerContents (+0x54) = 10` is
logically the same count but no direct consumer was isolated (see open question 4).

### 3.3 `RankingSeasonInfo` (0x168 bytes; alloc site `0x1FBF0` line 0x58)

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | `int` | rankingSeasonNumber |
| `+0x04` | `wchar_t[0x81]` | rankingSeasonName (`wcsncpy(...,0x81)`) |
| `+0x106` | `u16` | seasonContentsScheduleNumber (also used as the season "contents type" in lists) |
| `+0x108` | `int` | seasonContentsType (read as `puVar3[0x42]`) |
| `+0x10C` | `u16` | playerType |
| `+0x110` | `i64` | rankingMinimumPrimaryScore (`%I64d`) |
| `+0x118` | `__time64` | startTime |
| `+0x120` | `__time64` | endTime |
| `+0x128` | `__time64` | resultExpirationTime |
| `+0x130` | `u16` | seasonState |
| `+0x138` | `__time64` | seasonStateModificationTime |
| `+0x140` | `__time64` | registrationTime |
| `+0x148` | `vector<ResultScheduleInfo*>` begin | schedule list (`+0x148/+0x150/+0x158`) |
| `+0x160` | (unused/zeroed) | – |

Note: `+0x118` also read as `u16` `rewardGroupId` on **schedule** objects, not on season objects.

### 3.4 `RankingSeasonResultScheduleInfo` (0x120 bytes; alloc at `0x20DD0`)

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | `int` | rankingSeasonNumber |
| `+0x04` | `int` | rankingResultScheduleNumber |
| `+0x06` | `wchar_t[]` | scheduelName [sic] |
| `+0x108` | `__time64` | rankingResultDetermineTime |
| `+0x110` | `__time64` | rankingResultExpirationTime |
| `+0x118` | `u16` | rankingResultRewardGroupId |
| `+0x11A` | `bool` | isFinalityResult |

### 3.5 `RankingSeasonManager` (the `CRITICAL_SECTION*` passed to season functions)

| Off | Type | Meaning |
|---|---|---|
| `+0x00..+0x27` | `CRITICAL_SECTION` | lock for activated seasons (map keyed by `int` seasonNumber; node+0x1c = index) |
| `+0x28..+0x4F` | `CRITICAL_SECTION` | lock for result seasons |
| `+0x50..+0xBF` | map/set + vector storage | activated + result maps (`param_1+2` tree root at `+0x50`, node `+0x1c/+0x21` flags) |
| `+0xC0..+0xCF` | `std::set<i64>` | pending task base times (begin/end/node-count) |
| `+0xD0..+0xFF` | (map storage) | – |
| `+0x100` | `i64` | last accumulate task time (loaded from DB) |
| `+0x108` | `i64` | loaded boundary time for task replay |

### 3.6 `RankingBoardManager` (at `g_daemon+0x828`, allocated 0x68+ bytes)

| Off | Type | Meaning |
|---|---|---|
| `+0x00..+0x47` | `SRWLOCK[9]` | one lock per active seasonContentsType (1..9; index = contentsType-1) |
| `+0x48` | `SkipListExManager**` | board array, indexed by `contentsType-1`; allocated by `Initialize` |
| `+0x50` | (unused) | – |

`SkipListExManager*` (0x78 bytes): `+0x00` u8 maxLevel, `+0x04` int prob, `+0x08` int
maxNodeCount, `+0x0c` int maxIndex, `+0x10..+0x67` array of `maxIndex+1` `SkipListEx*`,
`+0x68` `NodePool*`, `+0x70` int error code.

`SkipListEx*` (0x30 bytes): `+0x00` `NodePool*`, `+0x08` int skipListIndex, `+0x0c` u32
skipListType (= `(index != 0)`), `+0x10` int size, `+0x14` i8 currentLevel, `+0x18` head node,
`+0x20` tail node, `+0x24` padding, `+0x28` int error code.

`SkipListExNode` (size `0x78 + 0x28*level`; ctors `0x266E0..0x26E60`):

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | vptr | `0xA259E0` |
| `+0x08` | i8 | node level (0..15) |
| `+0x10` | `int*` | span array, `span[type]` at `(((level+1)*type + t)*4)` |
| `+0x18` | `Node**` | forward array, index `(((level+1)*type + t)*8)` |
| `+0x20` | `Node**` | backward array, same indexing |
| `+0x28` | u64 | key[0] (primary score component) |
| `+0x30` | u64 | key[1] |
| `+0x38` | u64 | key[2] |
| `+0x40` | `void*` | value (player pointer) |
| `+0x48` | `int` | board index (0..maxIndex) |
| `+0x50` | inline arrays | `span[2*(level+1)]`, `fwd[2*(level+1)]`, `bwd[2*(level+1)]` |

The "type" half selects which board family the node belongs to: list index 0 uses type 0,
indices 1..N use type 1 (`(uint)(index != 0)`); the arrays are therefore allocated with
`2*(level+1)` entries. Node sizes by level: 0x78,0xA0,0xC8,0xF0,0x118,0x140,0x168,0x190,
0x1B8,0x1E0,0x208,0x230,0x258,0x280,0x2A8,0x2D0.

`NodePool` (0x150 bytes): `+0x00` u8 maxLevel, `+0x04` int prob, `+0x08` int maxNodeCount,
`+0x0c` int maxIndex, `+0x10..+0x4F` int level counts, `+0x50..+0x8F` int allocated counters,
`+0x90..+0xCF` int free counters, `+0xd0..+0x14F` 16 per-level free-list heads.

### 3.7 `Player` (0x280 bytes, alloc `0x11880`)

| Off | Type | Meaning |
|---|---|---|
| `+0x08` | u8 | playerType |
| `+0x18` | CRITICAL_SECTION | per-player lock (managed by PlayerManager) |
| `+0x40` | u8 | playerType (getter `0x12760`) |
| `+0x48` | u64 | playerId |
| `+0x50` | `wchar_t[0x21]` | playerName |
| `+0x92` | u16 | worldId |
| `+0x94` | u8 | job |
| `+0x98` | u64 | lastModificationLogId |
| `+0xA0` | `wchar_t[0x21]` | logSummary |
| `+0xE8` | u64 | last modification time/id (also written per contents at `+0x1E0+ct*8`) |
| `+0xF0 + ct*0x18` | u64[3] | accumulated scores (primary, secondary, requestTime) per seasonContentsType 1..9 |
| `+0x1E0 + ct*8` | u64 | per-contents time/value |
| `+0x230 + ct*8` | `wchar_t*` | bestRecord string (allocated 0x322 wchar, copied max 0x191) |

`PlayerManager` (0x38 bytes): `+0x00` int hashCount, `+0x08` buckets vector, `+0x10` count,
`+0x18` CRITICAL_SECTION, `+0x20..` bucket arrays: `+2+type*2` = array of per-type bucket
locks (`hashCount` entries × 0x28), `+8+type*2` = array of per-type red-black trees
(`hashCount` entries × 0x20). Bucket = `playerId % hashCount`.

### 3.8 `ContentsRankingListInfo` (0xC0 bytes each; `allocContentsRankingListInfo`)

| Off | Type | Meaning |
|---|---|---|
| `+0x00` | u16 | seasonContentsType |
| `+0x02` | i8 | maxIndex = `GetMaxIndexForContents(type)` |
| `+0x04` | i64 | `_time64(NULL)` at allocation |
| `+0x08 + i*0x10` | int | number of LookUp records for list index i |
| `+0x0C + i*0x10` | `NodeInfo*` | 32000-byte buffer (`1000 * 0x20`), i = 0..maxIndex |

`NodeInfo` = 0x20 bytes: `{u64 key0, u64 key1, u64 key2, Player* value}`.

### 3.9 Timers

`AccumulateSeasonInterimScoreJobTimer` (0x40 bytes): `+0x38` `__time64 currentTaskBaseTime`.
Cooldown job: see §3.1. Ranking list maker: no state except vtable.

## 4. Externally visible behaviour

### 4.1 Version banner (verbatim, `wprintf`, `--version`; RVA 0x157F0)

```
packet ranking-game %d.0\n          -> 6
packet ranking-infogate %d.0\n      -> 4
data %s %d.%d\n                     -> per descriptor at 0x9E390, lowercased name + words at +0xA/+0xC
                                      (rankingrewardgroup descriptor prints 0.5; live XML says 0.6)
lib xmlreader %s.0\n                -> "13"
security cert %d.0\n                -> 6
```

### 4.2 Log lines (verbatim format strings, with level and file/line from pseudo-C)

`LogWrite(level, file, line, fmt, tag=..., func=..., args...)`. Level mapping: 0=trace,
1=debug, 3=notice (`Log.cpp`). Live lines show `(debug)` for level 1, `(notice)` for 3.
Line numbers below are the values seen in code; the live log prints +0x?? in decimal,
e.g. `RankingDaemon.cpp,675,(debug)` corresponds to line `0x2A3`.

RankingDaemon.cpp:
- `(0) 0x48 "[cooldown], not started"`
- `(3) 0x55 "[cooldown], report status, remain-job-count:%d, remain-time:%d(sec)"`
- `(0) 0x6d "[cooldown], fail; add timer fail; u may try SHUTDOWN UNSAFELY or retry COOLDOWN"`
- `(0) 99 "[cooldown], fail; some jobs remains; u may try SHUTDOWN UNSAFELY or retry COOLDOWN"`
- `(0) 0x7f "[cooldown], start fail; already running"`
- `(3) 0x8f "[cooldown], start, period:%d(msec), duration:%d(msec)"` (5000, 5000)
- `(0) 0x8a "[cooldown], start fail; add timer fail"`
- `(0) 0x106 "== CRASH == [%s], %s; invalid parameter, eventObject:0x%p"`, tag `[rankingd]`
- `(1) 0x112 "[%s], %s; unknown event object id, id: %d, object: %p"`
- `(0) 300 "[%s], %s; failed to load config, config:0x%p"`
- `(0) 0x199 "[perf-counter], cannot initialize performance counter"`
- `(0) 0x1a2 "[perf-counter], cannot create performance counter instance, name:%s"`
- `(0) 0x1a6 "[perf-counter], cannot initialize performance counter instance, name:%s"`
- `(0) 0x1b2 "[%s], %s; failed to initialize db, dbId:%d"`
- `(0) 0x1b8 "[%s], %s; failed to initialize data manager."`
- `(0) 0x1be "[%s], %s; failed to load matching-ruledata."`
- `(0) 0x1c6 "[%s], %s; invalid config world id, configWorldId:%d"`
- `(1) 0x1c9 "[%s], %s; succeeded to check database world id, worldId:%d"` (live: 10090)
- `(0) 0x1cf "[%s], %s; failed to alloc player manager"`
- `(0) 0x1d5 "[%s], %s; failed to alloc player manager initialize, pcListHashCount:%d"`
- `(0) 0x1dd "[%s], %s; failed to alloc ranking board manger"` [sic]
- `(0) 0x1e4 "[%s], %s; failed to alloc ranking list manager"`
- `(0) 0x17c "[%s], %s; cannot execute, error:%d"`
- `(0) 0x1ef "[%s], %s; failed to initialize network"`
- `(0) 0x20d "[%s], %s; setup manage port fail."`
- `(3) 0x211 "[%s], %s; setup manage port ok, port:%d"` (live 32500)
- `(0) 0x22a "[%s], %s; setup infogate list fail, infoGateConfigFileName:%s"`
- `(0) 0x224 "failed to make infogate config file path, configPath:%s, configFileName:%s"`
- `(0) 0x238 "[%s], %s; failed to open infogate listen port, portId:%u, portNumber:%u"`
- `(3) 0x23c "[%s], %s; open infogate port ok, port:%d"` (live 22502)
- `(0) 0x24f "failed to make game config file path, configPath:%s, configFileName:%s"`
- `(0) 0x255 "[%s], %s; setup game list fail, gameConfigFileName:%s"`
- `(0) 0x263 "[%s], %s; failed to open world listen port, portId:%u, portNumber:%u"`
- `(3) 0x267 "[%s], %s; open world port ok, port:%d"` (live 22501)
- `(1) 0x26a "[%s], %s; success"`
- `(1) 0x280 "[%s], %s; Ready"`
- `(0) 0x28a "[%s], %s; load result season fail, dbRetValue:%d"`
- `(0) 0x290 "[%s], %s; load activated season fail, dbRetValue:%d"`
- `(0) 0x296 "[%s], %s; resume accumulate season score fail"`
- `(0) 0x2a0 "[%s], %s; failed to add accumulate season interim score job timer"`
- `(1) 0x2a3 "[%s], %s; accumulate season interim score job timer started, currentTime:0x%I64X, interval:%d, remainTime:%d"`
- `(0) 0x2aa "[%s], %s; failed to get activated season contents type list"`
- `(1) 0x2af "[%s], %s; activate season count is zero"`
- `(1) 0x2c0 "[%s], %s; ranking board manager initialize ok, activateSeasonCount:%d"`
- `(0) 0x2ce / 0x2d9 "[%s], %s; failed to laod season score in ranking board"` [sic]
- `(0) 0x2e5 "[%s], %s; failed to add ranking list maker timer"`
- `(1) 0x2e8 "[%s], %s; ranking list maker timer started"`
- `(1) 0x2ea "[%s], %s; db data loading and ranking board making time : %I64d sec"`
- `(0) 0x2f3 "[%s], %s; open manage port fail"`
- `(3) 0x2f6 "[%s], %s; opened manage port successfully, portId:%u, portNumber:%u"`
- `(0) 0x2fa "[%s], %s; open infogate port fail"`
- `(3) 0x2fd "[%s], %s; opened infogate port successfully, portId:%u, portNumber:%u"`
- `(0) 0x301 "[%s], %s; open game port fail"`
- `(3) 0x304 "[%s], %s; opened game port successfully, portId:%u, portNumber:%u"`
- `(1) 0x30d "[%s], %s; start timer successfully, "`
- `(1) 0x314 "[%s], %s; Shutdown"`
- `(0) 0x363 "[%s], %s; reload fail; invalid argument, argv:%p, argc:%d"`
- `(1) 0x367 "[%s], %s; reload start"`
- `(0) 0x36e / 0x37c "failed to make world/infogate config file path, configPath:%s, configFileName:%s"`
- `(0) 0x374 / 0x382 "[%s], %s; setup game/infogate list fail, ..."`
- `(1) 0x387 "[%s], %s; reload(%s) success"`
- `(3) 0x38d "[%s], %s; cooldown start"`
- `(0) 0x396 "[%s], %s; start cooldown fail"`

RankingBoardManager.cpp (all tag `[rankingBoardMgr]`, func name given):
- `(0) 0x26 "== CRASH == [%s], %s; invalid ranking borad list"` + assert [sic]
- `(0) 0x34 "[%s], %s; invalid init data, seasonContentsType:%d, maxLevel:%d, prob:%d, maxNodeCount:%d"`
- `(0) 0x3c "== CRASH == [%s], %s; invalid ranking board list, boardIndex:%d"`
- `(0) 0x42 "== CRASH == [%s], %s; fail to alloc SkipListExManager, boardIndex:%d"`
- `(0) 0x4f "== CRASH == [%s], %s; fail to initialize SkipListExManager, maxLevel:%d, prob:%d, maxNodeCount:%d"`
- `(1) 0x59 "[%s], %s; initialize SkipListExManager ok, boardIndex:%d, maxLevel:%d, prob:%d, maxNodeCount:%d"`
- `(1) 0x5c "[%s], %s; ok, boardCount:%d"`
- `(0) 0x9c InsertScore "invalid param, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, requestTime:0x%I64X, rankingBoardList:%p"`
- `(0) 0xaa "invalid player type, ..."`
- `(0) 0xb4 "skiplistexmanager is null, ..."`
- `(0) 0xbb "failed to insert score, ..., innerBoardIndex:%d"`
- `(0) 0xc5 "failed to update ranking score in player info, ..."`
- `(1) 0xca "ok, ..., ranking:%d, rankingPerJob:%d"`
- `(0) 0xe0..0x11b` UpdateScore analogues with `player:%p`, `oldScore:%016I64X %016I64X %016I64X`, `logId:0x%I64X`, `playerName:%s`, `worldId:%d`, `job:%d`, `guildId:0x%I64X`, `guildName:%s`, `logSummary:%s`
- `(0) 0x131 GetRankingWithTopRanker "invalid param, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, playerJob:%d, score:0x%I64X"`
- `(0) 0x148 "skiplistexmanager is null, ..."`
- `(0) 0x162 "invalid rewardgroupid, ranking:%d, rankingPerJob:%d, ..."`
- `(0) 0x169 "no such rewardgroupdata, ranking:%d, rankingPerJob:%d, rewardGroupId:%d, ..."`
- `(0) 0x199 "failed to lookup top ranker, ..."`
- `(0) 0x1a1 "invalid lookup output value, input index:%d, ranking:%d, ..."`
- `(0) 0x1b9 GetRankingLogSummary "invalid param, tid:%08X-%04X-%04X-%02X%02X-... seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s"`
- `(0) 0x1cd "skiplistexmanager is null, tid:..."`
- `(0) 0x1db "invalid lookup output value, input rankingListIndex:%d, ranking:%d, tid:..."`
- `(0) 0x1d4 "failed to lookup ranker, tid:..."`
- `(0) 0x21d FetchRankingList "failed to lookup boardIndex:%d, listIndex:%d"`
- `(0) 0x233 "failed to get ranking list mgr,"`
- `(0) 0x239 "failed to make ranking list,"`
- `(1) 0x23c "ok, "`
- `(0) 0x256 "failed to alloc lookupoutput, contentsRankingListInfoIndex:%d, contentsRankingListInfo:%p, listIndex:%d"`
- `(0) 0x276 "failed to free LookupOutput, skipListIndex:%d, LookupOutput:%p"`
- `(0) 0x27e "== CRASH == ... failed to free contents ranking list info, missmatch info, list:%p, listCount:%d"`
- `(0) 0x2ea DeleteScore "[rbm], DeleteScore, invalid player type, player:%p, seasonContentsType:%d, %016I64X %016I64X %016I64X, playerType:%d, playerId:0x%I64X"`
- `(0) 0x2f8 "[rbm], DeleteScore, failed to delete score in ranking board list, ..."`

SkipList*.cpp (all tag `[skiplist]`, level/type checks in `SkipListExNode.cpp`):
`GetSpan/SetSpan/GetFwdNode/SetFwdNode/GetBwdNode/SetBwdNode` with variants
`"invalid level, skip-list-type:%d, level:%d"` / `"skip-list-type is out of bound, ..."`,
`"invalid span, ..., span:%d"`. Key log:
`(0) SkipListEx.cpp 0x163 "[%s], GetTail; invalid tail node; fwd-node is not NULL, skip-list-index:%d, current-size:%d, key:0x%016I64X %016I64X %016I64X, value:0x%p, index : %d"` followed by the three key qwords duplicated as extra args — **a bug in the original**, reproduce the format only.
- `0x59 InsertNode "skiplist headnode is null; must initialize SkipListEx first, skip-list-index:%d, size:%d, current-level:%d"`
- `0x61 "inserting node is NULL, skip-list-index:%d"`
- `0x69 "inserting node does not belong to this skip-list, skip-list-index:%d, node-index:%d"`
- `0x81 "key already exists, skip-list-index:%d, key:0x%016I64X %016I64X %016I64X"` (error 4)
- `0x8b "level is out of bound, skip-list-index:%d, level:%d"`
- `0xcc/0xd2/0xd9/0xe0/0xe7 RemoveNode ...` (head null / removing node null / wrong list / out-of-bound level / higher-than-current-level)
- `0x101 "removing node has null prev-node, skip-list-index:%d, level:%d"`
- `0x133 SearchNode "skiplist headnode is null; ..."`
- `0x145/0x14c/0x156 FindRanker ...` (`rank:%d, current-list-size:%d`)
- Manager: `0x6d Insert "not initialized, error-code:%d"`, `0x74 "invalid input, key:0x... value:0x%p index:%d error-code:%d"`, `0x7d "create node failed, ..."`, `0x84/0x92 "insert node failed, ... skip-list-index:%d error-code:%d"`, `0xb3 Remove "not initialized"`, `0xba "invalid input"`, `0x141 Search "SearchNode failed"`, `0x156 LookUp "not initialized"`, `0x15d "input is not valid, skip-list-index:%d, start-rank:%d, count:%d, error-code:%d"`, `0x16b "ranker is not found"`, `0x1ce GetSize "skip-list-ex is null"`, `0x281 completeRemoveNode "removing-node is null"`, `0x25e/0x26c completeSearchNode "SearchNode failed, key:0x... index:%d skip-list-index:%d error-code:%d"`, `0x38 Init "input parameters are not valid, max-level:%d, prob:%d, max-node-count:%d, max-index:%d, error-code:%d"`, `0x40 "SkipListExNodePool memory allocation failed, error-code:%d"`, `0x47 "NodePool initialization failed, error-code:%d"`, `0x51 "SkipListEx memory allocation failed, error-code:%d"`, `0x58 "SkipListEx initialization failed, error-code:%d"`, `0x1fa/0x202 isInitialized "node-pool is NULL"/"skip-list-ex is NULL"`, `0x228 "insertNode; tail-node is null when skip-list-ex-size is not 0"`, `0x23b "RemoveNode on tail-node failed"`, `0x24d "InsertNode failed"`.
- NodePool: `0x35 Init "constructor input parameters are not valid, max-level:%d, prob:%d, max-node-count:%d, max-index:%d"`, `0x66..0x75 "memory allocation failed, level:%d"`, `0x79 "invalid level, level:%d"`, `0x87 AllocNode "invalid level, level:%d, max-level:%d"`, `0xf2 Deallocate "deallocatingNode is NULL"`, `0x104 "invalid level, level:%d"`.

RankingSeason.cpp (tag `[season-manager]`, func names `RankingSeasonManager::...`):
- `(0) 0x54 / 0xb0 "null seasoninfo parameter"`
- `(0) 0x5a / 0xb6 "failed to alloc RankingSeasonInfo"`
- `(0) 0x82 "already exists, rankingSeasonNumber:%d, rankingSeasonName:%s, seasonContentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, rankingMinimumPrimaryScore:%I64d, seasonState:%d, startTime:%04d-%02d-%02d %02d:%02d:%02d, endTime:..., resultExpirationTime:..., seasonStateModificationTime:..., registrationTime:..."`
- `(1) 0x86 "ok; " + same field list`
- `(0) 0xa6 "add activated season contents type list fail; " + same`
- `(0) 0x103 "null resultSchedule parameter"`; `(0) 0x109 "failed to alloc RankingSeasonResultScheduleInfo"`
- `(1) 0x137 "ok; isActivatedSeason:%d, rankingSeasonNumber:%d, rankingResultScheduleNumber:%d, scheduelName:%s, rankingResultRewardGroupId:%d, isFinalityResult:%s, rankingResultDetermineTime:%04d-%02d-%02d %02d:%02d:%02d, rankingResultExpirationTime:..."`
- `(0) 0x15c "== CRASH == [%s], %s; fail to fetch current season contents list; invalid activated season info, "`
- `(0) 0x168 "[%s], %s; packet compose fail, "`
- `(0) 599 "failed to insert task base time list, taskBaseTime:0x%I64X"`
- `(1) 0x25b "ok, taskBaseTime:0x%I64X"`
- `(0) 0x278 "accumulate season interim score, dbRetValue:%d, taskBaseTime:0x%I64X"`
- `(0) 0x2a8 "failed to load last accumulate season score task time, dbRetValue:%d"`

RankingList.cpp / timer:
- `(1) RankingList.cpp 0xff "[%s], %s; duration:%d, interval:%d"`, tag `[rankinglist]`, func `RankingListMaker::HandleEvent`
- `(0) AccumulateSeasonInterimScoreJobTimer.cpp 0x15 "[%s], %s; failed to accumulate season interim score, dbRetValue:%d, taskBastTime:0x%I64X"` [sic: `taskBastTime`]
- `(1) 0x28 "[%s], %s; currentTaskBaseTime:%04d-%02d-%02d %02d:%02d:%02d, duration:%d, interval:%d, ncextTaskBaseTime:%04d-%02d-%02d %02d:%02d:%02d"` [sic: `ncextTaskBaseTime`]
  Live example: `currentTaskBaseTime:2026-11-24 07:10:00, duration:0, interval:600, ncextTaskBaseTime:2026-11-24 07:20:00`.
- datareader callback: `[datareader], %s` (level mapping 0→2, 1→1, 2→0)

### 4.3 Wire / file / SQL surface

* Version handshake: game hello requires packet version 6, infogate hello 4 (see `REPORT_channels.md`).
* `FetchCurrentSeasonContentsList` packet format: `"hCcc;"` — h cmd, C count, then per entry
  `c` seasonContentsType, `c` board list index (`GetMaxIndexForContents(type)` helper `0x1F300`);
  compose failure logs `"packet compose fail, "`.
* `ComposeSeasonsForHello` (`0x21A30`) uses nested repeat blocks; records are
  `(seasonNumber, scheduleNumber)` with helper indices 6 and 7; the outer format is the one
  printed in `REPORT_channels.md` (`hiCihihqqqCihqqhQ;;...`).
* Ranking list packets are composed by helper `0x1E3F0` with format string at `0x7ff6bfa208e0`
  = `"hiccqCicshqsqqq;"` (see §5.6); each ranker block composes via helper indices 6 and 9.
* `RankingRewardGroupData*.xml` is read through `DataManager+0xE0` (`AssociativeTable::FindByKey`
  slot `0x70`); the record layout and tier test are in `REPORT_datareader.md` §3.5/§5.
* SQL: `usp_LoadResultSeason`, `usp_LoadActivatedSeason`, `usp_AccumulateSeasonInterimScore`,
  `usp_LoadSeasonScorePerJob`, `usp_LoadLastAccumulateSeasonScoreTaskTime` (parameter order in
  `REPORT_jobs_db.md`).
* Config files: `rankingd.config.xml` (root), `game-list.config.xml`, `infogate-list.config.xml`
  in `<config-path>`. Ports 22501/22502/32500 must not be contacted during reconstruction tests.
* Time units: config `accumulate-season-interim-score-period` = **seconds**, converted to ms with
  `*1000` for the timer; `ranking-list-update-period` = **milliseconds**; `taskBaseTime` and all
  season times are **unix seconds** (`__time64`), printed as `0x%I64X` or `YYYY-MM-DD hh:mm:ss`.

## 5. Algorithms (C-like pseudocode)

### 5.1 `RankingDaemon::initialize` (0x15E10)

```
s = config(cert-file path @+0x10)
if (!s) { log(0,0x17c,"cannot execute, error:%d",2); goto fail }
if (!InitDB(s)) { log(0,0x1b2,"failed to initialize db, dbId:%d",...); goto fail }
perfName = Format(L"ranking_%d", GetCurrentProcessId())
perf = new(0x10); perf->vt = 0xA1EC98; perf->ref = 0
perf->handle = RegisterPerfCounter(L"\\...", perfName, 0)
if (!perf || !perf->handle) { log perf failure; goto fail }
g_daemon->seasonLock = new(0xE0); InitTwoCriticalSectionsAndSets(...)   // +0x818
ok = InitDB2(config)                                   // sub_D2530
if (!ok) { log(0,0x1b2,...); goto fail }
dm = DataManager::InitInstance(networkMgr->vt[0x28]())  // sub_2CC0
if (!dm) { log(0,0x1b8,"failed to initialize data manager."); goto fail }
if (!DataManager::LoadData(dm)) { log(0,0x1be,"failed to load matching-ruledata."); goto fail }
if (config->worldId == 0) { log(0,0x1c6,"invalid config world id, configWorldId:%d",0); goto fail }
log(1,0x1c9,"succeeded to check database world id, worldId:%d", config->worldId)
pm = new(0x38); if (!pm) log(0,0x1cf,...)
if (!PlayerManager::Initialize(pm, config->pcListHashCount)) log(0,0x1d5,...)
boardMgr = new(0x68); init 9 SRWLOCKs; boardMgr->boards = null
listLock = new(0x10); InitializeSRWLock(&listLock[1]); g_daemon->listLock = listLock
return listLock != 0
```

### 5.2 `RankingDaemon::initNetwork` (0x164B0)

```
if (!Network::Initialize(config->workerThread)) { log(0,0x1ef,...); return false }
managePort = new(8); managePort->vt = 0xA1ED58
if (!Network::SetupPort(portId=1, portNumber=config->managePort, handlerType=3,
                        handlerList=&manageHandlers, out=..., 0))
    { log(0,0x20d,"setup manage port fail."); return false }
log(3,0x211,"setup manage port ok, port:%d", config->managePort)
infogateMgr = new(0x70); infogateMgr = InfoGateChannelMgr::ctor(infogateMgr)
infogateMgr->handlers = 0xA3F230; cmdOffset = 0; g_daemon->infogateMgrAlias = infogateMgr
path = configPath + L"infogate-list.config.xml"
InfoGateChannelMgr::SetupList(infogateMgr, path) -> on fail log(0,0x22a)
if (!Network::SetupPort(3, config->infogatePort, 2, infogateHandlers, out, 0))
    { log(0,0x238,"failed to open infogate listen port, portId:%u, portNumber:%u"); return false }
log(3,0x23c,"open infogate port ok, port:%d", config->infogatePort)
gameMgr = new(0x70); gameMgr = GameChannelMgr::ctor(gameMgr)
gameMgr->handlers = 0xA3F290; cmdOffset = 0; g_daemon->gameMgrAlias = gameMgr
path = configPath + L"game-list.config.xml"
GameChannelMgr::SetupList(gameMgr, path) -> on fail log(0,0x255)
hint = (config->maxWorld != 0) ? config->maxWorld+1 : 0
if (!Network::SetupPort(2, config->worldPort, 2, gameHandlers, out, hint))
    { log(0,0x263,"failed to open world listen port, portId:%u, portNumber:%u"); return false }
log(3,0x267,"open world port ok, port:%d")
log(1,0x26a,"success"); return true
```

### 5.3 `RankingDaemon::loadAllDataFromDB` (0x16B30)

```
dbRet = 0
if (!RankingDB::LoadResultSeason(&dbRet, g_daemon->seasonLock, session, ctx))
    { log(0,0x28a,"load result season fail, dbRetValue:%d"); return false }
if (!RankingDB::LoadActivatedSeason(&dbRet, lock, session, ctx))
    { log(0,0x290,"load activated season fail, dbRetValue:%d"); return false }
if (!RankingSeasonManager::ResumeAccumulateSeasonScore(lock, lock, session, ctx))
    { log(0,0x296,"resume accumulate season score fail"); return false }
now = _time64(NULL); period = config->accumulatePeriod
aligned = period - (int)(now % period)
t = new(0x40); t->vt = 0xA1EC50; t->currentTaskBaseTime = aligned + now
g_daemon->accumulateTimer = t
if (!AddTimer(timerMgr, aligned*1000, t)) { log(0,0x2a0,...); return false }
log(1,0x2a3,"accumulate season interim score job timer started, currentTime:0x%I64X, interval:%d, remainTime:%d",
    now, period, aligned)
count = 0; info[128] = {0}
if (!GetActivatedSeasonContentsList(lock, &count, info)) { log(0,0x2aa,...); return false }
if (count == 0) { log(1,0x2af,"activate season count is zero"); return true }
initData[count] = {}
for i in 0..count-1:
    initData[i] = { seasonInfo[i].scheduleNumber (u16), config->maxLevel, config->prob,
                    config->maxNodeCount, maxIndex = (contentsType==8?2:9) }
if (!RankingBoardManager::Initialize(boardMgr, count, initData)) { /* assert path */ }
else log(1,0x2c0,"ranking board manager initialize ok, activateSeasonCount:%d", count)
for each contents i with contentsType 1 or 2:
    for job = 1..10 (type 1) or 1..2 (type 2):
        if (!RankingDB::LoadSeasonScorePerJob(&dbRet, seasonId, job, pm, boardMgr))
            { log(0,0x2ce/0x2d9,"failed to laod season score in ranking board"); return false }
t2 = new(0x38); t2->vt = 0xA1EC00; g_daemon->rankingListTimer = t2
if (!AddTimer(timerMgr, 1000, t2)) { log(0,0x2e5,...); return false }
log(1,0x2e8,"ranking list maker timer started")
log(1,0x2ea,"db data loading and ranking board making time : %I64d sec", _time64(NULL)-start)
return true
```

### 5.4 `RankingDaemon::openListenPort` (0x170E0) and `startTimer` (0x17290)

```
for (id, logOk, logFail) in [(1,0x2f6,0x2f3),(3,0x2fd,0x2fa),(2,0x304,0x301)]:
    if (!Network::OpenPort(id)) { log(0,logFail,...); return false }
    log(3,logOk,"opened ... successfully, portId:%u, portNumber:%u", id, config->port[id])
t = new(0x38); fields zeroed; vt=0xA1ED90; AddTimer(timerMgr,1000,t)
log(1,0x30d,"start timer successfully, ")
```

### 5.5 Cooldown (0x15490 / 0x15310 / 0x17980)

```
start(periodMs):
    if (job->running) { log(0,0x7f,"start fail; already running"); return false }
    job->period = periodMs; job->duration = 5000
    job->running = 1
    elapsed = GetTickCount64() - g_platform->startTick
    job->deadline = GetTickCount64() + (5000 - elapsed)
    if (!AddTimer(periodMs, job)) { log(0,0x8a,"add timer fail"); running=0; return false }
    log(3,0x8f,"start, period:%d(msec), duration:%d(msec)", periodMs, 5000)

HandleEvent():
    if (!running) { log(0,0x48,"not started"); return false }
    elapsed = GetTickCount64() - g_platform->startTick
    remain = max(0, (job->deadline - elapsed)/1000)
    log(3,0x55,"report status, remain-job-count:%d, remain-time:%d(sec)",0,remain)
    if (elapsed < deadline) { if (AddTimer(period,job)) return true; log(0,0x6d,...); }
    else {
        log(0,99,"some jobs remains; u may try SHUTDOWN UNSAFELY or retry COOLDOWN")
        g_daemon->state = 8; if (g_daemon->channel) channel->state = 8
        if (g_daemon->vt) g_daemon->vt[8](g_daemon,8)     // force exit
    }
    running = 0; return true
```

### 5.6 `RankingListMaker::HandleEvent` (0x1ED40)

```
state = g_platform->state
if (state in {1,2,7,8}) return true
board = g_daemon->boardMgr
if (board):
    before = GetTickCount64(); base = g_platform->startTick
    ok = RankingBoardManager::FetchRankingList(board)
    if (ok):
        after = GetTickCount64(); elapsed = (after-base)-(before-base)
        interval = config->rankingListPeriod - (elapsed % config->rankingListPeriod)
        log(1,0xff,"duration:%d, interval:%d", elapsed, interval)
        g_maxListDuration = max(g_maxListDuration, elapsed)   // 0xA0F00
        return AddTimer(timerMgr, interval, this)
return false
```

### 5.7 `AccumulateSeasonInterimScoreJobTimer::HandleEvent` (0x2910)

```
state = g_platform->state
if (state in {1,2,7,8}) return true
timer = this; base = this->currentTaskBaseTime   // +0x38, unix seconds
dbRet = 0
if (!RankingDB::AccumulateSeasonInterimScore(&dbRet, base, session, ctx)) {
    log(0,0x15,"failed to accumulate season interim score, dbRetValue:%d, taskBastTime:0x%I64X",
        dbRet, base)
    return false
}
now = _time64(NULL)
interval = g_daemon->config->accumulatePeriod        // seconds, e.g. 600
duration = (int)now - (int)base                       // 32-bit arithmetic
aligned = interval - duration % interval
_localtime64_s(&oldTm, &base)
this->currentTaskBaseTime = aligned + now
_localtime64_s(&newTm, &this->currentTaskBaseTime)
log(1,0x28,"currentTaskBaseTime:... duration:%d, interval:%d, ncextTaskBaseTime:...",
    oldTm fields, duration, interval, newTm fields)
if (!AddTimer(timerMgr, aligned*1000, this)) return false   // ms
return true
```

### 5.8 Skip list: node creation / level / key comparison

```
CreateNode(manager, key[3], value, index):        // 0x25CD0
    level = 0
    while (true):
        r = rand()
        if (manager->prob < (r % 100) + 1 || manager->maxLevel <= level) break
        level++
    node = NodePool::AllocNode(pool, level)
    node->key[0] = key[0]; node->key[1] = key[1]; node->key[2] = key[2]
    node->value = value; node->index = index     // +0x40 / +0x48
    return node
```

`InsertScoreForRatingScoreType` builds the key (stack struct `&local_98`, 5 qwords
`{k0,k1,k2,value,index}`; assembly confirms `lea rdx,[rsp+0xb0]`):

```
k0 = primaryScore                                  // arg[6] (param_7)
if (contentsType in 1..4 or 7)  k0 &= 0xffffffff00000000   // keep only high 32 bits
k1 = param_9                                        // logged as "requestTime"
k2 = param_10                                       // 4th score argument (extra accumulated value)
value = player pointer; index = 0
```

`UpdateScoreForRatingScoreType` builds the same triple from its `newScore` argument (masked with
`& 0xffffffff00000000` when `0 < contentsType <= 4 || contentsType == 7`). The 3 scores stored on
the player are the same triple (`SetScore`), plus `requestTime` (`param_9`) at `+0x1E0+ct*8`.

**Exact comparison predicate** (used by `InsertNode` 0x3820, `SearchNode` 0x4820, `GetFwdNode`
walk in `RemoveNode` 0x4080, `insertNode` tail test 0x25D90). Let A be the node's key and B the
sought/inserted key. The compiled condition that terminates the walk is:

```
A0 < B0 || (A0 == B0 && (A1 < B1 || (A1 == B1 && A2 <= B2)))
```

Since the first `<` and the later `<=` are combined, this is exactly the lexicographic predicate
**`A <= B` on unsigned u64 components**. Insert stops at the first node with `A > B`; Search
stops at first `A >= B` then requires `A0==B0 && A1==B1 && A2==B2` for a hit; Insert reports
"key already exists" (error 4) on equality. Rank 1 is the smallest key, i.e. **ascending key
order**; descending score ordering is achieved by the caller's score encoding, not by a reversed
comparator. (`UNVERIFIED: whether callers invert/negate the score before composing k0` — no
inversion was found in the board/player code; the masking of `k0` for contents 1..4,7 is certain.)

Span maintenance in `InsertNode`:
- walk each level `t` from `currentLevel` down to 0, accumulating `span[t]` of skipped nodes in
  `local_88` (`sum`), storing `pred[t]`/`succ[t]`;
- if node level > current level, add new levels with `fwd=head`, `span=size`, `pred=head`;
- splice: `node.fwd[t] = pred.fwd[t]; pred.fwd[t] = node; node.bwd[t] = pred;` update successor's
  bwd; set `span[node,t] = predSpan - sum + 1`, `span[pred,t] = sum - predSpan + 1`;
- for levels above the node's level: `span[pred,t] += 1`;
- set tail to node if it was inserted at the end; `size++`; out `*rank = sum+1`.

`RemoveNode`: reverse of the above (`span[pred] += span[node]-1`, `span[succ] += ...`), decrements
`size` and, while the head's top level fwd is NULL, decrements `currentLevel` and zeroes head span.
`FindRanker(rank)`: if rank==size return tail; if rank==1 return head.fwd[0][0]; otherwise walk from
`currentLevel` down, consuming `span[t]`, break when `rank <= accumulated span`, then verify
`rank == accumulated+1`.

Full-board eviction (`insertNode`, 0x25D90), when `size == maxNodeCount`:
```
tail = GetTail(); if (!tail) error 1
if (new.key < tail.key)  { insert normally (no eviction) }    // strict comparison
else if (new.key <= tail.key) { skip insertion (duplicate/worse-or-equal) }
else {
    RemoveNode(list, tail); if (tail has no bwd) NodePool::Deallocate(tail)
    InsertNode(list, new)
}
```

### 5.9 `SkipListExManager::{Insert,Remove,Update,Search,LookUp}`

```
Insert(key,value,index,out):
    if (!isInitialized()) error 2
    if (index < 1 || index > maxIndex) error 3
    node = CreateNode(key, value, index); if (!node) error 1
    ok0 = insertNode(0, node, &r0); if (!ok0) log(0x84)
    ok1 = insertNode(index, node, &r1); if (!ok1) log(0x92)
    if (ok0 && ok1) { out[0]=r0; out[1]=r1; if (r0==0 && r1==0) pool.Deallocate(node) }
    else completeRemoveNode(manager,node,true)
Remove(key): search both lists, if found completeRemoveNode(node,true)
Update(old,new,value,index,out):
    node = Search(old,index); if (!node) node = CreateNode(new,...)
    else { completeRemoveNode(node,false); node.key = new }   // reuse node, no pool free
    insertNode(0,...), insertNode(index,...)
Search(key,out): SearchNode(list[index]) then SearchNode(list[0]); error propagated
LookUp({index,startRank,count}, out, &written):
    validate 0<=index<=maxIndex, startRank>=1, count>=1, out!=0 else error 3
    if (startRank <= list[index]->size):
        node = FindRanker(list[index], startRank)
        if (!node) error
        while (written < count && node):
            out[written*4+0..3] = {node.key0,node.key1,node.key2,node.value}
            written++; node = node.fwd[type(index)][0]
    return true
```

Manager error codes: 0 = ok, 1 = memory allocation failure, 2 = not initialized, 3 = invalid
input; `SkipListEx` error 4 = duplicate key (only from `InsertNode`).

### 5.10 `RankingBoardManager::InsertScoreForRatingScoreType` (0x12CE0)

```
if (contentsType<1 || contentsType>9 || playerType<1 || playerType>2 || playerId==0 ||
    primary==0 || requestTime==0 || !boardList || !player)
    { log(0,0x9c,"invalid param, ..."); return false }
boardIdx = contentsType-1
k0 = (contentsType in 1..4 or 7) ? primary & 0xffffffff00000000 : primary
jobType = (playerType==1) ? MapJobToBoardIndex(job) : ((job in 1..2) ? job : 0)
AcquireSRWLockExclusive(&boardMgr->locks[boardIdx])
mgr = boardMgr->boards[boardIdx]; if (!mgr) { log(0,0xb4,...); goto out }
if (!SkipListExManager::Insert(mgr, key{ k0, param_9, param_10, player, 0 }, &r))
    { log(0,0xbb,"failed to insert score, ..., innerBoardIndex:%d"); goto out }
rank = r0; rankPerJob = r1
if (!PlayerManager::SetScore(player, contentsType, scoreTriple, param_9))
    log(0,0xc5,"failed to update ranking score in player info, ...")
log(1,0xca,"ok, ... ranking:%d, rankingPerJob:%d", rank, rankPerJob)
perfCounter[0xA0C40]++ (interlocked)
out:
ReleaseSRWLockExclusive(...); return ok
```

`UpdateScoreForRatingScoreType` (0x132B0) does the analogous sequence: derive jobType from the
player record; validate that the new 3-score key differs from the sentinel `0xA1008/0xA1010/0xA1018`
(all-zero key); guard with the same SRWLOCK; call `SkipListExManager::Update(mgr, oldKey, newKey,
&rankings)`; on success `SetScore` and `UpdateInfo` (new logId/name/job/guild/summary/bestRecord);
log `(1)0x11b "ok, ... ranking:%d, rankingPerJob:%d"`.

### 5.11 `GetRankingWithTopRanker` (0x13BB0)

```
if (contentsType<1||>9 || playerType<1||>2 || playerId==0 || job>10 ||
    score equals zero-sentinel) { log(0,0x131,"invalid param, ..."); return false }
typeIdx = (playerType==1) ? MapJobToBoardIndex(job) : 0
AcquireSRWLockShared(&locks[contentsType-1])
mgr = boards[contentsType-1]
if (!mgr || !SkipListExManager::Search(mgr, score, rankOut)) { log(0,0x148/0x14f,...); fail }
info->ranking = rankOut[0]; info->rankingPerJob = rankOut[1]
if (rankOut[1] == 0) return success            // not ranked per job
groupId = GetRewardGroupId(seasonLock, contentsType)     // 0x21690
if (groupId == 0) { log(0,0x162,"invalid rewardgroupid, ..."); fail }
rec = DataManager.rewardTable->vt[0x70](table, groupId)
if (!rec) { log(0,0x169,"no such rewardgroupdata, ..."); fail }
rank = (playerType==1) ? info->rankingPerJob : info->ranking
for (i = 0; i < (i8)rec->rewardGroupCount /*+0x150*/; i++):
    if (rec->bottom[i] /*+0x60*/ >= rank && rank >= rec->top[i] /*+0x10*/):
        rewardIdx = rec->top[i] - 1; if (rewardIdx==0) rewardIdx = 1
        NodeInfo out[2] = {0}; int written=0
        AcquireSRWLockShared(&locks[contentsType-1])
        ok = SkipListExManager::LookUp(mgr, {typeIdx, rewardIdx, 1}, out, &written)
        if (ok && out[0].value):
            wcsncpy(info->name @+0x40, Player::GetName(out[0].value), 0x21)
            info->rewardDataId @+0xa8 = rewardIdx
            info->+0x88 = player ptr; +0x90..+0xa0 = out keys/value
            perf[0xA0E80]++; break
        else { log(0,0x199/0x1a1,...); fail }
ReleaseSRWLockShared; return success
```

`GetRankingLogSummary` (0x14280): validates request `+0x10 == 6`, `1 <= job(+0x11) <= 10`,
`rankingPerJob(+0x14) >= 1`; computes `typeIdx = MapJobToBoardIndex(job)`, then
`LookUp(boardMgr->boards[2], {typeIdx, rankingPerJob, 1}, out, &n)` (board index 2 = fixed
contents type 6 in this function), copies `Player::GetName` into `+0x20` and
`Player::GetBestRecord(player, contentsType, +0x62)` into `+0x62`.

### 5.12 `FetchRankingList` (0x14720) and list generation (0x1E720/0x1E3F0)

```
count = 0; info[0x78] = {0}
if (!GetActivatedSeasonContentsList(seasonLock,&count,info)) return false
if (count == 0) return true
arrays = allocContentsRankingListInfo(count, info)     // count * 0xC0
t0 = GetTickCount64(); base = g_platform->startTick
for i in 0..count-1:
    c = info[i].contentsType; idx = c-1
    if (c<1 || c>9) { free; return false }
    lock boardIdx=c-1 exclusively
    mgr = boards[c-1]; if (!mgr) { free; return false }
    typeIdx = GetMaxIndexForContents(c)                  // 9 or 2
    for listIndex = 0..typeIdx:
        if (board list[listIndex] exists && size > 0):
            LookUp(mgr, {listIndex, 1, 1000}, buffer, &written)
            arrays[i].count[listIndex] = written
        else: arrays[i].count[listIndex] = 0
    unlock
    maxDuration = max(maxDuration, (GetTickCount64()-base)-(t0-base))
if (!g_daemon->listLock) { log(0,0x233,...); free; return false }
ok = RankingListMaker::Make(listLock, count, arrays)
log(ok ? (1,0x23c,"ok, ") : (0,0x239,"failed to make ranking list,"))
freeContentsRankingListInfo(count, arrays)
return ok
```

`RankingListMaker::Make` (0x1E720) builds a `std::map<key{contentsType, listIndex}, Packet*>`
(allocator 0x9E...); for each contents record and each list index it creates a packet object with
format `hiccqCicshqsqqq;` (`FUN_9A2440(packet+3, 6, 0x7ff6bfa208e0)`), calls `ComposeOneList`
(0x1E3F0), stores the packet in the map, then under the SRWLOCK swaps the map into
`listLock[1]` and releases the old packets. Afterwards it calls
`InfoGateChannelMgr::BroadcastChangedRankingList(g_daemon->infogateMgr, contentsType)` once per
contents type. `ComposeOneList` writes a header via packet helper index 3 with
`(contentsType, listIndex)`, starts a repeat block, and for each ranker composes name/job/score
fields with helpers (`0xA5530`, `0xBE260`, `0xBE170`, `0xBE080`, `0xA8E20`, `0xA5440`) plus
a per-rank record via helper index 9, then ends the repeat block.

The `.rdata` region `0x85D08..0x89538` is a contiguous array of NUL-terminated **wide** strings
(`equip-pet-2`, `equip-pet-1`, …, `attack-critical-damage-value-equip`,
`attack-critical-damage-value`, …, `appearance7`, …, `race-none`), referenced through a pointer
table at `0x9E3B0..0x9F0E0` (entry i = `wchar_t*` for creature field id i; e.g.
`0x9E660` = `creature_field_none`, `0x9ED30` = `attack-critical-damage-value`,
`0x9F0D8/0x9F0E0` = `equip-pet-1/2`). It is almost certainly the name table used when the
"best record" / creature-field payload of a ranking-list packet is built, but **UNVERIFIED**:
no direct code reference to the table pointer was recovered in the reachable functions.

### 5.13 Season functions

`AddActivatedSeason`/`AddResultSeason` (0x1FBF0/0x20640):
```
if (!seasonInfo) { log(0,0x54/0xb0,"null seasoninfo parameter"); return 2 }
p = new(0x168); if (!p) { log(0,0x5a/0xb6,"failed to alloc RankingSeasonInfo"); return 1 }
copy all fields from seasonInfo; zero vector at +0x148..+0x158
convert 5 __time64 fields (+0x118,+0x120,+0x128,+0x138,+0x140) via _localtime64_s for logging
EnterCriticalSection(lock)
if (map.find(number) != end) { log(0,0x82,"already exists, ..."); leave; free(p); return 3 }
map.insert(number, p)                                     // keyed map at lock+2
if (activated) insert into "contents type list" set at lock+3
else log(1,0x86,"ok; ...")
if (contents-list insert failed) { log(0,0xa6,"add activated season contents type list fail; ..."); return 1 }
leave; return 0
```

`AddResultSchedule` (0x20DD0):
```
if (!schedule) { log(0,0x103,"null resultSchedule parameter"); return 2 }
p = new(0x120); if (!p) { log(0,0x109,"failed to alloc ..."); return 1 }
memset(p,0,0x120); memcpy(p, schedule, 0x120)
EnterCriticalSection(isActivated ? lock : lock+1)
season = find season by p->seasonNumber in the appropriate map
if (!season || node->scheduleVector == full) { leave; return 1 }
insert p into season->vector (+0x148..+0x158), grow if needed
convert p->determineTime(+0x108), p->expirationTime(+0x110) for logging
log(1,0x137,"ok; isActivatedSeason:%d,... isFinalityResult:%s...", isActivated, p[0x11a]?"true":"false")
leave; return 0
```

`FetchCurrentSeasonContentsList` (0x212C0):
```
format = "hCcc;"; PacketUtil_BeginRepeat
EnterCriticalSection(lock)
for each activated season (at most 10):
    u8 contents = season->scheduleNumber(+0x106)
    u8 listIdx  = (contents==8) ? 2 : 9  // helper 0x1F300: map+1
    if (!ComposeHelper(packet, 2, contents, listIdx)) { log(0,0x168,"packet compose fail, "); fail }
PacketUtil_EndRepeat; leave; return true
```

`GetRewardGroupId` (0x21690): see §5.14. `pushTaskBaseTime` inserts into the `set<i64>` at
`+0xc0` if the value is not already present; logs `(1)0x25b "ok, taskBaseTime:0x%I64X"`.

`checkLastAccumulateSeasonScoreTask` (0x22330):
```
if (!RankingDB::LoadLastAccumulateSeasonScoreTaskTime(&dbRet, &lo, &hi, session, ctx)) {
    log(0,0x2a8,"failed to load last accumulate season score task time, dbRetValue:%d"); return 0
}
for (mapKind in {activated, result}):
    EnterCriticalSection(lock or lock+1)
    for each season:
        for each schedule in season->vector:
            t = schedule->determineTime (+0x108)
            if (lo < t && t <= hi) pushTaskBaseTime(manager, t)
    LeaveCriticalSection
return set->size
```

`ResumeAccumulateSeasonScore` (0x22010):
```
if (checkLastAccumulateSeasonScoreTask(...) > 0)
    while ((t = pop_first(set at +0xc0)) != 0):
        if (!RankingDB::AccumulateSeasonInterimScore(&dbRet, (time64)t, session, ctx)) {
            log(0,0x278,"accumulate season interim score, dbRetValue:%d, taskBaseTime:0x%I64X")
            return false
        }
        return ResumeAccumulateSeasonScore(...)    // recursion drains the set
return true
```

### 5.14 Reward-group lookup and time comparisons

`GetRewardGroupId` (0x21690), exact:
```
groupId = 0
idx = FindSeasonIndexByNumber(lock, contentsType)     // 0x21E00, reads int at season+0x1c
if (idx != 0):
    EnterCriticalSection(lock)
    node = walk map at lock+2 to first season with seasonNumber >= idx
    season = (node == sentinel || idx < node->seasonNumber) ? sentinel : node->seasonObject(+4 qword)
    if (season):
        now = _time64(NULL)
        for (p = season->vector.begin; p != end; p++):
            e = *p
            if (e != 0 && now < *(i64*)(e + 0x108)):       // STRICT: current time BEFORE determine time
                groupId = *(u16*)(e + 0x118); break
    LeaveCriticalSection
return groupId
```
Note: this differs from `REPORT_datareader.md` §5 which said `t >= determineTime`; the
pseudo-C at 0x21690 reads `if (_Var7 < *(longlong *)(lVar3 + 0x108))`, i.e. **now < determine**.

"Is expired" checks:
- `0x220E0`: returns `1` iff `now > season->resultExpirationTime(+0x120)` (code:
  if `now <= expiration` return 0; otherwise return 1).
- `0x22200`: returns `1` iff `now <= season->expiration(+0x120) &&
  season->endTime(+0x110) <= requestTime`.
- Reward tier test in `GetRankingWithTopRanker`: `top[i] <= rank && rank <= bottom[i]`
  (both inclusive), `top/bottom` are `int32[20]` at record `+0x10/+0x60`.

### 5.15 `RankingDaemon::reload` / `shutdown`

`reload(argc)`: if argc<1 log `(0)0x363`; log `(1)0x367 "reload start"`; if argc==1 rebuild
`game-list.config.xml` (call `0xA4420`) and `infogate-list.config.xml` (`0xA7B80`); log
`(1)0x387 "reload(%s) success"`.
`shutdown()`: log `(1)0x314 "Shutdown"`; `Network::ClosePort(2), ClosePort(3), ClosePort(1)`;
`Network::Shutdown()`; release list lock, board manager (+ its boards), season lock, player
manager, game and infogate managers, both timers, ODBC handles, perf counter, crypto library.

## 6. Constants, enums, result codes, strings

| Item | Value / meaning |
|---|---|
| `seasonContentsType` | 1..9 valid in board code (`(ushort)(t-1) < 9`); special 8 → maxIndex 2, 6 used by `GetRankingLogSummary` |
| `playerType` | 1 = "rating score" path (per-job board, job via `MapJobToBoardIndex`), 2 = secondary path (job 1..2) |
| `mapJobToBoardIndex` (0x14EF0) | job 1→1,2→2,3→3,4→0,5→4,6→5,7→6,8→7,9→8,10→9, else 0 |
| `getMaxIndexForContents` (0x14E90 / 0x1F300) | types 1,3,4,5,6,7,9→9 (list indices 0..9); 8→2 (0..2); else 0 |
| `skipListType` | 0 for board index 0, 1 for indices 1..N (`index != 0`) |
| node level | 0..15; node allocation size `0x78 + 0x28*level` |
| random level | `while (prob < rand()%100+1 && level < maxLevel) level++` → promotion probability `prob/100` (36% shipped) |
| skip-list error codes | 0 ok; 1 allocation/init failure; 2 not initialized; 3 invalid input; 4 duplicate key |
| season result codes | 0 ok; 1 allocation failure; 2 null parameter; 3 duplicate |
| seasonState | values from DB; only `!= 0` is tested as "not zero"; enumerators UNVERIFIED |
| log levels | 0 trace, 1 debug, 2 info (framework), 3 notice, higher more severe |
| daemon state (`g_platform+0x20`) | 1,2,7,8 → timers skip work; 8 = shutdown target |
| packet format strings | `"hCcc;"` (season contents list), `"hiccqCicshqsqqq;"` (ranking list composition, format object at `0x7ff6bfa208e0`) |
| config defaults | world 12510, infogate 12520, manage 32510, world-id 11050, max-list 10, max-count 100000, max-search 1000, pc-hash 10, update 600000 ms, accumulate 600 s, maxLevel 15, prob 36, maxNodeCount 100000 |
| node pool validation | maxLevel 0..15, prob 0..100, maxNodeCount >=1, maxIndex 1..10 |
| timer default cooldown | period 5000 ms, duration 5000 ms |
| file names | `rankingd.config.xml`, `game-list.config.xml`, `infogate-list.config.xml`, `RankingRewardGroupData*.xml`, `XmlReader_sv64.dll` |
| perf counter name | `L"ranking_%d"` (process id) |
| version banner | ranking-game 6, ranking-infogate 4, data `<name> 0.5/0.6`, xmlreader "13", security cert 6 |
| vtables | daemon `0xA1ECA0`/`0xA2A710`, perf `0xA010A0`, node `0xA259E0`, nodepool `0xA29860`, cooldown `0xA1EDE0`, accumulate timer `0xA1EC50`, list timer `0xA1EC00`, housekeeper `0xA1ED90`, game handlers `0xA3F290`, infogate handlers `0xA3F230` |
| creature-field string table | wide strings `0x85D08..0x89538`, pointer table `0x9E3B0..0x9F0E0` (offset = field id × 8) |

## 7. Interfaces used from / provided to other subsystems

* **Provided by DataManager** (`g_dm` at `g_daemon->DataManager+0xE0`): reward-group table slot
  `0x70` (`FindByKey(u16 rewardGroupId)`) used by `GetRankingWithTopRanker`; record fields read
  by hard-coded offsets `+0x10` top[20], `+0x60` bottom[20], `+0x150` count — see
  `REPORT_datareader.md`.
* **Used from RankingDB**: `LoadResultSeason`, `LoadActivatedSeason`, `LoadSeasonScorePerJob`,
  `LoadLastAccumulateSeasonScoreTaskTime`, `AccumulateSeasonInterimScore`; stored procedure
  parameter orders in `REPORT_jobs_db.md`.
* **Provided to GamePacketHandler/JobContext**: `RankingBoardManager::{Insert,Update,Delete,
  GetRankingWithTopRanker,GetRankingLogSummary}` and `PlayerManager::{Find,Add,GetScore,GetBestRecord}`.
* **Provided to InfoGatePacketHandler**: composed ranking-list packets via the lock at
  `g_daemon+0x840` and `InfoGateChannelMgr::BroadcastChangedRankingList` (broadcast after each
  successful `FetchRankingList`); see `REPORT_infogate.md`.
* **Used from Network**: `Network::Initialize(workerThread)`, `SetupPort(portId, portNumber,
  handlerType, handlerList, out, hint)`, `OpenPort(id)`, `ClosePort(id)`, `Shutdown()`.
* **Used from Timer**: `AddTimer(timerMgr, delay, job)` at `0xD8680`; delay in **milliseconds**.
* **Used from logging**: `LogWrite(level, file, line, fmt, tag, func, ...)`; `LogWrite0` variant
  takes a `DWORD` error between file and fmt; `Assert_FailW/A` at `0x2B220/0x2FF00`.
* **Global counters** `0xA0B80..0xA0F00` are exposed through the perf-counter object at `+0x848`.

## 8. Open questions / UNVERIFIED

1. **UNVERIFIED: inversion/normalization of the primary score.** The skip-list comparator is
   provably ascending on the u64 triple; no inversion was found in board/player code. Where (or
   whether) game jobs negate/subtract scores to make "best first" is outside the supplied files.
2. **UNVERIFIED: meaning of key components 2 and 3.** Key `[k0,k1,k2]` is assembled from
   `param_7` (primary, masked for contents 1..4,7), `param_9` (logged as "requestTime"), and
   `param_10` (an extra accumulated value at job offset `+0x408/+0x400`, not named in any log).
   The exact semantic names of `k1/k2` need the job files (covered by `REPORT_jobs_db.md`).
3. **UNVERIFIED: exact use of the creature-field-name table at `0x85D08..0x89538`.** The pointer
   table at `0x9E660..0x9F0E0` was recovered and sample entries decoded, but no direct code
   reference to the table base was found in the supplied modules; likely used for the
   bestRecord/creature-field payload of ranking-list packets.
4. **UNVERIFIED: which config value becomes `maxIndex` in the skip-list manager.**
   `loadAllDataFromDB` passes a hard-coded 9 (or 2 for contents type 8) as the 4th init field,
   not `config->maxRankingListCountPerContents (+0x54)`. The latter's consumer was not isolated.
5. **UNVERIFIED: `seasonState` enumerators** (seasonState is stored as `u16` at season `+0x130`;
   only zero/non-zero comparisons were observed).
6. **UNVERIFIED: exact data schema for `RankingSeasonInfo` field `+0x108`** (read as 32-bit
   seasonContentsType in `AddActivatedSeason`, while `+0x106` is used as "contents type" when
   composing the season-contents list). Both values are logged under different names.
7. **UNVERIFIED: the `reward-data-N` string payload usage.** The reward-group record's
   `reward-data-N` pointers are not read in `GetRankingWithTopRanker`; the reward string shown to
   clients seems to be the `bestRecord` carried on the player record instead. See
   `REPORT_datareader.md` §8 item 9.
8. **UNVERIFIED: `--version` data version for each descriptor.** The banner reads words at
   descriptor `+0xA/+0xC` (rankingrewardgroup prints 0.5) while the live XML declares 0.6;
   the loader still succeeds.
9. **UNVERIFIED: consumer of `max-search-count-one-time (+0x5c) = 1000`.** `FetchRankingList`
   hard-codes a LookUp count of 1000; whether it is sourced from `+0x5c` at runtime (the
   decompiler shows a literal 1000 there) is unclear. `maxIndex` validation (1..10) is applied
   to the hard-coded 9, not to `max-ranking-count`.
10. **UNVERIFIED: packet helper indices 3/6/7/9** used in `0x1E3F0/0x21A30` map to which
    format strings; only the outer `"hiccqCicshqsqqq;"` literal and the field counts were recovered.
11. **UNVERIFIED: whether `DAT_7ff6bfa41008/1010/1018` is an all-zero sentinel key.** Used as a
    guard in Update/Delete/GetRankingWithTopRanker; values were not read at runtime (no live
    process was touched).
12. **UNVERIFIED: exact number of perf counters and their names.** `0xA5A00` registers 10
    pointers via `0xA413A0(manager, handle, id, counterPtr)` for ids 1..10; the names are in the
    counter objects, not in the decompiled code.
13. **UNVERIFIED: `AddTimer` argument unit** for the list maker: `ranking-list-update-period`
    (600000) is passed unscaled, so it is assumed to be milliseconds, while the accumulate timer
    multiplies seconds by 1000.

## 9. Reconstruction checklist

1. Define `struct Daemon` with the exact offsets in §3.1, especially `+0x800` Ready flag,
   `+0x808` game mgr, `+0x810` infogate mgr, `+0x818` season lock, `+0x820` player mgr,
   `+0x828` board mgr, `+0x830/+0x838` timers, `+0x840` list lock, `+0x848` perf object.
2. Reproduce `DaemonConfig` option table offsets/defaults from §3.2 and the `--version` banner
   from §4.1. Read `rankingd.config.xml` with the XmlReader DLL (see `REPORT_datareader.md`).
3. Implement `initialize` order: cert → perf `ranking_<pid>` → two critical sections/set → DB →
   DataManager → world-id != 0 → PlayerManager(hashCount) → board manager (9 SRWLOCKs) → list
   lock. Emit all verbatim log lines of §4.2 with the same level/file/line.
4. Implement `initNetwork` and `openListenPort` with port ids 1 (manage, config `+0x4c`),
   3 (infogate, `+0x48`), 2 (world, `+0x44`); load `game-list.config.xml` and
   `infogate-list.config.xml` from `<config-path>`.
5. Implement `loadAllDataFromDB` exactly as §5.3 (result seasons → activated → resume accumulate →
   aligned 600 s timer → contents list → board `Initialize` → `usp_LoadSeasonScorePerJob` for
   each (contentsType,job) → 1 s list timer → duration log). Preserve the early success return
   when `activateSeasonCount == 0`.
6. Implement `SkipListExNode` with inline arrays of `2*(level+1)` entries at
   `+0x10` (int span), `+0x18` (fwd ptr), `+0x20` (bwd ptr), key at `+0x28/+0x30/+0x38`,
   value `+0x40`, index `+0x48`; node sizes `0x78+0x28*level`.
7. Implement the **exact** lexicographic `A <= B` predicate of §5.8 (u64 components, `<` then
   `<=` nesting), the `rand()%100+1 <= prob` promotion, the span splice formulas, the
   `type = (boardIndex != 0)` array-half selection, and the full-board tail eviction with its
   strict/non-strict comparisons.
8. Implement `NodePool` geometric level counts (`level0 = N*(100-p)/100`,
   `level[i] = level[i-1]*p/100`, each multiplied by `maxIndex+1`), 16 free lists at `+0xd0`,
   allocated counters `+0x50`, free counters `+0x90`, and head nodes at level 15.
9. Implement `SkipListExManager` dual-list Insert/Remove/Update/Search/LookUp with error codes
   0..4 and the exact validation order of §5.9. Insert into list 0 first, then list `index`.
10. Implement `RankingBoardManager` with `MapJobToBoardIndex`, `GetMaxIndexForContents`, the
    SRWLOCK-per-contents locking, the key masking (`primary & 0xffffffff00000000` for
    contentsType 1..4,7), and the reward-group tier lookup with inclusive bounds.
11. Implement `PlayerManager` as `hashCount` buckets keyed by `playerId % hashCount`, each with a
    critical section and a red-black tree; reproduce the 0x280-byte record layout of §3.7.
12. Implement `RankingSeasonManager` maps/sets, the 0x168-byte season and 0x120-byte schedule
    layouts, `GetRewardGroupId`'s `now < determineTime` rule, `pushTaskBaseTime`,
    `checkLastAccumulateSeasonScoreTask`'s `(last, loaded]` window and recursive resume.
13. Implement the two timers with the exact arithmetic of §5.6/§5.7, including the `(int)`
    truncation of the `time_t` difference in the accumulate timer and the alignment formula
    `interval - duration % interval`.
14. Implement `RankingListMaker::Make` packet composition using format
    `"hiccqCicshqsqqq;"` and broadcast to infogates after swapping the map; preserve the
    32000-byte (1000×0x20) LookUp buffers.
15. Preserve all diagnostics verbatim (§4.2) — including the original typos `laod`,
    `taskBastTime`, `ncextTaskBaseTime`, `borad`, `missmatch`, `scheduelName` and the punctuation
    of messages ending in `", "` — because downstream tooling may match on them.
