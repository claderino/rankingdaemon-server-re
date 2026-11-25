// Wire-protocol reference of the RankingDaemon reconstruction - resolved from the original binary.
// (All facts below were confirmed in the disassembly; see analysis/REPORT_*.md for the full detail.)
//
// Framing: every TCP packet is  [u16 total length, including this word][u16 command][fields...],
// little-endian, max 4000 bytes. Large (fragmented) replies use an 8-byte header per 4000-byte
// fragment: [u16 len][u16 cmd][u32 total/0xFFFFFFFF/0].
//
// GAME/WORLD PORT (config world-listen-port, live 22501), handler table at RVA 0x9F290, cmdOffset 0:
//   requests (first format char is the command):
//     1   "hhh"                          hello: version must be 6, cluster-id (>=10000 => arena)
//     3   "hqh"                          ping: count u64, cluster-id u16
//     5   "hqQqc"                        retrieve player ranking: tid u64, playerType u8, playerId u64, season u8
//     9   "hhq"                          retrieve pc ranking result list: wid u16, pcdbid u64
//     12  "hhq"                          load guild ranking result list: clusterId u16, startSearchKey u64
//     14  "hiqQqhQiQqchsqcqss"           insert player rating score (see REPORT_channels.md 4.1)
//     16  "hiqqhQqqqchscqss"             insert ranking score
//     18  "hQq"                          delete player: playerType u8, playerId u64 (no reply)
//   replies:
//     3   "hh"                           hello fail: code 2 decompose/service, 5 snapshot fallback, 7 version, 9 ip, 11 session exists
//     hello OK: command 2, fragment-header style, format "hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;"
//               (two C-blocks: result seasons then activated seasons; per season "ihihqqq" =
//                seasonNumber i32, contentsType u8, scheduleNumber u16, then per schedule
//                "CihqqhQ;" = count + {scheduleNumber i32, determineTime u64, expirationTime u64,
//                rewardGroupId u16})
//     5   "hqh"                          ping echo
//     7   "hqQqciiqqisq"                  retrieve player ranking OK
//     8   "hqQqcE"                       retrieve player ranking FAIL (E = failReason 2/6)
//     10  "hihqCihhchiqq;"               retrieve pc ranking result list OK (fragment header cmd 10;
//                                        header "hq" = wid, pcdbid; C-block of "ihhchiqq" per record)
//     11  "hhqE"                         its failure ack
//     13  "hihqChqchhihiqq;"             guild ranking result list OK (cmd 2 in the header! - see note)
//     14  "hhqE"                         guild list FAIL (clusterId, startSearchKey, failReason)
//     16  "hiqQqhQiQcii"                 insert player rating OK
//     17  "hiqQqhQcE"                    insert player rating FAIL
//     19  "hiqqhQqcii"                   insert ranking score OK
//     20  "hiqqhQcE"                     insert ranking score FAIL
//   NOTE: the guild-list OK packet is composed with composer command 2 (sub_02440 called with
//   edx=2 at 0x5BBB in the hello handler for the season snapshot; the guild path passes the
//   clusterId as first header field) - copy the compose sequence exactly as the original does.
//
// INFOGATE PORT (infogate-listen-port, live 22502), handler table at RVA 0x9F230:
//     1   "hhhh"     hello: version 4, wid u16, internal-port u16 (peer IP checked against the list)
//     3   "hh"       hello fail: 2 decompose/service/unknown, 3 season-list fail, 7 version, 9 ip, 10 port, 11 exists
//     hello OK:      command 2, format "hCcc;" (count + {contentsType u8, listIndex u8} per season)
//     4   "hcq"      broadcast: ranking list changed (seasonContentsType u8, changedTime u64)
//     5   "hcc"      retrieve ranking list: seasonContentsType u8, job u8
//     6   precomposed "hiccqCicshqsqqq;" (stored list packet) / "hccE" cmd 7 fail 2
//     8   "hocciq"   retrieve time-attack best record: tid 16 bytes, season u8 (must be 6), job u8,
//                    rankingPerJob u32, guildMemberPcId u64
//     9   "hocciqss" OK (tid, season, job, rankingPerJob, pcId, rankerName s, bestRecord s)
//     10  "hoE"      fail: 14 service, 15 param/season, 16 log summary, 17 guild member
//
// MANAGEMENT PORT (manage-listen-port, live 32500), handler table at RVA 0x9F190 (cmds 1..9):
//     1   "hhh"      hello: mgt-wid u16, version must be 1
//     2   "h"        hello OK
//     3   "hh"       hello fail: 1 decompose, 6 version
//     4   "hqqQ"     delete blacklist: tid u64, playerId u64, playerType u8 -> 5 "hq" / 6 "hqE"
//     7   "hqqQ"     insert blacklist -> 8 "hq" / 9 "hqE"
