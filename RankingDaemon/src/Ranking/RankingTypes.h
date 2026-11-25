// Ranking - shared types of the ranking service (original: RankingSeason.cpp, RankingBoardManager.cpp,
// PlayerManager.cpp header parts).
#pragma once
#include <time.h>
#include <vector>

#include "../BloodLib/BloodLib.h"

namespace ranking {

using blood::u8;
using blood::u16;
using blood::u32;
using blood::u64;
using blood::i8;
using blood::i16;
using blood::i32;
using blood::i64;

// seasonContentsType 1..9 (6 = time attack). Only these values pass the handlers' range checks.
const u8 kMaxSeasonContentsType = 9;

// playerType of a ranking record (1 or 2 are scored; the handlers also accept other values).
const u8 kMaxPlayerType = 2;

// Fail reasons of job-backed game requests (original constants).
enum JobFailReason {
    JobFailDefault = 1,        // initial value; also "compose failure" and "GetRanking failed"
    JobFailDb = 3,             // stored procedure returned an error
    JobFailAlreadyLoaded = 4,  // guild list: already loaded / DB failure
    JobFailDbSpecial = 5,      // dbRetValue == 2
    JobFailInvalidParam = 6,   // verifyParameter rejected the request
    JobFailBlackListDb = 7     // blacklist job: dbRetValue == 2
};

// A score as stored per (player, seasonContentsType): {primaryScore, secondaryScore, requestTime}.
struct RankingScore {
    u64 v[3];
    bool operator==(const RankingScore& o) const { return v[0] == o.v[0] && v[1] == o.v[1] && v[2] == o.v[2]; }
    bool operator!=(const RankingScore& o) const { return !(*this == o); }
};

// Key of a player in a ranking board (skip-list key): three u64 compared ascending, lexicographically.
typedef RankingScore RankingKey;

// One result schedule of a season. Original: RankingSeasonResultScheduleInfo, 0x120 bytes.
struct RankingSeasonResultScheduleInfo {
    int rankingSeasonNumber;                       // +0x00
    int rankingResultScheduleNumber;               // +0x04
    wchar_t scheduleName[0x81];                    // +0x06 ("scheduelName" in the original)
    time_t rankingResultDetermineTime;             // +0x108
    time_t rankingResultExpirationTime;            // +0x110
    u16 rankingResultRewardGroupId;                // +0x118
    bool isFinalityResult;                         // +0x11A
};

// A season (activated or result). Original: RankingSeasonInfo, 0x168 bytes.
struct RankingSeasonInfo {
    int rankingSeasonNumber;                       // +0x00
    wchar_t rankingSeasonName[0x81];               // +0x04
    u16 seasonContentsScheduleNumber;              // +0x106
    int seasonContentsType;                        // +0x108
    u16 playerType;                                // +0x10C
    i64 rankingMinimumPrimaryScore;                // +0x110
    time_t startTime;                              // +0x118
    time_t endTime;                                // +0x120
    time_t resultExpirationTime;                   // +0x128
    u16 seasonState;                               // +0x130
    time_t seasonStateModificationTime;            // +0x138
    time_t registrationTime;                       // +0x140
    std::vector<RankingSeasonResultScheduleInfo*> schedules;   // +0x148 (owned)
};

// In/out record of RankingBoardManager::GetRankingWithTopRanker / GetRankingLogSummary and of the
// game reply "retrieve player ranking info". Original: the 0xB0-byte structure of sub_13BB0.
struct RankingInfo {
    u8 seasonContentsType;                         // +0x00 in
    u8 playerType;                                 // +0x01 in
    u8 job;                                        // +0x10 in
    u64 playerId;                                  // +0x08 in
    u64 primaryScore;                              // +0x18 out
    RankingKey key;                                // +0x28 in (player's score key)
    u64 lastAccumulationRequestTime;               // +0x30 out
    u32 ranking;                                   // +0x38 out
    u32 rankingPerJob;                             // +0x3C out
    wchar_t topRankerName[0x21];                   // +0x40 out
    u64 topRankerId;                               // +0x88 out
    u64 topRankerPrimaryScore;                     // +0x90 out
    u32 topRankerRanking;                          // +0xA8 out
    u8 isBlock;                                    // +0x94 area: player is blocked
    u16 rewardGroupId;                             // reward group of the player's rank
    wchar_t bestRecord[0x191];                     // +0x62 area: best record of the ranker
};

// One entry read back from a board: key + the Player it belongs to (original NodeInfo, 0x20 bytes).
struct RankingNodeInfo {
    RankingKey key;
    void* value;
};

} // namespace ranking
