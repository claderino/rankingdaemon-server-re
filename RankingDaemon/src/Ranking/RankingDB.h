// Ranking - SQL Server access (original: RankingDB.cpp). Every function calls one stored procedure
// of the ranking database through the ODBC wrapper (BloodLib\Db).
//
// Common contract (original RankingDB skeleton):
//   *dbRet receives the procedure's return value (0 = success; 2 = "special", handled by callers).
//   The function returns true iff *dbRet == 0. Every failure is logged with tag [db] / the
//   function's own tag and the original line numbers.
#pragma once
#include "../BloodLib/Db.h"
#include "RankingBoardManager.h"
#include "RankingSeason.h"

namespace ranking {

class PlayerManager;
class InsertPlayerRatingScoreJob;
class InsertRankingScoreJob;
class DeleteBlackListJob;
class InsertBlackListJob;
class RetrieveRankingResultListJob;
class LoadGuildRankingResultListJob;

// usp_LoadActivatedSeason / usp_LoadResultSeason: fills the season manager and, per season, its
// schedules (usp_LoadSeasonResultSchedule).
bool RankingDB_LoadActivatedSeason(int* dbRet, RankingSeasonManager* seasons);                // sub_17C40
bool RankingDB_LoadResultSeason(int* dbRet, RankingSeasonManager* seasons);                   // sub_189F0
bool RankingDB_LoadSeasonResultSchedule(int* dbRet, bool isActivated, int seasonNumber,
                                        RankingSeasonManager* seasons);                      // sub_196E0
// usp_LoadLastAccumulateSeasonScoreTaskTime: stores the last task time into the season manager.
bool RankingDB_LoadLastAccumulateSeasonScoreTaskTime(int* dbRet, RankingSeasonManager* seasons);   // sub_19F40
// usp_LoadSeasonScorePerJob: loads the players of a season into the player / board managers.
bool RankingDB_LoadSeasonScorePerJob(int* dbRet, int seasonContentsType, short seasonNumber,
                                     short jobNumber, PlayerManager* players,
                                     RankingBoardManager* boards);                         // sub_1A370
// usp_AccumulateSeasonInterimScore
bool RankingDB_AccumulateSeasonInterimScore(int* dbRet, i64 taskBaseTime);                   // sub_1B350

// usp_InsertPlayerSeasonScore (21 parameters) for the two score-insert jobs; the procedure writes
// the updated accumulated scores and the block flag back into the job.
bool RankingDB_InsertPlayerRatingScore(int* dbRet, InsertPlayerRatingScoreJob* job);          // sub_1B640
bool RankingDB_InsertRankingScore(int* dbRet, InsertRankingScoreJob* job);                    // sub_1BFD0
// usp_DeleteBlackList / usp_InsertBlackList
bool RankingDB_DeleteBlackList(int* dbRet, DeleteBlackListJob* job);                         // sub_1C900
bool RankingDB_InsertBlackList(int* dbRet, InsertBlackListJob* job);                         // sub_1CB80
// usp_RetrieveRankingResultList / usp_LoadGuildRankingResultList: append result records to the job.
bool RankingDB_RetrieveRankingResultList(int* dbRet, RetrieveRankingResultListJob* job);      // sub_1CE10
bool RankingDB_LoadGuildRankingResultList(int* dbRet, LoadGuildRankingResultListJob* job);    // sub_1D710

// The database id used by every call.
const int kRankingDbId = 1;

} // namespace ranking
