// Ranking - ranking boards (original: RankingBoardManager.cpp).
//
// One board per seasonContentsType (1..9). A board holds a skip list over ALL jobs (index 0) and
// one list per job group; a player is inserted into list 0 and into its job's list.
// The key of a player is its score triple {primaryScore, requestTime, extra}; the primary score
// is masked to its high 32 bits for contents types 1..4 and 7.
#pragma once
#include "RankingSeason.h"
#include "RankingList.h"
#include "SkipListEx.h"

namespace ranking {

class DataManager;
class Player;
class Player;   // forward declaration: declared here so RankingDB.h can include this header
class PlayerManager;

// Highest board index (list per job group); list 0 is the "all jobs" list.
const int kMaxBoardIndex = 9;

// Snapshot of one seasonContentsType gathered for a list rebuild (original 0xC0 bytes + buffers).
struct ContentsRankingListInfo {
    u16 seasonContentsType;                 // +0x00
    i8 maxIndex;                            // +0x02 GetMaxIndexForContents(type)
    i64 time;                               // +0x04 _time64(NULL) at allocation
    struct List {
        int count;                          // +0x08 + i * 0x10
        RankingNodeInfo* records;           // +0x0C + i * 0x10  (1000 records)
    } lists[kMaxBoardIndex + 1];
};

class RankingBoardManager {
public:
    RankingBoardManager();
    ~RankingBoardManager();

    // `contentsTypeCount` = 9: one board per seasonContentsType 1..count.
    bool Initialize(u8 contentsTypeCount);                                  // sub_12850

    // Inserts the player's score into list 0 and its job list. Outputs the rank in list 0, the
    // rank in the job list and the accumulated scores after the insertion.
    bool InsertScoreForRatingScoreType(Player* player, u8 seasonContentsType, u8 playerType, u64 playerId,
                                        u16 job, const RankingScore& score, u32* ranking, u32* rankingPerJob,
                                        u64 accumulatedOut[3]);              // sub_12CE0
    // Removes oldKey and inserts newKey, then refreshes the player's record and log summary.
    bool UpdateScoreForRatingScoreType(Player* player, u8 seasonContentsType, const RankingKey& oldKey,
                                       const RankingKey& newKey, u32* ranking, u32* rankingPerJob,
                                       u64 accumulatedOut[3]);              // sub_132B0
    // Removes oldKey from both lists and clears the player's score of this contents type.
    bool DeleteScore(Player* player, u8 seasonContentsType, const RankingKey& oldKey);   // sub_14F80

    // Fills ranking, rankingPerJob, the top ranker of the job list and the reward group.
    bool GetRankingWithTopRanker(RankingInfo* info);                        // sub_13BB0
    // Fills the name and best record of the player (and of the ranker of `ranking`).
    bool GetRankingLogSummary(RankingInfo* info);                           // sub_14280

    // Gathers every board and rebuilds the ranking lists (RankingListStore::RebuildAll).
    bool FetchRankingList();                                                // sub_14720

    static int GetMaxIndexForContents(u8 seasonContentsType);              // sub_14E90: 9, type 8 -> 2, else 0
    static int MapJobToBoardIndex(short job);                               // sub_14EF0: 4 -> 0, 1..3 -> 1..3, 5..10 -> 4..9

    DataManager* dataManager;      // reward groups (set by the daemon)
    RankingListStore* listStore;   // rebuilt by FetchRankingList (set by the daemon)
    PlayerManager* playerManager;  // set by the daemon (used for SetScore / UpdateInfo)
    RankingSeasonManager* seasonManager;  // set by the daemon (reward group lookup)
    SkipListConfig boardConfig;    // set before Initialize: maxLevel, prob, maxNodeCount
    SRWLOCK locks[kMaxSeasonContentsType];   // one per contents type (index type - 1)

private:
    RankingBoardManager(const RankingBoardManager&);
    RankingBoardManager& operator=(const RankingBoardManager&);
    struct Impl;
    Impl* impl_;
};

} // namespace ranking
