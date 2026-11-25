// Ranking - periodic ranking lists (original: RankingList.cpp).
//
// Every "ranking-list-update-period" milliseconds the list maker reads all boards and composes,
// for every (seasonContentsType, board index), one packet with the top N players:
//
//     "hiccqCicshqsqqq;"  = [h cmd][i total payload][c contentsType][c job][q changedTime]
//                           [C count]{ [i rank] [c blocked] [s name] [h contentsType]
//                                     [q score A] [s bestRecord] [q score B] [q score C] [q score D] }
//
// The packets are kept in a store; an InfoGate asking for a list (cmd 5) gets the stored packet
// and every InfoGate is told about the change ("hcq" = cmd 4) after each rebuild.
#pragma once
#include "../BloodLib/Packet.h"
#include "../BloodLib/Timer.h"
#include "RankingTypes.h"

namespace ranking {

struct ContentsRankingListInfo;
class RankingBoardManager;

// void(context, seasonContentsType, changedTime) - InfoGateChannelMgr::BroadcastChangedRankingList
typedef void (*RankingListBroadcastFn)(void* context, u8 seasonContentsType, u64 changedTime);

class RankingListStore {
public:
    RankingListStore();
    ~RankingListStore();

    // sub_1E720: composes one packet per (contents type, board index) from `count` gathered
    // infos, replaces the stored packets, then broadcasts one change per contents type.
    bool RebuildAll(int count, ContentsRankingListInfo* infos);
    // sub_1EC30: stored key = (job << 8) | seasonContentsType. Returns the packet with an ADDED
    // reference or NULL when no list was built for that key.
    blood::PacketHolder* FindRankingListByKey(u8 seasonContentsType, u8 job);
    // Composes one list packet: command 6, format "hiccqCicshqsqqq;" (sub_1E3F0 / sub_1E720).
    bool ComposeOneList(u8 seasonContentsType, u8 job, u32 maxCount, const RankingNodeInfo* records, int count,
                        blood::PacketHolder** outPacket);
    void Clear();                                           // sub_1E650
    void SetBroadcast(RankingListBroadcastFn fn, void* context) { broadcast_ = fn; broadcastContext_ = context; }

private:
    RankingListStore(const RankingListStore&);
    RankingListStore& operator=(const RankingListStore&);
    struct Impl;
    Impl* impl_;
    RankingListBroadcastFn broadcast_;
    void* broadcastContext_;
};

// Original: RankingListMaker (vtable 0xA1EC00), armed with the update period.
class RankingListMaker : public blood::Timer {
public:
    RankingListMaker();
    virtual ~RankingListMaker();

    void HandleEvent() override;                            // sub_1ED40
    void SetBoardManager(RankingBoardManager* boards) { boardManager_ = boards; }
    void SetStore(RankingListStore* store) { store_ = store; }
    void Arm(blood::TimerQueue* timers);                    // (re-)adds the timer with periodMs

    int periodMs;                                           // ranking-list-update-period
    u64 lastTick_;                                          // tick of the previous event

private:
    RankingBoardManager* boardManager_;
    RankingListStore* store_;
    blood::TimerQueue* timers_;   // set by Arm()
};

// Original: AccumulateSeasonInterimScoreJobTimer (vtable 0xA1EC50). Every
// "accumulate-season-interim-score-period" seconds it asks the database to accumulate the interim
// scores for the task base time; the next task time is aligned to the period.
class AccumulateSeasonInterimScoreJobTimer : public blood::Timer {
public:
    AccumulateSeasonInterimScoreJobTimer();
    virtual ~AccumulateSeasonInterimScoreJobTimer();

    void HandleEvent() override;                            // sub_2910
    void Arm(blood::TimerQueue* timers, u32 delayMs);

    i64 currentTaskBaseTime;                                // +0x38
    int intervalSeconds;                                    // accumulate-season-interim-score-period

private:
    blood::TimerQueue* timers_;
};

} // namespace ranking
