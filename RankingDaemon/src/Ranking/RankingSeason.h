// Ranking - seasons (original: RankingSeason.cpp).
//
// The daemon keeps two tables: the ACTIVATED seasons (ranking is in progress) and the RESULT
// seasons (finished; results can still be queried until they expire), each with its result
// schedules. All access is serialised by two critical sections (one per table).
#pragma once
#include "RankingTypes.h"

namespace blood {
struct Packet;
}

namespace ranking {

class RankingSeasonManager {
public:
    RankingSeasonManager();
    ~RankingSeasonManager();

    // 0 = ok, 1 = allocation failed, 2 = NULL argument, 3 = already exists
    int AddActivatedSeason(const RankingSeasonInfo& info);                   // sub_1FBF0
    int AddResultSeason(const RankingSeasonInfo& info);                      // sub_20640
    int AddResultSchedule(bool isActivated, const RankingSeasonResultScheduleInfo& schedule);   // sub_20DD0

    // Composes the InfoGate hello answer: command 2, format "hCcc;" = cmd, count, then per
    // activated season (seasonContentsType, list index). False if a season is inconsistent.
    bool FetchCurrentSeasonContentsList(blood::Packet* packet);              // sub_212C0
    // Composes the game hello answer (two repeat blocks of seasons with their schedules).
    bool ComposeSeasonsForHello(blood::Packet* packet);                      // sub_21A30
    // Reward group id for the schedule that determines `ranking` (first schedule whose
    // determine time is still in the future).
    u16 GetRewardGroupId(u32 ranking);                                      // sub_21690
    // Fills up to 10 records {u16 type, int seasonNumber, u8 contentsType} (0xC bytes each).
    bool GetActivatedSeasonContentsList(u8* count, void* records);           // sub_217D0
    // Activated seasons first, then result seasons; NULL if unknown. (no reference added)
    const RankingSeasonInfo* FindSeason(int seasonNumber) const;            // sub_21950
    // Value stored at season+0x1C of the activated season with this number, or -1.
    int FindSeasonIndexByNumber(short seasonNumber) const;                  // sub_21E00
    RankingSeasonInfo* FindActivatedSeason(int seasonNumber);               // mutable access under the lock
    RankingSeasonInfo* FindResultSeason(int seasonNumber);

    // Pending accumulate task times (std::set<__time64> in the original).
    void PushTaskBaseTime(i64 taskTime);                                    // sub_21F00
    bool ResumeAccumulateSeasonScore();                                     // sub_22010
    bool CheckLastAccumulateSeasonScoreTask();                              // sub_22330
    i64 LastAccumulateTaskTime() const { return lastAccumulateTaskTime_; }  // +0x100
    i64 LoadedTaskBoundary() const { return loadedTaskBoundary_; }          // +0x108
    void SetLastAccumulateTaskTime(i64 taskTime, i64 loadedTime);

    bool IsSeasonExpiredForTime(int seasonNumber);                          // sub_220E0
    bool IsSeasonRankableAtRequestTime(int seasonNumber, i64 requestTime);  // sub_22200

    CRITICAL_SECTION lockActivated;     // +0x00 table of activated seasons
    CRITICAL_SECTION lockResult;        // +0x28 table of result seasons

private:
    RankingSeasonManager(const RankingSeasonManager&);
    RankingSeasonManager& operator=(const RankingSeasonManager&);
    struct Impl;
    Impl* impl_;
    i64 lastAccumulateTaskTime_;
    i64 loadedTaskBoundary_;
};

} // namespace ranking
