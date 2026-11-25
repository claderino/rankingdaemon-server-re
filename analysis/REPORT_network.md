# REPORT networking / session layer (BloodLib IOCP core)

Scope: `Network.cpp.c`, `Listener.cpp.c`, `Connection.cpp.c`, `Port.cpp.c`, `Session.cpp.c`,
`SessionBuffer.cpp.c`, `IoWorkerThread.cpp.c`, `ThreadFreePacketPump.cpp.c`, `Channel.cpp.c`,
`Channel.h.c`, `Thread.cpp.c`, `Timer.cpp.c`, `DelayedRelease.cpp.c`.
All RVAs are relative to image base `0x7ff6bf9a0000`; addresses in the pseudo-C are VAs.
Line numbers of log records are decimal (the literals in pseudo-C are hex).
`UNVERIFIED` marks anything the pseudo-C/assembly did not settle.

## 1. Summary

* The framework is a **single IOCP completion port plus N worker threads**. `Network::Initialize`
  (sub_30A50) creates the IOCP with `CreateIoCompletionPort(INVALID_HANDLE_VALUE,0,0,0)`; the
  handle is stored in the global Network object at `+0xD8`. Worker count comes from config key
  `worker-thread` (config+`0x30`); **0 means `2 * GetSystemInfo`-style processor count** (the
  dump has 8 CPUs -> 16 workers). Each worker (sub_31550) is an `IoWorkerThread` object
  registered with a `ThreadManager` (sub_34B80) that calls `_beginthreadex`; the thread loop
  (sub_3D110) blocks in `GetQueuedCompletionStatus(iocp,...,1000 ms)` and dispatches by the
  completion key's vtable: `+0x28` = virtual `HandleEvent(overlapped, bytes)`, `+0x20` returns an
  event class (Listener = 2, Session = 3, pump jobs = 0x80).
* Before creating the IOCP the code resolves the Winsock extension pointers **AcceptEx,
  GetAcceptExSockaddrs, ConnectEx, (DisconnectEx)** with `WSAIoctl(SIO_GET_EXTENSION_FUNCTION_POINTER =
  0xC8000006)` on a temporary `WSASocket(AF_INET,SOCK_STREAM,IPPROTO_TCP,...)` (sub_31690).
  `WSAStartup(0x0202)` is called in `Network::Create` (sub_313D0). The four pointers are globals
  `0xA0BC8 / 0xA0BD0 / 0xA0C08 / 0xA0C10`.
* A guard logs `Crypt Module initialized failed(%d)` (arg 4) when crypto was **already**
  initialized (global counter `0xA0EC8 > 0`); on first call it sets the counter to `4000` and
  calls sub_3EA60. The message is misleading: it is a double-initialization guard, not a
  failure of the crypto call itself.
* There are **three ports**: id 1 = manage, id 3 = infogate, id 2 = game/world (see
  `RankingDaemon::initNetwork`, sub_164B0). Port ids 1..24 are stored in an array at
  Network+`0x10 + (id-1)*8`. Session id is `((u64)portId << 32) | slotIndex` (e.g.
  `0x0000000200000001` = port 2, slot 1); this is `CONCAT44(portId,index)` in the logs.
* Each listening port owns a `Listener` (0x6428-byte object) with **128 AcceptEx slots of 200
  (0xC8) bytes**; `listen(...,128)`. Accepts are pure IOCP (`AcceptEx` with 0 receive bytes, 0x20
  local + 0x20 remote address lengths); **no `WSAEventSelect`/`WSAEnumNetworkEvents` is used in
  any of these files** (the only occurrence in the whole binary is `AlertSender.cpp.c`, out of
  scope). On accept, `GetAcceptExSockaddrs` yields the peer, `Port::CreateSession` allocates a
  session from the port's pool, `Connection::Accept` associates the accepted socket with the
  global IOCP, then `Session::StartRecv` posts the first `WSARecv`.
* Receive framing: the first **u16 little-endian is the total packet length in bytes including
  the 2-byte header**, range **2..4000**, checked against bytes currently buffered. The second
  u16 is the command. When a whole packet is present the port's channel-manager vtable slot
  `+0x30` (`PacketHandler(session,packet)`) is called; it may hand off to the thread-free packet
  pump.
* Sends are queued through a two-buffer `SessionSendBuffer` and issued as a single `WSASend` with
  up to 42 `WSABUF`s (capacity doubles on growth); completion releases the packets and either
  sends the next queued group or logs `something remain to send`.
* Session states observed: 0 fresh/idle, 1 closing with send pending, 2 closed permanently,
  3 ConnectEx in flight, 4 waiting for reconnect timer, 5 connected. Reconnect is option-driven
  (`session+0x54 == 2`), uses a fixed **5000 ms** delay and the daemon-wide timer queue.
* `ThreadFreePacketPump` offloads handler execution by posting a job object as the IOCP
  completion key with **event id 0x80** and `numberOfBytes=0`, `overlapped=NULL`; on
  `PostQueuedCompletionStatus` failure it calls the handler inline ("switch to dedicated thread
  handing"). Fragment packets are concatenated first via a per-session concatenater cloned from
  a 4000-byte prototype.
* `TimerQueue` is a bucketed wheel (delay/resolution index modulo bucket count) plus a binary
  min-heap for timers beyond one wheel revolution; resolution and bucket count are configuration
  (`timer-interval` msec, `timer-max-time` sec). `DelayedRelease` moves refcount releases off the
  caller's thread by hanging forged `RTL_CRITICAL_SECTION_DEBUG` nodes off a critical section and
  posting a drain job to the same IOCP.

## 2. Functions

### 2.1 Network.cpp (12)

| RVA | Inferred C++ signature | Purpose |
|---|---|---|
| 30960 | `Network* Network::ctor(Network* this)` | assert singleton empty; allocate the worker-thread manager object (0x18 bytes, vtable `2CF10`), init Network fields |
| 30A50 | `bool Network::Initialize(u32 workerCount)` | resolve extension pointers, create IOCP, start workers, initialize crypto (first call only) |
| 30B90 | `void Network::Finalize(void)` | mark terminated, stop all IOCP workers (2 s WaitForSingleObject then `TerminateThread`), close all ports and the IOCP, decrement global init count |
| 30E80 | `bool Network::OpenPort(u32 id,u16 listenPort,u32 type,void* handler,HandlerTable** out,u32 maxSessions)` | assert id 1..24, type 2/3, empty slot; default maxSessions = max(`workers*2+1`, table[type]); allocate Port (0x80), init it, set opened flag, register in Network+0x10 array |
| 31170 | `bool Network::StartPort(u32 id)` | port must exist; if listener configured require initialized; set `port+0x10=1` (open), `+0x11=1` |
| 31240 | `bool Network::StopPort(u32 id)` | set `port+0x10=0` |
| 312D0 | `void WideToInetAddr(LPCWSTR ip)` | `WideCharToMultiByte` + `inet_addr` (result discarded) |
| 31340 | `wchar_t* IpToWideString(in_addr ip)` | TLS scratch buffers; `inet_ntoa` -> `MultiByteToWideChar`, returns TLS+0x60 (31 wchar_t) |
| 313D0 | `Network* Network::Create(MemoryManager* mgr)` | assert singleton empty; allocate 0xE0 bytes, `Network::ctor`, set global `g_network`, `WSAStartup(0x0202)` |
| 31550 | `bool Network::InitWorkers(u32 count)` | 0 -> `procCount*2`; allocate worker array, create `IoWorkerThread` objects (0x48 bytes, vtable 90678), assign id = index+1, register with ThreadManager, `Sleep(1000)` |
| 31690 | `bool Network::ResolveWinsockExtensions(void)` | WSASocket + WSAIoctl x4 for AcceptEx / GetAcceptExSockaddrs / ConnectEx / DisconnectEx |
| 31970 | `Channel* Channel::ctor(Channel*)` | calls sub_31990 |

### 2.2 Listener.cpp (7)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 3D430 | `Listener::~Listener()` | vtable 90940; atomically take listen socket, close, release Port ref |
| 3D4A0 | `bool Listener::Initialize(Listener*,Port* port,HANDLE iocp,u16 portNumber)` | `WSASocketW(AF_INET,SOCK_STREAM,IPPROTO_TCP,0,0,WSA_FLAG_OVERLAPPED)`, `bind` (`ntohs(portNumber)`), optional TCP_NODELAY, associate listen socket with IOCP (completion key = Listener*), `listen(128)`, post AcceptEx on all 128 slots |
| 3D740 | `void Listener::CloseListenSocket()` | same atomic close + Release as destructor helper |
| 3D780 | `bool Listener::OnAccept(Listener*,OVERLAPPED_EX* ov)` | assert ov->context==2; close accepted socket on failure; re-post this slot; create session |
| 3D830 | `bool Listener::OnFailedEvent(Listener*,OVERLAPPED_EX* ov)` | log failed event with `WSAGetLastError`, close socket, re-post slot |
| 3D8C0 | `bool Listener::PostAccept(Listener*,int slotIndex)` | lazily create accept socket; `AcceptEx` with 0 data / 0x20+0x20 addresses; tolerate `WSA_IO_PENDING(997)` |
| 3D9E0 | `bool Listener::CompleteAccept(Listener*,OVERLAPPED_EX* ov)` | check port opened; `SO_UPDATE_ACCEPT_CONTEXT`; `GetAcceptExSockaddrs`; `Port::CreateSession`; `Session::StartRecv` under session CS; release session ref |

### 2.3 Connection.cpp (7)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 2E410 | `bool Connection::OnSendComplete(Connection*)` | after WSASend completion: if state 5/1 and a send buffer exists, WSASend next group; sets `sentPending` flag |
| 3C9A0 | `bool Connection::Accept(Connection*,ULONG_PTR completionKey,HANDLE iocp,u32 ip,u16 port)` | validate params, associate accepted socket with global IOCP, store ip/port |
| 3CB00 | `bool Connection::ConnectAndAssociate(Connection*,ConnectionCtx* ctx,bool noDelay)` | create/reuse socket, associate with IOCP, `ConnectEx`, `getsockname`, debug log |
| 3CCF0 | `bool Connection::CompleteAsyncConnect(Connection*,ConnectionCtx* ctx)` | `setsockopt(SOL_SOCKET,SO_UPDATE_CONNECT_CONTEXT=0x7010,NULL,0)`, move socket/address into Connection |
| 3CDB0 | `bool Connection::AsyncRecv(Connection*,OVERLAPPED* ov)` | `WSARecv(socket, ov+0x30, 1, &bytes, &flags, ov, NULL)`; 997 tolerated |
| 3CE30 | `bool Connection::AsyncSend(Connection*,OVERLAPPED* ov)` | `WSASend(socket, ov+0x10 WSABUFs, count, ...)` |
| 3CEB0 | `SOCKET Connection::CreateConnectSocket(bool noDelay)` | overlapped TCP socket, disable SO_LINGER/SO_DONTROUTE(0x1002/0x1001), optional TCP_NODELAY, `bind(INADDR_ANY:0)` |

### 2.4 Port.cpp (19)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 3B870 | `void SessionPool::~SessionPool()` | assert cleared, free deque/arena, delete 2 critical sections, set dtor vtable 901E0 |
| 3B960 | `bool SessionPool::Initialize(pool,u32 maxSessions,int preallocPercent)` | preallocate `maxSessions*percent/100` sessions from VirtualAlloc chunks |
| 3BA90 | `Session* SessionPool::Alloc(pool,u64* outSessionId)` | free list -> recycled (PAGE_NOACCESS) deque -> new session + `Session::ctor` + AddRef Port |
| 3BCA0 | `void Port::RemoveSession(Port*,Session*)` | decrement live counter, `session->Release(0)`, recycle into pool, release Port |
| 3BD40 | `void SessionPool::Free(pool,Session*)` | push back on free list or into protected deque |
| 3BDE0 | `bool Port::Initialize(Port*,u32 id,u16 listenPort,u32 maxSessions,u32 type,HANDLE iocp,void* config,HandlerTable** mgr)` | set fields, create SessionPool (0xD0), allocate session-pointer array, create Listener if listenPort != 0 |
| 3C060 | `void Port::Clear(Port*)` | close listener, free all sessions, drop manager ref, release channel object, zero fields |
| 3C1B0 | `Session* Port::CreateSession(Port*,u64* id,in_addr ip,u16 port,u32 opt)` | allocate slot, `Session::Initialize`, AddRef, log created |
| 3C280 | `bool Port::RemoveBySession(Port*,Session*)` | clear slot under CS, decrement count, release, log removed |
| 3C3F0 | `Session* Port::AllocSlot(Port*,u64* outId)` | check `count <= capacity` ("Session List if full"), allocate from pool, find free slot round-robin, build session id |
| 3C560 | `void Port::ReleaseChannelObject(Port*)` | drop the object at Port+0x58 |
| 3C5D0 | `void SessionPool::DestroyArena(arena*)` | free VirtualAlloc backing store |
| 3C620/3C6E0/3C700/3C840/3C8F0/3C930 | deque/vector internals | recycled-session deque growth, copy, clear |
| 3C960 | `Connection::~Connection()` | vtable 90468; close socket if != INVALID_SOCKET |
| 3B720/3B750/3B850 | SessionPool ctor / ctor(body) / destructor thunk | vtable 901E0 / 90200 |

### 2.5 Session.cpp (17)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 2C990 | `Session* Session::ctor(Session*,u32 portId,HandlerTable** mgr)` | set vtable 8BFB0, CS, clone PacketUtil prototype (mgr vtable+8), set `maxPacketSize` from clone vtable+0x20 |
| 2CB30 | `void Session::ReleaseResources(Session*)` | dtor body: channel notify, close socket, release channel/concatenater/timers/pump jobs, delete CS |
| 2CD70 | `bool Session::Initialize(Session*,void* port,u64 sessionId,u32 opt)` | build Connection at +0x188, recv context at +0x1000, send context at +0x1A0, two send buffers at +0x800, set id/port/option |
| 2CF20 | `bool Session::OnAccept(Session*,Port*,u64* id,in_addr ip,u16 port,u32 opt)` | init, `Connection::Accept`, call manager `OnAccept` (vtable+0x18), update diag bitmaps, log accepted |
| 2D170 | `bool Session::TryReconnect1(Session*)` | log 5000 ms, verify network running/option/timer/connect timeout, set state 4, schedule timer |
| 2D370 | `bool Session::TryReconnect2(Session*)` | actual reconnect: state 3, retry counter (max 6 sockets), `ConnectEx`, state 4, schedule timer |
| 2D560 | `bool Session::Close(Session*,bool forceClose)` | state machine for close; stop reconnect timer; remove from port or keep |
| 2D740 | `bool Session::StartRecvLocked(Session*)` | take session CS, call StartRecv |
| 2D780 | `bool Session::StartRecv(Session*)` | require state 5; size WSABuf to `0xFA8 - fill`; `Connection::AsyncRecv`; set `recvPending` |
| 2D870 | `bool Session::OnEvent(Session*,OVERLAPPED_EX* ov,u32 bytes)` | event switch: 3 connect-complete, 0x10 recv-complete, 0x12 send-complete; else crash |
| 2DC80 | `void Session::OnFailedEvent(Session*,OVERLAPPED_EX* ov)` | IOCP error path: clear flags, call manager `OnClose`, `Close`, remove from port |
| 2E010 | `Channel* Session::GetChannel(Session*)` | return channel at +0xC0 if `+0xD0 == 0`, with AddRef |
| 2E060 | `void Session_SendFmt(Session*,fmt,...)` | compose from varargs and send |
| 2E090 | `void Session_SendPacketPtr(Session*,Packet*)` | split existing packet into WSABUFs, queue and send under CS |
| 2E290 | `void* Session::SetFragmentConcatenater(Session*,proto*)` | clone fragment concatenater into `+0xF0` (assert not already set) |
| 2E3D0 | `void Session::RemoveFromPort(Session*)` | look up port by `portId` at +0xE and call Port::RemoveSession |
| 2E4E0 | `bool Session::AsyncSend(Session*,u64* packetList)` | require state 5; build WSABUFs; `Connection::AsyncSend`; set sendPending |
| 2E0F0 (Packet.cpp.c) | `void Session_SendPacket(Session*,fmt,va_list*)` | compose 4000-byte TLS packet (u16 len=2 + varargs) and send |

### 2.6 SessionBuffer.cpp (10)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 3AF20 | `u64* SessionBuffer::AddSendBuffers(session,u64* packetList)` | for each packet: split into a WSABUF, AddRef, append to current buffer; grow buffer when full |
| 3B0C0 | `u64* SessionBuffer::RemoveSentBuffers(session)` | release packets covered by the completed send, advance to next buffer |
| 3B280 | `bool SessionSendBuffer::Initialize(mgr,arena)` | set up two 0x28-byte buffer descriptors (42 send slots each) |
| 3B320 | `void SessionSendBuffer::Clear(mgr)` | release all packets and reset both buffers |
| 3B3E0 | `void SessionSendBuffer::Grow(desc*)` | double WSABUF/packet arrays (16 and 8 bytes per entry) |
| 3B550 | `void SendBufferDesc::ReleasePackets(desc*)` | release all packet refs in a descriptor |
| 3B6D0/3B720 | pool node dtor / ctor | vtable 901E0 |
| 3B750 | `SessionPool* SessionPool::ctor(pool,u32 chunkSize)` | vtable 90200, two CSs, arena setup with chunk size 0x2000 |
| 3B850 | `SessionPool::~SessionPool()` | calls sub_3B870 |

### 2.7 IoWorkerThread.cpp (2)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 3D050 | `bool IoWorkerThread::Init(obj,id,Network*)` | assert id >= 1; store Network*, failure handler = `RankingDaemon::FailedEventObjectHandler`, id |
| 3D110 | `void IoWorkerThread::Run(obj)` | TLS id, seed `srand(id+time)`, loop `GetQueuedCompletionStatus(...,1000)` and dispatch |

Companion thunks (vtable `0x90678`): 2AF40 dtor, 3D0F0 post empty completion (key 0), 3D040 name `"IoWorker"`, 3D410 post termination completion (key = global event object).

### 2.8 ThreadFreePacketPump.cpp (14)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 13F0/1440 | `~ThreadFreePacketPump` / dtor body | release session ref |
| 1490 | `bool Pump::SetHandler(session,handler)` | store session (+0x28) and handler (+0x30), AddRef session |
| 1560/1580 | `PacketPumpJob* ctor` / dtor | vtable 62028, release packet |
| 1600 | `bool PacketPumpJob::Init(job,session,packet,handler)` | call SetHandler, store packet at +0x38 |
| 16D0 | `bool PacketPumpJob::Handle(job)` | log handle start/end, call `handler(session,packet)`, Release job |
| 1790/17B0 | `FragmentPumpJob* ctor` / dtor | vtable 62060, release FragmentPacket |
| 1840 | `bool FragmentPumpJob::Init(job,session,fpc,handler)` | as above for FragmentPacket |
| 1910 | `bool FragmentPumpJob::Handle(job)` | log, `handler(session,fpc)`, Release job |
| 19D0 | `bool Pump::PostPacket(pump,iocp,session,cmd,handler)` | clone raw packet, init job, log `post, %I64u`, `PostQueuedCompletionStatus(iocp,0,job,NULL)`, fallback inline |
| 1C10 | `bool Pump::PostFragmentPacket(...)` | concat fragments, clone into job, post or fallback; 4 failure log branches |
| 1FD0 | `bool Pump::Dispatch(iocp,session,packet,cmd,offset,PH,fragmentPH)` | validate parameters, choose normal or fragment route by `PH[cmd-offset]` |

### 2.9 Channel.cpp / Channel.h (9)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 31990/31970 | `~Channel` / dtor thunk | vtable 8D010 -> 18CB8; release bound session, frag concat |
| 31A20 | `void Channel::Bind(channel,session)` | assert no session; AddRef session, set `session+0xC0 = channel` if empty and AddRef channel |
| 31AE0 | `void Channel::Detach(channel,session,bool immediate)` | log removal; if not immediate and a session exists, schedule DelayedRelease on daemon+0x720 |
| 31C30 | `void Channel::UnbindIfEqual(channel,session)` | delayed-release callback: clear `session+0xC0` when equal, Release channel |
| 31C90 | `Session* Channel::GetSession(channel)` | return session at +0x18 if `+0x21 == 0`, AddRef |
| 31CD0 | `bool Channel::SendFmt(channel,fmt,...)` | vtable+0x30 GetSession -> `Session_SendPacket` -> Release |
| 31D30 | `bool Channel::SendPacketPtr(channel,packet)` | vtable+0x30 -> `Session_SendPacketPtr` -> Release |
| 31DC0 | `void Channel::CloseSession(channel)` | vtable+0x28 Detach(0,0) then `Session::Close`, remove from port |
| 31E50 | `void* LoadConfigViaXmlReader(...)` | loads `rankingd.config.xml` via `XmlReader_sv64.dll` (`GetInterfaceVersion` must be `"13"`) |

### 2.10 Thread.cpp (7)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 34A90 | `void ThreadManager::Finalize(mgr)` | stop all threads with 2000 ms timeout, free handle arrays |
| 34B10 | `bool ThreadManager::Init(mgr,count)` | allocate object- and handle-arrays of `count*8` |
| 34B80 | `bool ThreadManager::Start(mgr,obj)` | find free slot, store object, `_beginthreadex(...,ThreadProc=34E80,obj,...)` |
| 34C80 | `bool ThreadManager::Stop(mgr,obj,waitMs,terminate,remove)` | find by `obj+8`, call 34DF0 |
| 34D20 | `void ThreadManager::StopAll(mgr,waitMs)` | signal all objects (vtable+0x20), wait/terminate |
| 34DF0 | `bool ThreadManager::StopOne(mgr,index,waitMs,terminate,remove)` | signal, WaitForSingleObject, optional TerminateThread, clear slot |
| 34E80 | `unsigned ThreadProc(obj)` | TLS slot 0x30, store thread id at +8, set running flag, call vtable+0x18 (`Run`) |

### 2.11 Timer.cpp (16)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 38290/382D0 | `~Timer` / `~TimerQueue` | free wheel/heap, fire/Release pending timers |
| 38400 | `bool TimerQueue::Initialize(q,resolutionMs,bucketCount)` | allocate `bucketCount*0x18` wheel, init indices |
| 384E0 | `void TimerQueue::Update(q,list*)` | advance one wheel slot, dispatch due timers, promote heap entries |
| 38680 | `bool TimerQueue::Add(q,delayMs,Timer*)` | bucket = (cursor + delay/resolution) % bucketCount; else push min-heap |
| 387A0 | `bool TimerQueue::Remove(q,Timer*)` | log error when `timer->index < 0`, else unlink |
| 38890/38900 | `unlink` / `fire bucket` | list surgery, call vtable+0x40 on fire |
| 38970 | `void PushHeap(q,delay,Timer*)` | set absolute due tick, sift up |
| 38A90/38B20/38BB0/38CA0/38D50 | heap/vector helpers | clear, reserve, copy, sift down |
| 38DA0/38DD0 | `Timer::ctor` / `Timer::SetTime` | vtable 8EF20/8EF40, `GetLocalTime`, store callback/arg |
| 38E30..38EA0 (vtable slots) | timer virtuals | vtable `8EF20` |

### 2.12 DelayedRelease.cpp (21, mixed responsibilities)

| RVA | Inferred signature | Purpose |
|---|---|---|
| 34EF0 | `bool DelayedRelease::Enqueue(cs,deadlineTick,objA,objB)` | allocate 0x30 node, forge an `RTL_CRITICAL_SECTION_DEBUG` intrusive list node, AddRefs, push under CS |
| 35020 | `void DelayedRelease::Flush(cs,nowTick)` | detach expired nodes, build job object (vtable 8E130), `PostQueuedCompletionStatus`; inline drain on failure |
| 35180 | `void DelayedRelease::FlushAll(cs)` | detach all nodes and drain inline |
| 351C0 | `void DelayedRelease::Drain(node*)` | call callback (slot `param_1[2]`), release both refs, free nodes |
| 35380/353B0 | delayed-release job ctor / `HandleEvent` | vtable 8E130 (+0x20 sub_34EE0 = event class, +0x28 sub_353B0) |
| 353E0/35460/35520 | console base / `WindowConsole::ctor` / dtor | CS with 4000 spin count, console attributes/title |
| 35450 | `void noop(void)` | pure no-op vtable slot |
| 35570/355B0/355D0/35610/35650/35690/356C0/357B0 | console API | Ctrl-C handler, SetConsoleTextAttribute, SetWindowTextW, `vwprintf`, SetEvent, log writing |
| 35810 | `int GetHostNameEx(wchar_t* out)` | WSAStartup, `gethostname`, strip at first '.' |
| 35970 | `int GetAllIpAddresses(LPCWSTR host,int* count,u32* out)` | getaddrinfo (AF_INET) + gethostbyname + `GetAdaptersAddresses(AF_INET,GAA_FLAG_INCLUDE_PREFIX,..)` with 3 retries on ERROR_BUFFER_OVERFLOW(111); dedups IPv4 addresses |
| 35C90 | `StateCarrier* ctor` | vtable 8E560, zero +0x1F8/+0x1F9 |

## 3. Data structures

### 3.1 Session (RVA 2C990/2CD70; vtable `PTR_FUN_7ff6bfa2bfb0` = 0x8BFB0)

| Offset | Type | Meaning / evidence |
|---|---|---|
| +0x00 | vptr | 8BFB0 (dtor 2C970, AddRef 1100, RemoveFromPort 2E3D0, Release 1110, EventClass=3 (152F0), OnEvent 2D870) |
| +0x08 | `u32` | initialized flag / refcount base (`+0x0C=1`, `+0x10=10` tag) |
| +0x18 | `CRITICAL_SECTION` | embedded session lock (used by send, recv start, connect-complete) |
| +0x40 | `Connection*` | at session+0x188; `+8` of it = socket |
| +0x48 | `SessionSendBuffer*` | manager at session+0x1A0 |
| +0x50 | `u32` | state: 0 idle, 1 closing/send pending, 2 closed, 3 connecting, 4 reconnect scheduled, 5 connected |
| +0x54 | `u32` | reconnect option; 2 enables reconnect |
| +0x58 | `u8` | `recvPending` (set by StartRecv, cleared in OnFailedEvent for 0x10) |
| +0x59 | `u8` | `sendPending` ("something remain to send") |
| +0x5A | `u8` | connect/reconnect in-progress flag (cleared on connect complete, set in reconnect path) |
| +0x68 | `u64` | session id = `portId<<32 | slotIndex` |
| +0x74 | `u32` | successful-connect counter |
| +0x78 | `u32` | max framed packet size (clone of PacketUtil's vtable+0x20; 4000 in this build - see 6) |
| +0x80 | `u64` | last activity = `GetTickCount64() - daemonBaseTime(+0x38)` |
| +0x88 | `u64` | packed diagnostic bitmap (`index>>2` byte, `index&3` bit) |
| +0x90 | allocator | TLS memory-manager wrapper used by concatenater clone |
| +0xB8 | `Port*` | owning port |
| +0xC0 | `Channel*` | bound channel; non-null & `+0xD0==0` = authenticated |
| +0xD0 | `u8` | "unbound/closing" flag |
| +0xD8 | `ConnectionCtx*` | reconnect address context (socket at +0x30, ip +0x3C, port +0x3A, retry count +0x58) |
| +0xE0 | `RecvCtx*` | recv context at session+0x1000 (see 3.2) |
| +0xE8 | `PacketHandlerUtil*` | cloned from port's handler at +0xF0; vtable+0x20 = max packet bytes, +0x28 = parse one packet |
| +0xF0 | `FragmentPacketConcatenater*` | per-session clone (assert on double set) |
| +0xF8 | `Timer*` | reconnect timer handle |
| +0x100 | `u32` | option word copied from Initialize arg 4 |
| +0x108 / +0x120 | `u64` | send-context fields passed to `FUN_7ff6bf9d6490` (packet splitter) |
| +0x188 | `Connection` | embedded (socket @+0x08, ip @+0x10, port @+0x14) |
| +0x1A0 | `SessionSendBuffer` | two-buffer send queue (manager pointer also at +0x48) |
| +0x1E0 | `void*` | copy of +0xE8 |
| +0x800 | arena | 2 x 0x3F0-byte send-buffer backing storage |
| +0x1000 | `RecvCtx` | embedded recv context (pointer also at +0xE0) |

**RecvCtx** (base = session+0x1000): +0x08 OVERLAPPED; +0x20 event class; +0x38 WSABUF.len;
+0x40 WSABUF.buf; +0x48 bytes received (written by IOCP); +0x4C raw receive buffer, capacity
`0xFA8` bytes. WSABUF pointer passed to `WSARecv` is `RecvCtx+0x30` (i.e. `+0x08 + 0x28`).
**ConnectionCtx** (reconnect): +0x30 socket; +0x38 `sockaddr_in`; +0x48 flag;
+0x50 deadline tick (relative to daemon base time); +0x58 attempt counter (closes socket when >6).

### 3.2 Port / SessionPool

**Port** (0x80-byte object, `Network` allocates via MemoryManager vtable+0x18):

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | `u32` | port id (1..24) |
| +0x04 | `u16` | listen port number (network order later via `ntohs`) |
| +0x08 | `HANDLE` | IOCP handle (copied from Network+0xD8) |
| +0x10 | `u8` | opened flag (StartPort=1, StopPort=0) |
| +0x11 | `u8` | initialized flag (set 1 by OpenPort) |
| +0x12 | `u8` | TCP_NODELAY-disable flag (from Port config: 0 => enable no-delay) |
| +0x18 | `u32` | capacity (max sessions) |
| +0x1C | `u64` | config/generic pointer |
| +0x20 | `u32` | internal port type (0/1/2) |
| +0x28 | `CRITICAL_SECTION` | protects the session-pointer array |
| +0x50 | `Session**` | session array (capacity entries) |
| +0x58 | `SessionPool*` | pool / allocator |
| +0x60 | `Listener*` | listener object (0x6428 bytes) when listenPort != 0 |
| +0x70 | `HandlerManager*` | channel manager; vtable+0x18 OnAccept, +0x20 OnConnect, +0x28 OnClose, +0x30 PacketHandler |
| +0x78 | `PacketHandlerUtil*` | prototype cloned into each session (`+0xE8`) |

**SessionPool** (at Port+0x58, vtable 0x90200 / destructor 0x901E0):

| Offset | Meaning |
|---|---|
| +0x00 | vptr |
| +0x0C | ref count (1) |
| +0x10 | tag (10) |
| +0x1C | initialized bool |
| +0x1D | "use protected deque" bool |
| +0x20 / +0x28 | free-list head / tail (`Session+0x60` used as next pointer) |
| +0x30 | CRITICAL_SECTION (list lock) |
| +0x58 | element size (`sizeof(Session)`) |
| +0x60 | VirtualAlloc chunk size |
| +0x68 / +0x70 | current allocation pointer / chunk end |
| +0x78 | CRITICAL_SECTION (chunk lock) |
| +0xA0..+0xC8 | intrusive deque of returned (PAGE_NOACCESS) sessions |

**Listener** (0x6428 bytes; vtable 0x90940):

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | vptr | dtor 3D430, AddRef 1100, logger 3350, Release 1110, EventClass=2 (59830), OnAccept 3D780 |
| +0x18 | `Port*` | owner |
| +0x20 | `SOCKET` | listen socket |
| +0x28 + i*0xC8 | accept slot i (128 slots) | see below |

**Accept slot i** (stride 0xC8 = 200, initialized at Listener+0x28):

| Offset in slot | Meaning |
|---|---|
| +0x00 | `OVERLAPPED` (completion context) |
| +0x20 | `u32` context marker = 2 (asserted by OnAccept) |
| +0x28 | `u32` slot index |
| +0x30 | `SOCKET` accept socket (INVALID_SOCKET until first use) |
| +0x38 | address buffer for AcceptEx/GetAcceptExSockaddrs |
| +0xBC / +0xC0 | `u32` local / remote address lengths, both 0x20 |

### 3.3 Channel base (vtable 0x8D010)

| Offset | Meaning |
|---|---|
| +0x00 | vptr: +0 dtor(31970), +8 AddRef, +10 log-forward(3350), +18 Release, +20 Bind(31A20), +28 Detach(31AE0), +30 GetSession(31C90), +38 `_purecall` (PacketHandler/GetIdleTime abstract) |
| +0x18 | bound `Session*` (AddRef'd) |
| +0x21 | `u8` "no session / invalid" flag; GetSession returns 0 when set |
| +0x28 | `u8` flag used by Detach (immediate vs delayed) |
| +0x2C.. | derived-class state (channel managers add CS + handler tables at +0x08..+0x68) |

### 3.4 Connection (embedded at Session+0x188; vtable 0x90468, one slot: dtor 3C960)

| Offset | Meaning |
|---|---|
| +0x00 | vptr |
| +0x08 | `SOCKET` (INVALID_SOCKET = -1 when closed) |
| +0x10 | remote IPv4 address (`in_addr.S_un`) |
| +0x14 | remote port (network order; `ntohs` at use) |
| +0x30 | WSABUF array pointer for AsyncRecv (set to recvctx+0x30) |
| +0x48 | current send-buffer pointer |
| +0x50 | send state used by `OnSendComplete` (1 / 5) |
| +0x59 | send-pending flag |

### 3.5 ThreadFreePacketPump (vtables 0x61FF0 pump, 0x62028 packet job, 0x62060 fragment job)

| Offset | Pump object (0x61FF0) | Packet job (0x62028) | Fragment job (0x62060) |
|---|---|---|---|
| +0x00 | vptr 61FF0 | vptr 62028 | vptr 62060 |
| +0x0C | ref count 1 | ref count 1 | ref count 1 |
| +0x10 | tag 10 | tag 10 | tag 10 |
| +0x18 | `EventClass()` = sub_13E0 returns `*(u32*)(this+0x18)`; jobs set it to **0x80** (sub_19D0/1C10) | same (0x80) | same (0x80) |
| +0x20 | - | job id = `++g_pumpSequence` (logged as `%I64u`) | job id |
| +0x28 | `_purecall` (no handler) | `Handle` = sub_16D0 | `Handle` = sub_1910 |
| +0x30 | `SetHandler` = sub_1490 | `SetHandler` = sub_1490 | `SetHandler` = sub_1490 |
| +0x38 | `CreatePacketJob` = sub_1560 | `CreateFragmentJob` = sub_1790 | - |
| +0x28 (data) | `Session*` | `Session*` | `Session*` |
| +0x30 (data) | handler fn | handler fn | handler fn |
| +0x38 (data) | - | `Packet*` | `FragmentPacket*` |

Jobs are refcounted IOCP completion keys; `PostQueuedCompletionStatus(iocp, 0, job, NULL)` is
what wakes a worker, which then calls `job->vtable[5](job, overlapped=NULL, bytes=0)`.

### 3.6 TimerQueue / Timer

**TimerQueue** (at Daemon+0x718):

| Offset | Meaning |
|---|---|
| +0x00 | vptr (8EF20/8EF40 pair in vtable 8EF20) |
| +0x08 | `u32` resolution in ms (`delay/resolution` = wheel ticks) |
| +0x10 | CRITICAL_SECTION |
| +0x38 | `u32` bucket count (wheel size) |
| +0x40 | `Timer**` wheel array (`bucketCount*0x18` bytes) |
| +0x48 | `u32` current bucket cursor |
| +0x50 / +0x58 / +0x60 | min-heap vector begin / end / capacity (8-byte pointers) |

**Timer** (each slot in wheel is a 0x18-byte head with `+8` head, `+0x10` tail, `+0` index):

| Offset | Meaning |
|---|---|
| +0x00 | vptr (8EF20) |
| +0x08/+0x10 | prev/next intrusive links |
| +0x18 | absolute due tick (`currentTick + delayMs`) |
| +0x20/+0x28 | next/prev for heap or bucket chain |
| +0x30 | `u32` due tick used for heap comparison |
| +0x34 | `u8` in-heap flag |
| +0x3C | `u32` bucket index (-1 when not in wheel) |
| +0x40 | virtual `HandleEvent` (vtable+0x40) |
| +0x68 | `SYSTEMTIME` (GetLocalTime) |
| +0x78/+0x80/+0x88 | callback arg / callback / extra word |

### 3.7 Delayed-release node / job

Node = 0x30 bytes overlaid on `RTL_CRITICAL_SECTION_DEBUG`:

| Offset | Meaning |
|---|---|
| +0x00 | `next` (forged `DebugInfo` list) |
| +0x08 | `CriticalSection` field reused as **deadline tick** |
| +0x10 | `callback` (usually `Channel::UnbindIfEqual` = 31C30) |
| +0x18 | `ref1` (channel) |
| +0x20 | `ref2` (session / second ref) |
| +0x28 | `ref3` (usually 0) |

Job object at vtable 8E130: +0x0C refcount 1, +0x10 tag 10, +0x18 event class
(`sub_34EE0`), +0x20 `Flush`, +0x28 `HandleEvent` (353B0 drains the node list).

### 3.8 Vtable summary (RVA -> slots)

| Vtable | Slots (+0,+8,+10,+18,+20,+28,+30,+38) |
|---|---|
| 8BFB0 Session | 2C970, 1100, 2E3D0, 1110, 152F0(returns 3), 2D870, - , - |
| 90940 Listener | 3D430, 1100, 3350, 1110, 59830(returns 2), 3D780, - , - |
| 90468 Connection | 3C960 only |
| 90678 IoWorker | 2AF40, 3D0F0, 3D040("IoWorker"), 3D110(Run), 3D410 |
| 8D010 Channel | 31970, 1100, 3350, 1110, 31A20, 31AE0, 31C90, 5BB60(_purecall) |
| 90200 SessionPool | 3B850, 1100, 3B6D0, 1110 |
| 61FF0 Pump | 13F0, 1100, 3350, 1110, 13E0(event id), 5BB60, 1490, 1560 |
| 62028 PacketJob | 1560, 1100, 3350, 1110, 13E0, 16D0, 1490, 1790 |
| 62060 FragJob | 1790, 1100, 3350, 1110, 13E0, 1910, 1490 |
| 8E130 DelayedRelease job | 35380, 1100, 3350, 1110, 34EE0, 353B0 |
| 8EF20 Timer | 8DA0, 1100, 3350, 1110, 8E50, 8E80, 8D90, 8EA0 |
| 8C5B0 FragmentConcatenater | 2EE00(dtor), _purecall, _purecall, _purecall, 24F0(Clear), _purecall, 2EF30(Clone) |
| 7ED20 PacketBufferHandler | 46F10, 34930(Clone), 34980, 35450, 59830(returns 2), 349B0(parse packet), 34A70 |

## 4. Externally visible behaviour

### 4.1 Configuration keys / defaults (`rankingd.config.xml`)

| XML key | Config offset | Default / meaning |
|---|---|---|
| `worker-thread` | +0x30 | 0 = system recommend = `2 * processorCount` (dump: 8 CPUs => 16 workers) |
| `world-listen-port` | +0x44 | game/world listen port (live: 22501) |
| `infogate-listen-port` | +0x48 | infogate listen port (live: 22502) |
| `manage-listen-port` | +0x4C | management listen port (live: 32500) |
| (internal session count) | +0x34 | 0 = default internal session count; game port maxSessions = value+1 when non-zero |
| `timer-max-time` | +0x74 | seconds; daemon main loop uses 600-second alignment |
| `timer-interval` | (daemon timer) | msec resolution for TimerQueue |

Other keys present in the same descriptor table: `ch-count-one-time`, `max-ranking-count`,
`max-ranking-list-count-per-contents`, `service-world-id`, `dump-type`, `max-world`,
`transaction-log-path`, `config-path`, `log-path`, `cert-file`, `data-path`, `root-path`.
The default per-type session caps in `.rdata` at RVA `0x8CEB8` are `[10000,10000,16,16]`;
for types 2/3 the effective default is `max(workers*2+1, 16)`.

### 4.2 Socket options and IOCP

* All sockets: `WSASocketW(AF_INET=2, SOCK_STREAM=1, IPPROTO_TCP=6, NULL, 0, WSA_FLAG_OVERLAPPED=1)`.
* Listener: `setsockopt(IPPROTO_TCP=6, TCP_NODELAY=1, TRUE,4)` unless
  `Port+0x12 != 0`; `bind(0.0.0.0:htons(port))`; `listen(socket,128)`; socket associated with
  the global IOCP, completion key = `Listener*`.
* Accepted socket: `SO_UPDATE_ACCEPT_CONTEXT` (`setsockopt(SOL_SOCKET=0xFFFF,
  SO_UPDATE_ACCEPT_CONTEXT=0x700B, listenSocket, 4)`); also `SO_DONTROUTE (0x1002)=0` and
  `SO_BROADCAST (0x1001)=0` on the *listen* socket in CompleteAccept (pseudo-C uses
  `Listener+0x58`, which is actually the accept-socket slot area - UNVERIFIED which socket).
* Connect socket: `SO_LINGER(0x1002)=0`, `SO_BROADCAST(0x1001)=0`, optional TCP_NODELAY,
  `bind(0.0.0.0:0)`; `ConnectEx`; `SO_UPDATE_CONNECT_CONTEXT (0x7010)` on completion.
* IOCP worker `GetQueuedCompletionStatus` timeout = **1000 ms**; terminal wait = **2000 ms**
  before `TerminateThread`; crypto counter set to **4000**.

### 4.3 Timings / limits

| Quantity | Value | Evidence |
|---|---|---|
| AcceptEx slots per listener | 128 (0..127; loop stops at 0x80) | sub_3D4A0 |
| Listen backlog | 128 | `listen(s,0x80)` |
| Recv buffer capacity | 0xFA8 = 4008 bytes | sub_2D780/2D870 |
| Max framed packet length | 2..4000 bytes (0xFA0) | sub_349B0 |
| Send WSABUF capacity | 42 initial, doubles | sub_3B280/3B3E0 |
| Reconnect delay | 5000 msec, fixed | sub_2D170/2D370 |
| Max connect retries | socket closed when counter > 6 | sub_2D370 |
| Timer queue resolution | config `timer-interval` msec | sub_38400/38680 |
| Delayed release | deadline tick compared to now with a CS-stored threshold (UNVERIFIED exact value) | sub_35020 |
| Packet pump event id | 0x80 | sub_19D0/1C10, job +0x18 |
| Timer daemon tick | config `timer-interval` ms, 600 s day-rollover check | Daemon.cpp 1123-1191 |

### 4.4 Session id / slot scheme

`sessionId = ((u64)portId << 32) | slotIndex` (`CONCAT44(*port, index)` in sub_3C3F0),
slotIndex allocated round-robin with `next = (slot+1) % capacity` over `Port+0x50`; creation
logs `session-id:%I64x` (e.g. `200000001`), removal logs the same. Port id space is 1..24.

### 4.5 Log / assert messages (verbatim format strings and triggers)

Level 0 = error/crash, 1 = debug, 3 = notice (as established by the channel report).

**Network.cpp**

| Line | Level | Format / trigger |
|---|---|---|
| 0x34 | 0/assert | `== CRASH == ASSERT CRASH` - `g_network` already set in ctor |
| 0x50 | 0/assert | `== CRASH == ASSERT CRASH` - Initialize called with no g_network |
| 0x59 | LogWrite0 | `CreateIoCompletionPort` - IOCP creation returned 0 or -1 |
| 0x60 | 0 | `Worker Thread Initialize Error` - worker init failed |
| 0x67 | 0 | `Crypt Module initialized failed(%d)` (arg 4) - crypto counter already > 0 |
| 0xAA/0xAF/0xB1 | 0/assert | `== CRASH == ASSERT CRASH` - id==0 / type not in {2,3} / port slot occupied |
| 0xD1/0xD7 | 0/assert | `== CRASH == ASSERT CRASH` - Start/Stop of nonexistent port |
| 0x152/0x156 | 0/assert | `== CRASH == ASSERT CRASH` - Create with singleton set / allocation failed |
| 0x15A | LogWrite0 | `WSAStartup` |
| 0x192/0x19D/0x1AA/0x1B7/0x1C4 | LogWrite0 | `WSASocket()` / `WSAIoctl()` for AcceptEx / GetAcceptExSockaddrs / ConnectEx / DisconnectEx |
| 0x14A (Port.cpp) | 0 | `Initialize first!` - opening a listening port with no Listener |

**Listener.cpp**

| Line | Level | Format / trigger |
|---|---|---|
| 0x22 | 0/assert | `== CRASH == ASSERT CRASH` - listen socket already valid |
| 0x29 | LogWrite0 | `WSASocket()` |
| 0x34/0x52 | LogWrite0 | `bind()` (0x52 is actually a failed `listen()`) |
| 0x3E | LogWrite0 | `setsockopt(), TCP_NODELAY, TRUE` |
| 0x4B | LogWrite0 | `CreateIoCompletionPort()` |
| 0x77 | 0/assert | `== CRASH == ASSERT CRASH` - completion context != 2 |
| 0x90 | LogWrite0 | `[listener], handle failed event received, port:%d, id:%u, socket:%I64x, internal:%I64x` |
| 0xA0 | LogWrite0 | `WSASocket()` for an accept slot |
| 0xAE | LogWrite0 | `AcceptEx()` unless error == WSA_IO_PENDING (997) |
| 0xBA | 0/assert | `== CRASH == ASSERT CRASH` - slot index > 0x7F |
| 0xBE | 0 | `[listener], port is not opened, id:%d, port:%d` |
| 0xC5 | LogWrite0 | `setsockopt()` - SO_UPDATE_ACCEPT_CONTEXT failed |
| 0xE0 | 0 | `[listener], cannot make new session, port:%d, remote-address:(%s:%d)` |

**Connection.cpp**

| Line | Level | Format / trigger |
|---|---|---|
| 0x2E/0x67 | 0/assert | `== CRASH == ASSERT CRASH` - socket already assigned in Accept/Connect |
| 0x32 | 0 | `[connection], Accept failed, invalid parameter SOCKET:0x%I64x, ipaddress:%d, port:%d` |
| 0x39/0x7A | LogWrite0 | `CreateIoCompletionPort` |
| 0x8A | LogWrite0 | `ConnectEx()` (997 tolerated) |
| 0x97 | 1 | `[session], test, reconnect, this:%p, addr:(%s:%d)` |
| 0xA1 | LogWrite0 | `setsocketopt()` (note the typo in the original) |
| 0xBE | LogWrite0 | `WSARecv()` |
| 0xE1 | LogWrite0 | `WSASend()` |
| 0xFB | LogWrite0 | `WSASocket()` |
| 0x108 | LogWrite0 | `setsockopt(), setup TCP_NODELAY opt failed` |
| 0x114 | LogWrite0 | `bind()` |

**Port.cpp**

| Line | Level | Format / trigger |
|---|---|---|
| 0x2B | 0 + assert | `== CRASH == [port], not cleared, id: %d` |
| 0x36 | 0 + assert | `== CRASH == [port], session pool is already initialized, id: %d` |
| 0x59/0x85 | 0 | `[port], cannot make session, id: %d` |
| 0x95 | 0 + assert | `== CRASH == [port], invalid session in removing, id: %d` |
| 0xD8/0xEF/0x1C2/0x1C5 | 0/assert | `== CRASH == ASSERT CRASH` |
| 0x1DC | 1 | `[session], removed, port-id:%u, session-id:%I64x, session:%p` |
| 0x25D | 0 | `Session List if full, %d` |
| 0x288 | 1 | `[session], created, port-id:%u, session-id:%I64x, session:%p` |
| 0x283 | 0 | `[port], Cannot find empty slot in session list, id: %d` |

**Session.cpp**

| Line | Level | Format / trigger |
|---|---|---|
| 0x1C0 | 0 | `[session], Connection::Accept failed, id:%I64x, this:%p, error:%d` |
| 0x1CC | 0 | `[session], OnAccept failed, id:%I64x, this:%p` |
| 0x1D7 | 1 | `[session], accepted from, port id: %u, session id:%I64x, this:%p, ip:%s, port:%d, socket:%p` |
| 0x203/0x254 | 1 | `[session], trying to reconnect after %d msec, id:%I64x, this:%p, addr:(%s:%d)` (arg 5000) |
| 0x207/0x23A | 0 | `[session], network module is terminated; cancel reconnect, id:%I64x, this:%p` |
| 0x20D | 0 | `[session], cannot reconnect session; option is not set or no timer, id:%I64x, this:%p` |
| 0x213 | 0 | `[session], connect is alive; cannot reconnect, id:%I64x, this:%p, state:%d` |
| 0x219 | 1 | `[session], connect timeout, id:%I64x, this:%p` |
| 0x224/0x25A | 0 | `[session], reconnect failed; add to global timer error, id:%I64x, this:%p` (+`, error:%d` at 0x25A) |
| 0x240 | 0 | `[session], invalid state; cancel reconnect, id:%I64x, this:%p, state:%d` |
| 0x281 | 1 | `[session], something remain to send, id:%I64x, this:%p` |
| 0x292 | 1 | `[session], close called; stop reconnect, id:%I64x, this:%p, state:%d, result:%s` (`true`/`false`) |
| 0x2B1 | 1 | `[session], close called; remove session, id:%I64x, this:%p, state:%d` |
| 0x2B6 | 1 | `[session], close called; don't remove session, id:%I64x, this:%p, state:%d` |
| 0x2C8 | 1 | `[session], recv error, not connected, id:%I64x, this:%p, state:%d` |
| 0x2D3 | 0 | `[session], recv error; Connection::AsyncRecv failed, id:%I64x, this:%p, error:%d` |
| 0x2F8 | 0 | `[session], recv zero; socket has closed, id:%I64x, this:%p` |
| 0x2FD | 0 | `[session], invalid received size, id:%I64x, this:%p, bytes:%d` |
| 0x303 | 1 | `[session], handle packet failed, id:%I64x, this:%p` |
| 0x308 | 1 | `[session], next recv error, id:%I64x, this:%p, error:%d` |
| 0x31A | 1 | `[session], next send error, id:%I64x, this:%p, error:%d` |
| 0x324 | 0 | `[session], CompleteAsyncConnect failed, id:%I64x, this:%p, error:%d` |
| 0x332 | 0 | `[session], OnConnect failed, id:%I64x, this:%p` |
| 0x342 | 0 | `[session], first recv error, id:%I64x, this:%p, error:%d` |
| 0x34A/0x38C | 0 + assert | `== CRASH == [session], invalid event, id:%I64x, this:%p, context:%d` |
| 0x3C4 (Packet.cpp) | 0 | `[session], packet handler failed, id:%I64x, this:%p, port-running:%s` |
| 0x3D2 (Packet.cpp) | 0 | `[session], clear recv buffer error, id:%I64x, this:%p` |
| 0x495/0x49B | 0 + assert | `== CRASH == [session], packet concatenater parameter is NULL / is already set, id:%I64x, this:%p` |
| 0x4E6 | 0 | `[session], cannot send packet; not connected, id:%I64x, this:%p, state:%d, socket:%I32x` |
| 0x4F0 | 0 | `[session], cannot send packet; async send failed, id:%I64x, this:%p, state:%d, socket:%I32x, error:%d` |

**SessionBuffer.cpp**: 0x5E `== CRASH == [session], send parameter is invalid, count %d, pbufferList: %p`;
0xA3 `== CRASH == [session], cannot remove send buffer; curSendingList is NULL, session-id:%I64X,
sent-size:%u, context-buffer:0x%p, context-buffer-count:%d`; 0xD8
`== CRASH == [session], SessionSendBuffer Initialize error`.

**IoWorkerThread.cpp**: 0x28 assert crash; 0x59 `[worker], run flag has off; stop, id: %d`;
0x62 `[worker], catch terminiate event, id: %d`; 0x6D `[worker], event object handle failed, id: %d`;
0x82 `[worker], IOCP error, error: %d` (suppressed for 0x102 = WAIT_TIMEOUT); 0x87
`[worker], stopped, id: %d`.

**ThreadFreePacketPump.cpp** (all source `..\Economy\Shared\ThreadFreePacketPump.cpp`):

| Line | Level | Format / trigger |
|---|---|---|
| 0x26 | 0 + assert | `== CRASH == [packet-pump], 0x%016I64X, invalid parameter, session:0x%p, handler:0x%p` |
| 0x46 | 0 + assert | `== CRASH == [packet-pump], 0x%016I64X, invalid parameter, session:0x%p, packet:0x%p, handler:0x%p` |
| 0x57/0x5D | 1 | `[packet-pump], handle start/end, %I64u, session:0x%016I64X, command:%d` (packet job; command = `*(short*)(packet+8)+2`) |
| 0x79 | 0 + assert | `== CRASH == [packet-pump], ... fpc:0x%p, handler:0x%p` |
| 0x8A/0x90 | 1 | same handle start/end for fragment job (command = `*(short*)(fpc+0x60)`) |
| 0xAC | 0 + assert | `== CRASH == [packet-pump], 0x%016I64X, invalid parameter, session:0x%p, packet:0x%p, handler:0x%p` |
| 0xB3 | 0 | `[packet-pump], pump packet fail; init pump fail, event-id:%u, iocp:%I64u, session:0x%016I64X, cmd:%d` (event id 0x80) |
| 0xBB / 0xF4 | 1 | `[packet-pump], post, %I64u` (job sequence number) |
| 0xC0 | 0 | `[packet-pump], post packet pump fail; switch to dedicated thread handing, event-id:%u, iocp:%I64u, session:0x%016I64X, cmd:%d` |
| 0xD9 | 0 | `[packet-pump], concatenate fragment packet fail, event-id:%u, iocp:%I64u, session:0x%016I64X, cmd:%d` |
| 0xE3 | 0 | `[packet-pump], fragment packet concatenater copy fail, ...` |
| 0xEC | 0 | `[packet-pump], pump fragment packet fail; init pump fail, ...` |
| 0xF9 | 0 | `[packet-pump], post fragment packet pump fail; switch to dedicated thread handing, ...` |
| 0x106 | 0 + assert | `== CRASH == [packet-pump], invalid parameter, event-id:%u, iocp:%I64u, session:0x%p, packet:0x%p, cmd:%d, offset:%d, PH:0x%p, fragmentPH:0x%p` |

**Channel.cpp**: 0x35 assert crash; 0x44 level 0
`Channel(%p, %I64X), session(%p, %I64X), removing session(%p, %I64X)` (only when the session
being removed differs from the currently bound one).

**Timer.cpp**: 0x29/0x9B/0xB7 assert crash; 0xC4 level 1
`TimerQueue::Remove() Error, timer index = %d` (timer index < 0).

**DelayedRelease.cpp**: 0x29 level 0
`[delayed release], allocation failed, callback:%p, ref1:%p, ref2:%p, ref3:%p`;
RefCntObject.h 0xA7 assert `== CRASH == [ref obj], cannot remove reference count, ...`.

### 4.6 Complete Winsock / Win32 call inventory

Winsock (WS2_32): `WSAStartup`, `WSACleanup`, `WSASocketW`, `bind`, `listen`, `accept` (none here),
`AcceptEx`*, `GetAcceptExSockaddrs`*, `ConnectEx`*, `DisconnectEx`* (resolved only), `WSAIoctl`,
`WSARecv`, `WSASend`, `closesocket`, `setsockopt`, `getsockname`, `gethostname`, `gethostbyname`,
`getaddrinfo`, `freeaddrinfo`, `inet_addr`, `inet_ntoa`, `ntohs`, `WSAGetLastError`, `htons`,
`GetAdaptersAddresses`, `GetAdaptersInfo` (Crypto.cpp). `* = extension pointer via WSAIoctl`.
Kernel32: `CreateIoCompletionPort`, `GetQueuedCompletionStatus`, `PostQueuedCompletionStatus`,
`_beginthreadex`, `WaitForSingleObject`, `TerminateThread`, `CloseHandle`, `CreateEvent`/`SetEvent`,
`InitializeCriticalSection`, `InitializeCriticalSectionAndSpinCount`, `DeleteCriticalSection`,
`EnterCriticalSection`, `LeaveCriticalSection`, `VirtualAlloc`, `VirtualProtect`, `LockFileEx`-style
`LOCK()/UNLOCK()` macro (interlocked), `GetTickCount64`, `GetSystemTimeAsFileTime`, `_time64`,
`_localtime64_s`, `_mktime64`, `GetLocalTime`, `GetCurrentThreadId`, `Sleep`, `GetLastError`,
`PathIsFileSpecW`, `LoadLibraryW`, `GetProcAddress`, `FreeLibrary`, `WideCharToMultiByte`,
`MultiByteToWideChar`, `GetStdHandle`, `GetConsoleScreenBufferInfo`, `SetConsoleTextAttribute`,
`WriteConsoleW`, `GetConsoleWindow`, `GetWindowTextW`, `SetWindowTextW`, `SetConsoleCtrlHandler`,
`vwprintf`, `wprintf`, `CreateFileW`, `memmove` (MSVCR100).

## 5. Algorithms (pseudocode)

### 5.1 Network initialization (30090/30A50/313D0/31550/31690)

```
Network::Create(mgr):
    assert(g_network == null)
    net = mgr.alloc(0xE0)                       // vtable 2CF10 base
    Network::ctor(net)                          // g_iocpWorker = alloc 0x18; g_workerMgr = alloc 0x18
    g_network = net
    WSAStartup(0x0202, &wsaData)
    return net

Network::Initialize(workerCount):
    assert(g_network != null)
    ResolveWinsockExtensions()                  // 4 x WSAIoctl(SIO_GET_EXTENSION_FUNCTION_POINTER)
    g_netRunning = 1
    net.iocp = CreateIoCompletionPort(INVALID_HANDLE_VALUE, 0, 0, 0)
    if (!net.iocp || net.iocp == INVALID_HANDLE_VALUE) { LogWrite0(GetLastError(),"CreateIoCompletionPort"); return false }
    if (!InitWorkers(workerCount)) { LogWrite(0,"Worker Thread Initialize Error"); return false }
    if (g_cryptCounter <= 0) { g_cryptCounter = 4000; CryptModuleInit(); return true }
    LogWrite(0,"Crypt Module initialized failed(%d)",4); return false

InitWorkers(n):
    if n == 0: n = 2 * processorCount            // config "0 is system recommend"
    net.workers = alloc(n*8); net.workerCount = n
    for i in 0..n-1:
        w = alloc(0x48); w.vptr = &IOWORKER_VTABLE
        w.network = net; w.failureHandler = RankingDaemon__FailedEventObjectHandler; w.id = i+1
        ThreadManager::Start(g_workerMgr, w)    // _beginthreadex -> IoWorkerThread::Run
    Sleep(1000); return true
```

### 5.2 Listener / accept (3D4A0, 3D8C0, 3D780, 3D9E0)

```
Listener::Initialize(listener, port, iocp, listenPort):
    assert(listener.listenSocket == INVALID_SOCKET)
    s = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED)
    if s == INVALID_SOCKET: LogWrite0(WSAGetLastError(),"WSASocket()"); return false
    sockaddr_in sin = { AF_INET, htons(listenPort), INADDR_ANY }
    if bind(s,&sin,16) == -1: log "bind()"; closesocket(s); return false
    if port.noDelayDisabled == 0 && setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&one,4) == -1: log; return false
    listener.listenSocket = s; listener.port = port; AddRef(port)
    CreateIoCompletionPort(s, iocp, (ULONG_PTR)listener, 0)
    listen(s, 128)
    for i in 0..127: PostAccept(listener, i)
    return true

PostAccept(listener, i):
    slot = listener + 0x28 + i*0xC8
    if slot.socket == INVALID_SOCKET:
        slot.socket = WSASocketW(AF_INET,SOCK_STREAM,IPPROTO_TCP,NULL,0,WSA_FLAG_OVERLAPPED)
    AcceptEx(listener.listenSocket, slot.socket, slot+0x38, 0, 0x20, 0x20,
             &bytesReceived, &slot.overlapped)     // slot.overlapped.context = 2, .index = i
    if failed && WSAGetLastError() != WSA_IO_PENDING(997):
        LogWrite0(err,"AcceptEx()"); closesocket(slot.socket); return false
    return true

OnAccept(listener, ov):                          // completion key = Listener*
    assert(ov.context == 2)
    success = CompleteAccept(listener, ov)
    if !success && ov.socket != -1: closesocket(ov.socket)
    ov.socket = -1
    PostAccept(listener, ov.index)
    return success

CompleteAccept(listener, ov):
    if port.opened == 0: log "[listener], port is not opened, id:%d, port:%d"; return false
    setsockopt(ov.socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, &listener.listenSocket, 4)
    GetAcceptExSockaddrs(ov+0x38, *(u32*)(ov+0xB8), *(u32*)(ov+0xBC), &local,&localLen,&remote,&remoteLen)
    session = Port::CreateSession(port, peerAddr=*(in_addr*)(remote+4), ntohs(peerPort), opt=*(u32*)(port+0x14))
    if !session: log "[listener], cannot make new session, port:%d, remote-address:(%s:%d)"; return false
    EnterCriticalSection(session.cs)
    ok = Session::StartRecv(session)
    LeaveCriticalSection(session.cs)
    if !ok: Release(session); Port::RemoveBySession(port,session); return false
    Release(session); return true
```

### 5.3 Receive and dispatch (2D780, 2D870, 2DE00, 349B0)

```
Session::StartRecv(s):                            // called with s.cs held or from accept path
    if s.state != 5 || socket == -1 || s.recvCtx == null:
        log(1,"[session], recv error, not connected, ... state:%d"); return false
    ctx = s.recvCtx
    ctx.wsabuf.len = 0xFA8 - ctx.bytesReceived
    ctx.wsabuf.buf = ctx + 0x4C + ctx.bytesReceived
    if !Connection::AsyncRecv(s.connection, ctx+8) :
        log(0,"[session], recv error; Connection::AsyncRecv failed, ... error:%d"); return false
    s.recvPending = 1; return true

OnEvent(s, ov, bytes):                            // completion key = Session*, class 3
    switch ov.context:
    case 3:  // ConnectEx completion
        if !CompleteAsyncConnect(s.connection, s.connectCtx): log CompleteAsyncConnect failed; return false
        s.state = 5; s.connectCtx.deadline = 0; s.connectCount++
        mgr = s.port.handler
        if !mgr.OnConnect(s, s.reconnectFlag): mgr.OnClose(s,...); log OnConnect failed; return false
        EnterCriticalSection(s.cs); ok = StartRecv(s); if ok: s.reconnectInProgress = 0
        LeaveCriticalSection(s.cs)
        if !ok: mgr.OnClose(s,...); log first recv error; return false
    case 0x10:  // WSARecv completion
        if bytes == 0: log(0,"recv zero; socket has closed"); return false
        total = s.recvCtx.bytesReceived + bytes
        if total > 0xFA8 || total == 0: log(0,"invalid received size, bytes:%d"); return false
        s.recvCtx.bytesReceived = total
        if !SessionBuffer::HandlePackets(s): log(1,"handle packet failed"); return false
        if !StartRecvLocked(s): log(1,"next recv error"); return false
        // update diagnostics bitmap from s.diagInfo
    case 0x12:  // WSASend completion
        EnterCriticalSection(s.cs); ok = Connection::OnSendComplete(s.connection)
        LeaveCriticalSection(s.cs)
        if !ok: log(1,"next send error"); return false
    default: log+assert "== CRASH == [session], invalid event ... context:%d"

HandlePackets(s):                                 // sub_2DE00
    ctx = s.recvCtx; consumed = 0
    while ctx.bytesReceived >= s.maxPacketSize:    // i.e. >= 4000
        n = s.packetUtil.parse(s.packetUtil, s, ctx+0x4C+consumed,
                               ctx.bytesReceived, 0xFA8-ctx.bytesReceived, &packet)
        if n < 0: return false
        if n == 0: break                          // partial packet, wait for more bytes
        assert(packet != null)
        ok = s.port.handler.PacketHandler(s, &packet)   // vtable +0x30
        if !ok: log(0,"packet handler failed ... port-running:%s"); return false
        consumed += n
    if ctx.bytesReceived < consumed: log(0,"clear recv buffer error"); return false
    if consumed < ctx.bytesReceived: memmove(ctx+0x4C, ctx+0x4C+consumed, ctx.bytesReceived-consumed)
    ctx.bytesReceived -= consumed
    return true

PacketUtil::parse(handler, session, buf, available, freeSpace, outPacket):   // sub_349B0
    if available <= 1: return 0
    len = *(u16*)buf                              // total byte length incl. header
    if len < 2 || len > 4000: crash "invalid packet size, header->size:%d"
    if len <= available: *outPacket = buf; return len
    return 0                                      // wait for remaining bytes
```

### 5.4 Send path (2E0F0, 2E090, 3AF20, 2E4E0, 2E410, 3B0C0)

```
Session_SendPacket(s, fmt, va_list):
    assert(fmt != null)
    p = TLS scratch Packet (4000-byte buffer at +0x20)
    *(u16*)(p+4) = 2                              // header length = 2 (command follows)
    n = Packet_ComposeFields(p+0x22, 0xF9E, fmt, -1, va)  // varargs begin with command u16
    assert(4000 - *(u16*)(p+4) >= n)
    *(u16*)(p+4) += n
    SplitPacket(p, s.sendCtxA /*+0x108*/, s.sendCtxB /*+0x120*/)   // sub_36490
    EnterCriticalSection(s.cs); Session::AsyncSend(s, &p); LeaveCriticalSection(s.cs)
    Packet_Release(&p)

Session_SendPacketPtr(s, packet):
    SplitPacket(packet+0x10, s.sendCtxA, s.sendCtxB)  // sub_36490: fill WSABUF parts
    EnterCriticalSection(s.cs); Session::AsyncSend(s, &packet); LeaveCriticalSection(s.cs)
    // Session::AsyncSend -> SessionBuffer::AddSendBuffers queues the packets (AddRef)

Session::AsyncSend(s, packetList):
    if s.state != 5 || socket == -1: log cannot send; not connected; return false
    bufList = SessionBuffer::Prepare(s, packetList)
    if bufList != null && !Connection::AsyncSend(s.connection, bufList):
        log cannot send; async send failed; return false
    if bufList != null: s.sendPending = 1
    return true

Connection::OnSendComplete(conn):                 // sub_2E410
    if conn.state in {5,1} && socket valid:
        next = SessionBuffer::RemoveSentBuffers(s) // releases sent packets
        if next != null: WSASend(next WSABUFs,...); s.sendPending = 1
        else if state == 1: s.sendPending = 0; return true
    return state-related result
```
`SessionBuffer::AddSendBuffers` walks `for (p = list; p; p = *(Packet**)(p+0xFD0))`, converts
each packet to one WSABUF (length from `Connection::BuildSendBuffer` vtable+0x30, max `0xFA8`),
stores `{len,buf}` in the descriptor's 16-byte array and the packet pointer in its 8-byte array,
AddRefs the packet, and doubles capacity when `used+1 >= capacity`.

### 5.5 Close / reconnect (2D560, 2D170, 2D370, 2DC80)

```
Session::Close(s, force):
    if s.state == 2 || force:
        s.state = 2; closesocket(s.connection.socket); socket = -1
    else:
        s.state = 1
        if s.sendPending == 0: closesocket(socket); socket = -1
        else: log(1,"something remain to send")
    if s.state == 4 && s.reconnectTimer != null:
        TimerQueue::Remove(globalTimer, s.reconnectTimer)
        log(1,"close called; stop reconnect ... result:%s")
    else if s.state != 0 && !s.recvPending && !s.sendPending && !s.reconnectInProgress && socket == -1:
        s.connectCtxBusy = 0; SessionBuffer::Clear(s.sendBuffers); s.state = 0
        if s.reconnectOption == 2 && TryReconnect1(s): return true
        log(1,"close called; remove session ...")
        return true                                // caller removes from port
    log(1,"close called; don't remove session ..."); return false

TryReconnect1(s):
    log(1,"trying to reconnect after 5000 msec ... addr:(%s:%d)")
    if !g_netRunning: log network terminated; return false
    if s.reconnectOption != 2 || s.reconnectTimer == null:
        log cannot reconnect; option is not set or no timer; return false
    if s.state != 0: log connect is alive; return false
    if connectCtx.deadline > 0 && deadline - (now-baseTime) < 1: log connect timeout; return false
    s.state = 4
    if s.connectCount == 0: return TryReconnect2(s)
    if TimerQueue::Add(globalTimer, 5000, s.reconnectTimer) return true
    log reconnect failed; add to global timer error; return false

TryReconnect2(s):
    if !g_netRunning: log network terminated; return false
    if s.state != 4: log invalid state; return false
    connectCtx.retryCount++
    if retryCount > 6: closesocket(connectCtx.socket); reset to -1; retryCount = 0
    s.state = 3; s.reconnectInProgress = 1; connectCtx.connected = 0
    if Connection::ConnectAndAssociate(s.connection, connectCtx, port.noDelayDisabled):
        return true
    s.state = 4; s.reconnectInProgress = 0
    log(1,"trying to reconnect after 5000 msec...")
    if TimerQueue::Add(globalTimer,5000,s.reconnectTimer) return true
    log(0,"reconnect failed; add to global timer error, error:%d"); return false
```

### 5.6 Thread-free packet pump (19D0, 1C10, 1FD0, 16D0/1910)

```
Pump::Dispatch(iocp, session, packet, cmd, offset, normalHandlers, fragmentHandlers):
    assert(iocp != -1 && session && packet && normalHandlers && fragmentHandlers && cmd-offset >= 0)
    if fragmentHandlers[cmd-offset] == null:
        return PostPacket(iocp, session, packet, cmd, normalHandlers[cmd-offset])
    else:
        return PostFragmentPacket(iocp, session, packet, cmd, fragmentHandlers[cmd-offset])

PostPacket(...):
    copy = packet.Clone()                          // vtable +8 of PacketBufferHandler
    FillPacketUtil(copy, header+1, headerLength-2) // clone payload (buf+2)
    job = alloc(0x40); job.vptr = 62028; job.ref=1; job.tag=10
    job.id = ++g_pumpSequence; job.eventId = 0x80  // +0x18
    if !job.Init(session, copy, handler): log B3; Release(copy); Release(job); return false
    log(1,"[packet-pump], post, %I64u", job.id)
    if PostQueuedCompletionStatus(iocp, 0, (ULONG_PTR)job, NULL) == 0:
        log(0,"post packet pump fail; switch to dedicated thread handing ...")
        ok = handler(session, copy); Release(job); return ok
    return true

PacketPumpJob::Handle(job):                        // executed by an IOCP worker
    cmd = *(short*)(packet.buf) + 2
    log(1,"handle start, %I64u, session:..., command:%d", job.id, session.id, cmd)
    job.handler(job.session, job.packet)
    log(1,"handle end, ...")
    return RefCnt_Release(job)

PostFragmentPacket(...):
    concat = session.fragmentConcatenater or Clone(prototype)
    copied = FragmentPacketConcatenater_Add(concat, packet, packetLen)
    if !copied: log D9; return true
    fpc = alloc(0x68); init as FragmentPacket; FragmentPacketConcatenater_Clone(fpc, concat)
    job = alloc(0x40); vptr = 62060; job.eventId=0x80; job.id = ++seq
    if !job.Init(session, fpc, handler): log EC; release fpc/job; return true
    if PostQueuedCompletionStatus(...) == 0:
        log F9; handler(session,fpc); Release(job); return handlerResult
    return true
```
Limits: `cmd-offset` array lookup requires `cmd >= offset`; there is no explicit upper-bound
check in the pump itself (the channel managers do it). Fragment concatenation grows its 4000-byte
buffer by doubling. On `PostQueuedCompletionStatus` failure the handler runs synchronously on the
IOCP worker ("dedicated thread handing").

### 5.7 TimerQueue (38400, 38680, 387A0, 384E0, 38970)

```
TimerQueue::Initialize(q, resolutionMs, buckets):
    assert(q.wheel == null)
    q.resolution = resolutionMs; q.bucketCount = buckets
    q.wheel = alloc(buckets*0x18)                  // each: {index, head, tail}
    for i: q.wheel[i].index = i
    q.cursor = 0

TimerQueue::Add(q, delayMs, timer):
    assert(timer && timer.index == -1)
    EnterCriticalSection(q.cs)
    ticks = delayMs / q.resolution
    if ticks < q.bucketCount:
        idx = (q.cursor + ticks) % q.bucketCount
        append timer to wheel[idx] (tail); timer.index = idx; timer.due = currentTick+delayMs
    else: PushHeap(q, ticks, timer)
    LeaveCriticalSection(q.cs)

TimerQueue::Remove(q, timer):
    EnterCriticalSection(q.cs)
    idx = (int)timer.index
    if idx < 0: log(1,"TimerQueue::Remove() Error, timer index = %d"); return false
    unlink from wheel[idx] if in range else timer.inHeap = 0
    LeaveCriticalSection(q.cs); return true

TimerQueue::Update(q, firedList):                  // called once per main-loop tick
    EnterCriticalSection(q.cs)
    q.cursor = (q.cursor+1) % q.bucketCount
    for each timer in wheel[q.cursor]: set index=-1, append to firedList, AddRef
    for each heap entry with due <= q.cursor + currentTick:
        idx = (q.bucketCount-1 + q.cursor) % q.bucketCount
        move into wheel[idx], set index, AddRef
    LeaveCriticalSection(q.cs)
```
The daemon main loop (Daemon.cpp ~0x1133) waits `waitMs = nextTick - GetTickCount64()`, calls
`DelayedRelease::Flush`, `TimerQueue::Update`, then posts each fired timer to the IOCP as a
completion-key job (`PostQueuedCompletionStatus(iocp,0,timer,NULL)`) and releases it.

### 5.8 DelayedRelease (34EF0, 35020, 351C0)

```
Enqueue(cs, deadlineTick, objA, objB):
    node = alloc(0x30)                             // RTL_CRITICAL_SECTION_DEBUG-shaped
    node.next = cs.header.first
    node.deadline = deadlineTick
    node.callback = Channel::UnbindIfEqual
    node.ref1 = objA; node.ref2 = objB; node.ref3 = 0
    AddRef(objA); AddRef(objB)
    EnterCriticalSection(cs); link node into forged DebugInfo list; LeaveCriticalSection(cs)

Flush(cs, nowTick):                                // called by daemon main loop
    EnterCriticalSection(cs)
    head = null
    while node = cs.DebugInfo:
        if (nowTick - node.deadline) > threshold: break    // threshold is CS-stored; UNVERIFIED exact
        unlink node; append to head
    LeaveCriticalSection(cs)
    if head:
        job = alloc(0x20); job.vptr = 8E130; job.nodeList = head
        if PostQueuedCompletionStatus(g_iocp,0,job,NULL): return
        Release(job); Drain(head)                  // inline fallback
```
`Drain` calls `node.callback(node.ref1,node.ref2,node.ref3)`, then releases ref1/ref2 and frees
each node. The callback `Channel::UnbindIfEqual` clears `session->channel` only if it still
points at that channel, then releases the channel reference.

## 6. Constants, enums, result codes, strings

| Constant | Value | Meaning |
|---|---|---|
| AF_INET / SOCK_STREAM / IPPROTO_TCP | 2 / 1 / 6 | all socket creation |
| WSA_FLAG_OVERLAPPED | 1 | WSASocketW dwFlags |
| SIO_GET_EXTENSION_FUNCTION_POINTER | 0xC8000006 | WSAIoctl for extension pointers |
| WSA_IO_PENDING | 997 (0x3E5) | tolerated by AcceptEx/ConnectEx/WSARecv/WSASend |
| SO_UPDATE_ACCEPT_CONTEXT | 0x700B | accepted socket |
| SO_UPDATE_CONNECT_CONTEXT | 0x7010 | connected socket |
| SOL_SOCKET | 0xFFFF | setsockopt level |
| TCP_NODELAY | 1 | IPPROTO_TCP level |
| SO_LINGER / SO_DONTROUTE / SO_BROADCAST | 0x1002 / 0x1002 / 0x1001 | set to 0 on connect sockets (original naming ambiguous) |
| backlog / accept slots | 128 | listener |
| recv capacity / max packet | 0xFA8 (4008) / 4000 | framing |
| OP_CONNECT / OP_RECV / OP_SEND | 3 / 0x10 / 0x12 | OVERLAPPED+0x20 context codes |
| Listener event class / Session event class / pump event id | 2 / 3 / 0x80 | vtable+0x20 or job+0x18 |
| Port type external -> internal | 0->2, 1->1, 2->1, 3->1 | sub_3BDE0 |
| Session id encoding | portId<<32 | index | sub_3C3F0 |
| Reconnect delay / retry cap | 5000 ms / >6 sockets | sub_2D170/2D370 |
| Worker default | 2 * processorCount | sub_31550 |
| Default session cap | max(2*workers+1,16) for types 2/3 | sub_30E80, table at 0x8CEB8 |
| GetAdaptersAddresses flags | Family=2 (AF_INET), Flags=0x10 (GAA_FLAG_INCLUDE_PREFIX) | sub_35970 |
| ERROR_BUFFER_OVERFLOW | 111 (0x6F) | 3 retries with 0x3C00 buffer |
| WSAStartup version | 0x0202 | sub_313D0, sub_35810, sub_35970 |
| XmlReader interface version | L"13" ("0.0.210.359" expected in error text) | sub_31E50 |

Notable verbatim file names: `rankingd.config.xml`, `XmlReader_sv64.dll`, `infogate-list.config.xml`,
`game-list.config.xml`, `source\Network.cpp`, `source\Listener.cpp`, `source\Connection.cpp`,
`source\Port.cpp`, `source\Session.cpp`, `source\SessionBuffer.cpp`, `source\IoWorkerThread.cpp`,
`..\Economy\Shared\ThreadFreePacketPump.cpp`, `source\Channel.cpp`, `source\Timer.cpp`,
`source\DelayedRelease.cpp`, `source\Thread.cpp`.

## 7. Interfaces used from / provided to other subsystems

**Provided to the application layer**

* `Network::Create/Initialize/OpenPort/StartPort/StopPort/Finalize`, called from
  `RankingDaemon::initNetwork` (sub_164B0), `openListenPort` (sub_170E0) and `shutdown`.
* Port handler-manager vtable used by the framework on every session:
  `+0x18 OnAccept`, `+0x20 OnConnect`, `+0x28 OnClose`, `+0x30 PacketHandler`; managers also expose
  `packet-handler-list` (+0x50) and `cmd-offset` (+0x58) to the pump dispatcher.
* `Session_SendFmt(session,"hh",cmd,value)`, `Session_SendPacketPtr`, `Session_SendPacket`,
  `Session::GetChannel`, `Session::Close` - used by all channel handlers.
* `ThreadFreePacketPump::Dispatch(iocp,session,packet,cmd,offset,PH,fragmentPH)`, called by
  channel managers for async handler rows.
* `TimerQueue::Add/Remove` and `DelayedRelease::Enqueue/Flush` used by jobs and channels.

**Used from other subsystems**

* `MemoryManager` (global `0xA0580`/`0xA0598`/`0xA05A0`): `Allocate` vtable+0x18 (+0x20 realloc,
  +0x28 resize, +0x30 grow, +0x38 free).
* `LogWrite(level,file,line,format,tag,func,args...)` (sub_2BE80) and
  `LogWrite0(file,line,errorCode,function)` (sub_2BF50); `Assert_FailW` (sub_2B220),
  `Assert_FailA` (sub_2FF00).
* `RefCnt_AddRef` (sub_1210), `RefCnt_Release` (sub_12F0), `FUN_7ff6bf9a1070` (base dtor).
* `Packet_Release` (sub_2C170), `Packet_ComposeFields` (sub_35CC0), `Packet_Decompose` (sub_2C7D0).
* `RankingDaemon::FailedEventObjectHandler` (sub_15920) installed as the IOCP failure callback.
* `Daemon` globals: `+0x38` base tick (`GetTickCount64` epoch), `+0x40` timer tick, `+0x48`
  time, `+0x718` TimerQueue, `+0x720` delayed-release CS, `+0x748/+0x750/+0x808/+0x810` managers.

## 8. Open questions / UNVERIFIED

* **UNVERIFIED:** exact semantic names of session states 0/1/2/3/4/5. The transitions are
  known from assembly; the enum labels are inferred from the log text and call order.
* **UNVERIFIED:** whether `Port+0x12` disables TCP_NODELAY or means "internal port"; the
  Listener applies TCP_NODELAY only when that byte is zero.
* **UNVERIFIED:** which socket `setsockopt(0xFFFF,0x1002/0x1001,0)` in `CompleteAccept` really
  targets - pseudo-C uses `Listener+0x58` (the first accept slot), suggesting the accepted
  socket handle is read from the slot, but this was not traced end-to-end in assembly.
* **UNVERIFIED:** the precise threshold used by `DelayedRelease::Flush` (stored in a reused
  CRITICAL_SECTION field, `param_1[1].SpinCount + 4`); the comparison direction is known, the
  unit and configured value are not.
* **UNVERIFIED:** `Port+0x58` is both called "SessionPool" (vtable 90200) and, in
  `Network::OpenPort`'s "Initialize first!" check, the place where a Listener is expected
  (`Port+0x60`). The two views are consistent if Pool is 8 bytes at +0x58 and Listener at +0x60,
  but their exact boundary was not verified against a live object dump.
* **UNVERIFIED:** GUID bytes for the 4th resolved extension pointer
  (`7fda2e11-8630-436f-a031-f536a6eec157`) are recorded from the pseudo-C; it is assumed to be
  DisconnectEx but the pointer is never called.
* **UNVERIFIED:** `maxPacketSize` stored in `Session+0x78` is `4000` only because the concrete
  PacketUtil clone used in this build appears to return 0xFA0; the virtual function itself was
  not identified among the recovered functions.
* **UNVERIFIED:** `WSAEventSelect`/`WSAEnumNetworkEvents` are NOT used by Listener despite the
  task hint; only `AlertSender.cpp.c` uses them.
* **UNVERIFIED:** exact layout of the 0x28-byte `SessionSendBuffer` descriptor beyond the
  fields listed (capacity at +4, count at +8, WSABUF array at +0x10, packet array at +0x18,
  next at +0x20).
* **UNVERIFIED:** meaning of `Session+0x88` diag bitmap bits ("internal address" bitmask) and
  which global table it indexes; only the bit-manipulation arithmetic is known.

## 9. Reconstruction checklist

1. Define `IOCP g_iocp`, `Network` singleton at global `g_network`, arrays `ports[24]`,
   extension function pointers (AcceptEx/GetAcceptExSockaddrs/ConnectEx/DisconnectEx).
2. Implement worker startup with config `worker-thread` (0 -> 2*CPU), `Sleep(1000)` after spawn;
   each worker seeds `srand(id+time(NULL))` and loops with 1000 ms GQCS timeout.
3. Implement IOCP completion keys as refcounted objects with a common header: vptr, refcount @+0x0C,
   tag @+0x10, id @+0x18/0x20, virtual `EventClass()` and `HandleEvent(ov,bytes)`.
4. Implement Listener with 128 accept slots (0xC8 stride), AcceptEx 0 data / 0x20+0x20 addresses,
   997-tolerance, and the log lines at 0xBE/0xE0.
5. Implement Port with session slots `portId<<32|index`, capacity from
   `max(2*workers+1, capTable[type])` unless configured, free-list/arena + PAGE_NOACCESS poison
   deque, and the two creation/removal log lines.
6. Implement Session with fields at the offsets in 3.1, embedded Connection at +0x188, recv
   context at +0x1000 (0xFA8-byte buffer at +0x4C), send queue at +0x1A0, state machine 0..5.
7. Packet framing: u16 total length (2..4000), u16 command; only dispatch complete packets;
   preserve the exact order of checks in `HandlePackets` (bytesReceived >= maxPacketSize first,
   then parse, then handler, then memmove residual).
8. Send path: TLS compose buffer, one WSABUF per packet, two 42-entry buffers, AddRef per queued
   packet, release on completion, "something remain to send" case.
9. Channel Bind/Detach with DelayedRelease to avoid deleting a session/channel on the wrong thread;
   log `Channel(...), session(...), removing session(...)`.
10. ThreadFreePacketPump with event id 0x80 and inline fallback; command extraction from
    `packet.buf[0] + 2` (normal) or `fpc+0x60` (fragment).
11. TimerQueue bucket wheel + min-heap, Timer virtual `HandleEvent`, and the daemon tick that
    posts fired timers through IOCP.
12. Reproduce every log/assert string in section 4.5 verbatim, including the source file names
    and decimal line numbers.
