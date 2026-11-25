# RankingDaemon E2E Result

- Verdict: PASS
- Client exit: 0
- Ports: 22601/22602/32600
- Database: RankingDB_RE
- Selftest exit: 0
- Run directory: C:\serverside_re\ranking\tests\e2e\run

## Selftest output

```text
CHECK selftest fake server: PASS listening on 127.0.0.1:22699
CHECK selftest raw hello decode: PASS cmd=3 bytes=6 io=ok wsae=0
CHECK selftest ping echo decode: PASS cmd=5 count=42 cluster=7801 bytes=14 io=ok wsae=0
PASS 3/3
```

## Client output

```text
CHECK game hello: PASS cmd=2 bytes=75 fallback=0 io=ok wsae=0
CHECK game hello wrong version: PASS cmd=3 io=ok wsae=0
CHECK game hello unknown cluster: PASS cmd=3 io=ok wsae=0
CHECK game pre-auth drop: PASS io=timeout bytes=0 wsae=0
CHECK game ping: PASS cmd=5 count=42 cluster=7801 io=ok wsae=0
CHECK game retrieve ranking: PASS cmd=7 player=1005 primary=5100 fail=0 io=ok wsae=0
CHECK game retrieve invalid tid: PASS cmd=8 tid=0 player=1005 fail=6 io=ok wsae=0
CHECK game insert ranking: PASS cmd=19 request=1795542550937250 season=10 rank=6 io=ok wsae=0
CHECK game insert request zero: PASS cmd=20 request=0 reason=6 io=ok wsae=0
CHECK game retrieve inserted ranking: PASS cmd=7 player=2001 primary=5100 io=ok wsae=0
CHECK game insert db row: PASS request=1795542550937250 rows=1 error=
CHECK game pc list: PASS cmd=10 bytes=20 io=ok wsae=0
CHECK game guild list: PASS cmd=2 bytes=20 io=ok wsae=0
CHECK game delete player silent: PASS io=timeout bytes=0 wsae=0
CHECK infogate hello: PASS cmd=2 bytes=8 io=ok wsae=0
CHECK infogate list: PASS cmd=7 bytes=8 io=ok wsae=0
CHECK infogate best record: PASS cmd=10 reason=16 io=ok wsae=0
CHECK manage hello: PASS cmd=2 io=ok wsae=0
CHECK manage hello wrong version: PASS cmd=3 io=ok wsae=0
CHECK manage blacklist insert: PASS cmd=8 tid=99 reason=0 io=ok wsae=0
CHECK manage blacklist delete: PASS cmd=5 tid=99 reason=0 io=ok wsae=0
CHECK manage blacklist delete again: PASS cmd=6 tid=99 reason=3 io=ok wsae=0
PASS 22/22
```

## Daemon log tail

```text
2026/11/24-18:49:08.791,Daemon.cpp,483,(debug),[rankingd], Starting, daemon: Blade&Soul Ranking Daemon, version: 0.0.210.92, desc: Blade&Soul Ranking Daemon
2026/11/24-18:49:08.791,Daemon.cpp,484,(debug),[rankingd], Network Configuration, daemon: Blade&Soul Ranking Daemon, hostname: WIN-TCL813L8OKK, public: 172.17.86.194, internal: 172.17.86.194
2026/11/24-18:49:08.791,UpdatePerfCounter.cpp,409,(error),[perf-counter], cannot initialize performance counter
2026/11/24-18:49:08.791,DataManager.cpp,2,(debug),[datareader], reward group records:5
2026/11/24-18:49:08.792,RankingDaemon.cpp,457,(debug),[rankingd], RankingDaemon::initialize; succeeded to check database world id, worldId:10090
2026/11/24-18:49:09.794,RankingDaemon.cpp,529,(notice),[rankingd], RankingDaemon::initNetwork; setup manage port ok, port:32600
2026/11/24-18:49:09.795,InfoGateChannel.cpp,239,(notice),[infogatemgr], setup infogate list with xml complete, xml:C:\serverside_re\ranking\tests\e2e\run\config\infogate-list.config.xml
2026/11/24-18:49:09.795,InfoGateChannel.cpp,493,(debug),[infogatemgr], infogate registered, wid:10080, ip:127.0.0.1, port:22100
2026/11/24-18:49:09.795,InfoGateChannel.cpp,288,(notice),[infogatemgr], infogate #10080 added, ip:127.0.0.1, port:22100
2026/11/24-18:49:09.795,InfoGateChannel.cpp,294,(notice),[infogatemgr], setup infogate list complete, infogate-count:1
2026/11/24-18:49:09.795,InfoGateChannel.cpp,322,(notice),[infogatemgr], infogate load ok, final-count:1, xml:C:\serverside_re\ranking\tests\e2e\run\config\infogate-list.config.xml
2026/11/24-18:49:09.796,RankingDaemon.cpp,572,(notice),[rankingd], RankingDaemon::initNetwork; open infogate port ok, port:22602
2026/11/24-18:49:09.796,GameChannel.cpp,118,(debug),[gamemgr], game session manager initialized, packet-handler-list:00007FF7EEDD8040, cmd-offset:0
2026/11/24-18:49:09.796,GameChannel.cpp,253,(notice),[gamemgr], setup game list with xml complete, xml:C:\serverside_re\ranking\tests\e2e\run\config\game-list.config.xml
2026/11/24-18:49:09.796,GameChannel.cpp,480,(debug),[gamemgr], game registered, serviceType:1, id:7801, ip:127.0.0.1, port:20100
2026/11/24-18:49:09.796,GameChannel.cpp,296,(notice),[gamemgr], game serviceType:1, id:7801 added, ip:127.0.0.1, port:20100
2026/11/24-18:49:09.796,GameChannel.cpp,480,(debug),[gamemgr], game registered, serviceType:2, id:17801, ip:127.0.0.1, port:21900
2026/11/24-18:49:09.796,GameChannel.cpp,296,(notice),[gamemgr], game serviceType:2, id:17801 added, ip:127.0.0.1, port:21900
2026/11/24-18:49:09.796,GameChannel.cpp,480,(debug),[gamemgr], game registered, serviceType:2, id:17802, ip:127.0.0.1, port:22900
2026/11/24-18:49:09.796,GameChannel.cpp,296,(notice),[gamemgr], game serviceType:2, id:17802 added, ip:127.0.0.1, port:22900
2026/11/24-18:49:09.796,GameChannel.cpp,302,(notice),[gamemgr], setup game list complete, game-list-count:3
2026/11/24-18:49:09.796,GameChannel.cpp,330,(notice),[gamemgr], game load ok, final-count:3, xml:C:\serverside_re\ranking\tests\e2e\run\config\game-list.config.xml
2026/11/24-18:49:09.798,RankingDaemon.cpp,615,(notice),[rankingd], RankingDaemon::initNetwork; open world port ok, port:22601
2026/11/24-18:49:09.798,RankingDaemon.cpp,618,(debug),[rankingd], RankingDaemon::initNetwork; success
2026/11/24-18:49:09.884,RankingSeason.cpp,134,(debug),[season-manager], RankingSeasonManager::AddActivatedSeason; rankingSeasonNumber:10, rankingSeasonName:RE-TEST, seasonContentsType:1, seasonContentsScheduleNumber:1, playerType:1, rankingMinimumPrimaryScore:0, seasonState:2, startTime:2026-11-23 18:48:01, endTime:2026-12-24 18:48:01, resultExpirationTime:2027-01-23 18:48:01, seasonStateModificationTime:2026-11-24 18:48:01, registrationTime:2026-11-24 18:48:01
2026/11/24-18:49:09.894,RankingSeason.cpp,311,(debug),[season-manager], RankingSeasonManager::AddResultSchedule; ok; isActivatedSeason:1, rankingSeasonNumber:10, rankingResultScheduleNumber:1, scheduelName:re-schedule, rankingResultRewardGroupId:1, isFinalityResult:false, rankingResultDetermineTime:2026-11-25 18:48:01, rankingResultExpirationTime:2027-01-23 18:48:01
2026/11/24-18:49:09.897,RankingDaemon.cpp,675,(debug),[rankingd], RankingDaemon::loadAllDataFromDB; accumulate season interim score job timer started, currentTime:0x6B05CE15, interval:600, remainTime:51
2026/11/24-18:49:09.925,RankingBoardManager.cpp,89,(debug),[rankingBoardMgr], RankingBoardManager::Initialize; initialize SkipListExManager ok, boardIndex:0, maxLevel:15, prob:36, maxNodeCount:10000
2026/11/24-18:49:09.925,RankingBoardManager.cpp,92,(debug),[rankingBoardMgr], RankingBoardManager::Initialize; ok, boardCount:1
2026/11/24-18:49:09.925,RankingDaemon.cpp,704,(debug),[rankingd], RankingDaemon::loadAllDataFromDB; ranking board manager initialize ok, activateSeasonCount:1
2026/11/24-18:49:09.938,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x3E9, job:1, ranking:1, rankingPerJob:1
2026/11/24-18:49:09.938,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x3EA, job:2, ranking:1, rankingPerJob:1
2026/11/24-18:49:09.938,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x3EB, job:3, ranking:1, rankingPerJob:1
2026/11/24-18:49:09.939,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x3EC, job:4, ranking:1, rankingPerJob:0
2026/11/24-18:49:09.939,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x3ED, job:5, ranking:1, rankingPerJob:1
2026/11/24-18:49:09.940,RankingDaemon.cpp,744,(debug),[rankingd], RankingDaemon::loadAllDataFromDB; ranking list maker timer started
2026/11/24-18:49:09.940,RankingDaemon.cpp,746,(debug),[rankingd], RankingDaemon::loadAllDataFromDB; db data loading and ranking board making time : 0 sec
2026/11/24-18:49:09.940,RankingDaemon.cpp,758,(notice),[rankingd], RankingDaemon::openListenPort; opened manage port successfully, portId:1, portNumber:32600
2026/11/24-18:49:09.940,RankingDaemon.cpp,765,(notice),[rankingd], RankingDaemon::openListenPort; opened infogate port successfully, portId:3, portNumber:22602
2026/11/24-18:49:09.940,RankingDaemon.cpp,772,(notice),[rankingd], RankingDaemon::openListenPort; opened game port successfully, portId:2, portNumber:22601
2026/11/24-18:49:09.940,RankingDaemon.cpp,781,(debug),[rankingd], RankingDaemon::startTimer; start timer successfully, 
2026/11/24-18:49:09.940,RankingDaemon.cpp,640,(debug),[rankingd], RankingDaemon::onStart; Ready
2026/11/24-18:49:09.940,Daemon.cpp,530,(debug),[rankingd], start, daemon: Blade&Soul Ranking Daemon, version: 0.0.210.92, loading time: 1157
2026/11/24-18:49:09.940,UpdatePerfCounter.cpp,409,(error),[perf-counter], cannot initialize performance counter
2026/11/24-18:49:10.281,Port.cpp,648,(debug),[session], created, port-id:2, session-id:200000000, session:000001E11E6A48A0
2026/11/24-18:49:10.281,GameChannel.cpp,575,(notice),[game], 0x0000000200000000, 0, accept
2026/11/24-18:49:10.281,Session.cpp,471,(debug),[session], accepted from, port id: 2, session id:200000000, this:000001E11E6A48A0, ip:127.0.0.1, port:51087, socket:00000000000008F4
2026/11/24-18:49:10.282,Session.cpp,760,(error),[session], recv zero; socket has closed, id:200000000, this:000001E11E6A48A0
2026/11/24-18:49:10.282,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 16
2026/11/24-18:49:10.283,Port.cpp,648,(debug),[session], created, port-id:3, session-id:300000000, session:000001E11E6A57A0
2026/11/24-18:49:10.283,InfoGateChannel.cpp,582,(notice),[infogate], 0x0000000300000000, 0, accept
2026/11/24-18:49:10.283,Session.cpp,471,(debug),[session], accepted from, port id: 3, session id:300000000, this:000001E11E6A57A0, ip:127.0.0.1, port:51088, socket:00000000000006E4
2026/11/24-18:49:10.283,Session.cpp,760,(error),[session], recv zero; socket has closed, id:300000000, this:000001E11E6A57A0
2026/11/24-18:49:10.283,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 3
2026/11/24-18:49:10.284,Port.cpp,648,(debug),[session], created, port-id:1, session-id:100000000, session:000001E11E6A5E80
2026/11/24-18:49:10.284,ManageChannel.cpp,21,(notice),[manage], accepted manager session, session-id:0x100000000
2026/11/24-18:49:10.284,Session.cpp,471,(debug),[session], accepted from, port id: 1, session id:100000000, this:000001E11E6A5E80, ip:127.0.0.1, port:51089, socket:00000000000004D8
2026/11/24-18:49:10.284,Session.cpp,760,(error),[session], recv zero; socket has closed, id:100000000, this:000001E11E6A5E80
2026/11/24-18:49:10.284,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 3
2026/11/24-18:49:10.293,Port.cpp,648,(debug),[session], created, port-id:2, session-id:200000001, session:000001E11E6A5980
2026/11/24-18:49:10.293,GameChannel.cpp,575,(notice),[game], 0x0000000200000001, 0, accept
2026/11/24-18:49:10.293,Session.cpp,471,(debug),[session], accepted from, port id: 2, session id:200000001, this:000001E11E6A5980, ip:127.0.0.1, port:51090, socket:0000000000000B5C
2026/11/24-18:49:10.293,GameChannel.cpp,609,(debug),[game], 0x0000000200000001, 0, handle start, cmd:1
2026/11/24-18:49:10.294,GamePacketHandler.cpp,70,(debug),[game], HandleRankingGame_HelloReq; decomposed packet, ranking-game-packet-version:6, cluster-id:7801
2026/11/24-18:49:10.294,GamePacketHandler.cpp,128,(notice),[game], HandleRankingGame_HelloReq; hello success, cluster-Id:7801, ip:127.0.0.1
2026/11/24-18:49:10.294,GameChannel.cpp,615,(debug),[game], 0x0000000200000001, 0, handle end, cmd:1
2026/11/24-18:49:10.317,Port.cpp,648,(debug),[session], created, port-id:2, session-id:200000002, session:000001E11E6A4080
2026/11/24-18:49:10.317,GameChannel.cpp,575,(notice),[game], 0x0000000200000002, 0, accept
2026/11/24-18:49:10.317,Session.cpp,471,(debug),[session], accepted from, port id: 2, session id:200000002, this:000001E11E6A4080, ip:127.0.0.1, port:51092, socket:0000000000000B60
2026/11/24-18:49:10.317,GameChannel.cpp,609,(debug),[game], 0x0000000200000002, 0, handle start, cmd:1
2026/11/24-18:49:10.317,GamePacketHandler.cpp,58,(error),[game], HandleRankingGame_HelloReq; invalid packet version, cluster-id:7801, ranking-game-packet-version:6, client version:5
2026/11/24-18:49:10.317,GameChannel.cpp,615,(debug),[game], 0x0000000200000002, 0, handle end, cmd:1
2026/11/24-18:49:10.317,Session.cpp,964,(error),[session], packet handler failed, id:200000002, this:000001E11E6A4080, port-running:true
2026/11/24-18:49:10.317,Session.cpp,771,(debug),[session], handle packet failed, id:200000002, this:000001E11E6A4080
2026/11/24-18:49:10.317,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 3
2026/11/24-18:49:10.317,Port.cpp,648,(debug),[session], created, port-id:2, session-id:200000003, session:000001E11E6A49E0
2026/11/24-18:49:10.317,GameChannel.cpp,575,(notice),[game], 0x0000000200000003, 0, accept
2026/11/24-18:49:10.317,Session.cpp,471,(debug),[session], accepted from, port id: 2, session id:200000003, this:000001E11E6A49E0, ip:127.0.0.1, port:51093, socket:00000000000009C0
2026/11/24-18:49:10.317,GameChannel.cpp,609,(debug),[game], 0x0000000200000003, 0, handle start, cmd:1
2026/11/24-18:49:10.317,GamePacketHandler.cpp,70,(debug),[game], HandleRankingGame_HelloReq; decomposed packet, ranking-game-packet-version:6, cluster-id:9999
2026/11/24-18:49:10.317,GamePacketHandler.cpp,76,(error),[game], HandleRankingGame_HelloReq; register game fail, not capable world, cluster-id:9999
2026/11/24-18:49:10.317,GameChannel.cpp,615,(debug),[game], 0x0000000200000003, 0, handle end, cmd:1
2026/11/24-18:49:10.317,Session.cpp,964,(error),[session], packet handler failed, id:200000003, this:000001E11E6A49E0, port-running:true
2026/11/24-18:49:10.317,Session.cpp,771,(debug),[session], handle packet failed, id:200000003, this:000001E11E6A49E0
2026/11/24-18:49:10.317,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 3
2026/11/24-18:49:10.318,Port.cpp,648,(debug),[session], created, port-id:2, session-id:200000004, session:000001E11E6A4F80
2026/11/24-18:49:10.318,GameChannel.cpp,575,(notice),[game], 0x0000000200000004, 0, accept
2026/11/24-18:49:10.318,Session.cpp,471,(debug),[session], accepted from, port id: 2, session id:200000004, this:000001E11E6A4F80, ip:127.0.0.1, port:51094, socket:0000000000000B64
2026/11/24-18:49:10.318,GameChannel.cpp,634,(error),[game], 0x0000000200000004, 0, invalid packet command of not authorized session, command:5, portId:2, sessionIndex:4
2026/11/24-18:49:10.318,Session.cpp,964,(error),[session], packet handler failed, id:200000004, this:000001E11E6A4F80, port-running:true
2026/11/24-18:49:10.318,Session.cpp,771,(debug),[session], handle packet failed, id:200000004, this:000001E11E6A4F80
2026/11/24-18:49:10.318,IoWorkerThread.cpp,109,(debug),[worker], event object handle failed, id: 3
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 1
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 1, session:0x0000000200000001, command:3
2026/11/24-18:49:10.818,GamePacketHandler.cpp,157,(debug),[game], HandleRankingGame_PingReq; ping received, cluster-id:7801, count:42
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 1, session:0x0000000200000001, command:3
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 2
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 2, session:0x0000000200000001, command:5
2026/11/24-18:49:10.818,GameChannel.cpp,38,(debug),[game-channel], SendRetrievePlayerRankingInfoOk; ret:true, tid:0x1234, seasonContentsType:1, playerType:1, playerId:0x3ED, job:5, primaryScore:0x13EC, lastAccumulationRequestTime:0x6B05CDD1ranking:1, rankingPerJob:1, topRankerName:player5, topRankerId:0x3ED, topRankerPrimaryScore:0x13EC, topRankerRanking:1
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 2, session:0x0000000200000001, command:5
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 3
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 3, session:0x0000000200000001, command:5
2026/11/24-18:49:10.818,GamePacketHandler.cpp,193,(error),[game], 0x0000000200000001, 0, invalid param, cmd:5, tid:0x0, playerType:1, playerId:0x3ED, seasonContentsType:1
2026/11/24-18:49:10.818,GameChannel.cpp,89,(debug),[game-channel], SendRetrievePlayerRankingInfoFail; ret:true, tid:0x0, playerType:1, playerId:0x3ED, seasonContentsType:1, failReason:6
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 3, session:0x0000000200000001, command:5
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 4
2026/11/24-18:49:10.818,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 4, session:0x0000000200000001, command:16
2026/11/24-18:49:10.818,JobContext.cpp,471,(debug),[job context], InsertRankingScoreJob::Initialize; insert ranking score job initialize ok, rankingSeasonNumber:10, requestId:0x6610953ED7EA2, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x0, accumulatedSecondaryScore:0x0, isBlock:0
2026/11/24-18:49:10.834,RankingDB.cpp,842,(debug),[db], RankingDB::InsertRankingScore; insert ranking score ok, rankingSeasonNumber:10, requestId:0x6610953ED7EA2, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x1F4, accumulatedSecondaryScore:0x3, isBlock:0
2026/11/24-18:49:10.834,RankingBoardManager.cpp,202,(debug),[rankingBoardMgr], RankingBoardManager::InsertScoreForRatingScoreType; ok, seasonContentsType:1, playerType:1, playerId:0x7D1, job:5, ranking:6, rankingPerJob:2
2026/11/24-18:49:10.834,JobContext.cpp,495,(debug),[job context], InsertRankingScoreJob::ReplySuccess; insert ranking score ok, rankingSeasonNumber:10, requestId:0x6610953ED7EA2, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x1F4, accumulatedSecondaryScore:0x3, isBlock:0, ranking:6, rankingPerJob:2
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 4, session:0x0000000200000001, command:16
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 5
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 5, session:0x0000000200000001, command:16
2026/11/24-18:49:10.834,JobContext.cpp,471,(debug),[job context], InsertRankingScoreJob::Initialize; insert ranking score job initialize ok, rankingSeasonNumber:10, requestId:0x0, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x0, accumulatedSecondaryScore:0x0, isBlock:0
2026/11/24-18:49:10.834,JobContext.cpp,530,(error),[job context], InsertRankingScoreJob::verifyParameter; failed to insert ranking score, invalid param, rankingSeasonNumber:10, requestId:0x0, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x0, accumulatedSecondaryScore:0x0, isBlock:0
2026/11/24-18:49:10.834,JobContext.cpp,517,(debug),[job context], InsertRankingScoreJob::ReplyFailure; insert ranking score job fail, rankingSeasonNumber:10, requestId:0x0, requestTime:0x6B05CE16, seasonConstentsType:1, seasonContentsScheduleNumber:1, playerId:0x7D1, playerType:1, playerName:e2e-player, defaultPrimaryScore:0x0, primaryScore:0x1F4, secondaryScore:0x3, worldId:7801, insertReason:1, job:5, guildId:0x0, guildName:, logSummary:e2e, accumulatedPrimaryScore:0x0, accumulatedSecondaryScore:0x0, isBlock:0, failReason:6
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 5, session:0x0000000200000001, command:16
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 6
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 6, session:0x0000000200000001, command:5
2026/11/24-18:49:10.834,GameChannel.cpp,38,(debug),[game-channel], SendRetrievePlayerRankingInfoOk; ret:true, tid:0x6610953ED7EA3, seasonContentsType:1, playerType:1, playerId:0x7D1, job:5, primaryScore:0x13EC, lastAccumulationRequestTime:0x6B05CDD1ranking:6, rankingPerJob:2, topRankerName:player5, topRankerId:0x3ED, topRankerPrimaryScore:0x13EC, topRankerRanking:1
2026/11/24-18:49:10.834,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 6, session:0x0000000200000001, command:5
2026/11/24-18:49:10.837,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 7
2026/11/24-18:49:10.837,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 7, session:0x0000000200000001, command:9
2026/11/24-18:49:10.845,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 7, session:0x0000000200000001, command:9
2026/11/24-18:49:10.845,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 8
2026/11/24-18:49:10.845,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 8, session:0x0000000200000001, command:12
2026/11/24-18:49:10.845,JobContext.cpp,1121,(debug),[job context], LoadGuildRankingResultListJob::Initialize; initialize ok, clusterId:7801, startSearchKey:0
2026/11/24-18:49:10.860,JobContext.cpp,1198,(debug),[job context], LoadGuildRankingResultListJob::ReplySuccess; reply success, clusterId:7801, startSearchKey:0
2026/11/24-18:49:10.860,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 8, session:0x0000000200000001, command:12
2026/11/24-18:49:10.860,ThreadFreePacketPump.cpp,187,(debug),[packet-pump], post, 9
2026/11/24-18:49:10.860,ThreadFreePacketPump.cpp,87,(debug),[packet-pump], handle start, 9, session:0x0000000200000001, command:18
2026/11/24-18:49:10.860,JobContext.cpp,972,(debug),[job context], DeletePlayerJob::Initialize; initialize ok, playerType:1, playerId:0x7D1
2026/11/24-18:49:10.867,JobContext.cpp,1034,(debug),[job context], DeletePlayerJob::handleJob; delete player job, delete score ok, seasonContentsType:1, playerType:1, playerId:0x7D1
2026/11/24-18:49:10.867,ThreadFreePacketPump.cpp,93,(debug),[packet-pump], handle end, 9, session:0x0000000200000001, command:18

```

## Daemon stdout tail

```text
(empty)
```

## Daemon stderr tail

```text
(empty)
```
