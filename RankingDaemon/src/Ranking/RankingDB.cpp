// Original: RankingDB.cpp - SQL Server stored procedure calls through BloodLib\Db.
// PlayerManager.h before RankingDB.h (which includes RankingBoardManager.h) so that Player
// is declared when the frozen board header is parsed.
#include "PlayerManager.h"
#include "RankingDB.h"
#include "JobContext.h"
#include "RankingSeason.h"
#include "RankingBoardManager.h"

SOURCE_FILE("RankingDB.cpp");

namespace ranking {
namespace {

const wchar_t* const kTag = L"db";

void ResetStatement(blood::DbTransaction* tx)
{
    if (tx && tx->stmt) SQLSetStmtAttrW(tx->stmt, (SQLINTEGER)0, NULL, 0);
}

bool Finish(blood::DbTransaction* tx, int* dbRet)
{
    ResetStatement(tx);
    blood::Db::ReleaseTransaction(tx);
    return *dbRet == 0;
}

void BindReturn(blood::DbTransaction* tx, int* dbRet)
{
    SQLLEN indicator = 0;
    tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &indicator);
}

bool BindOutputInt(blood::DbTransaction* tx, int index, void* value, int cType, int sqlType)
{
    SQLLEN indicator = 0;
    return tx->BindParam(index, SQL_PARAM_OUTPUT, value, 0, 0, sqlType, cType, &indicator);
}

void BindNullableString(blood::DbTransaction* tx, int index, const wchar_t* text,
                        int columnSize, int bufferLength)
{
    // SQLBindParameter retains the indicator pointer until Execute, so it must outlive this call.
    static thread_local SQLLEN indicators[32];
    SQLLEN& indicator = indicators[index];
    indicator = (text[0] == 0) ? SQL_NULL_DATA : SQL_NTS;
    void* value = (text[0] == 0) ? NULL : (void*)text;
    int length = (text[0] == 0) ? 0 : bufferLength;
    tx->BindParam(index, SQL_PARAM_INPUT, value, length, columnSize,
                  SQL_WVARCHAR, SQL_C_WCHAR, &indicator);
}

void BindTimestamp(blood::DbTransaction* tx, int index, i64 when, SQL_TIMESTAMP_STRUCT* ts)
{
    blood::Db::TimeToTimestamp((time_t)when, ts);
    SQLLEN indicator = SQL_NTS;
    // The original binds BufferLength=0x10, ColumnSize=0x13.
    tx->BindParam(index, SQL_PARAM_INPUT, ts, (int)sizeof(SQL_TIMESTAMP_STRUCT), 19,
                  SQL_TIMESTAMP, SQL_C_TYPE_TIMESTAMP, &indicator);
}

time_t TimestampValue(const SQL_TIMESTAMP_STRUCT& ts, SQLLEN indicator)
{
    if (indicator == SQL_NULL_DATA) return (time_t)-1;
    return blood::Db::TimestampToTime(ts);
}

// Bind the twelve dbo.RankingSeason columns in the SELECT order of the stored procedure.
bool BindSeasonColumns(blood::DbTransaction* tx, RankingSeasonInfo* info,
                       SQLLEN* ind, SQL_TIMESTAMP_STRUCT* ts)
{
    if (!tx->BindCol(1, SQL_C_SLONG, &info->rankingSeasonNumber, sizeof(int), &ind[0])) return false;
    if (!tx->BindCol(2, SQL_C_WCHAR, info->rankingSeasonName, 0x102, &ind[1])) return false;
    // NOTE: the original stores SQL SeasonContentsType in +0x106 and SeasonContentsScheduleNumber
    // in +0x108; the frozen header names those two members the other way around.
    if (!tx->BindCol(3, SQL_C_SSHORT, &info->seasonContentsScheduleNumber, sizeof(i16), &ind[2])) return false;
    if (!tx->BindCol(4, SQL_C_SLONG, &info->seasonContentsType, sizeof(int), &ind[3])) return false;
    if (!tx->BindCol(5, SQL_C_SSHORT, &info->playerType, sizeof(i16), &ind[4])) return false;
    if (!tx->BindCol(6, SQL_C_SBIGINT, &info->rankingMinimumPrimaryScore, sizeof(i64), &ind[5])) return false;
    if (!tx->BindCol(7, SQL_C_TYPE_TIMESTAMP, &ts[0], sizeof(SQL_TIMESTAMP_STRUCT), &ind[6])) return false;
    if (!tx->BindCol(8, SQL_C_TYPE_TIMESTAMP, &ts[1], sizeof(SQL_TIMESTAMP_STRUCT), &ind[7])) return false;
    if (!tx->BindCol(9, SQL_C_TYPE_TIMESTAMP, &ts[2], sizeof(SQL_TIMESTAMP_STRUCT), &ind[8])) return false;
    if (!tx->BindCol(10, SQL_C_SSHORT, &info->seasonState, sizeof(i16), &ind[9])) return false;
    if (!tx->BindCol(11, SQL_C_TYPE_TIMESTAMP, &ts[3], sizeof(SQL_TIMESTAMP_STRUCT), &ind[10])) return false;
    if (!tx->BindCol(12, SQL_C_TYPE_TIMESTAMP, &ts[4], sizeof(SQL_TIMESTAMP_STRUCT), &ind[11])) return false;
    return true;
}

void ClearSeason(RankingSeasonInfo* info)
{
    info->rankingSeasonNumber = 0;
    memset(info->rankingSeasonName, 0, sizeof(info->rankingSeasonName));
    info->seasonContentsScheduleNumber = 0;
    info->seasonContentsType = 0;
    info->playerType = 0;
    info->rankingMinimumPrimaryScore = 0;
    info->startTime = info->endTime = info->resultExpirationTime = 0;
    info->seasonState = 0;
    info->seasonStateModificationTime = info->registrationTime = 0;
}

void StoreSeasonTimes(RankingSeasonInfo* info, const SQL_TIMESTAMP_STRUCT* ts, const SQLLEN* ind)
{
    info->startTime = TimestampValue(ts[0], ind[6]);
    info->endTime = TimestampValue(ts[1], ind[7]);
    info->resultExpirationTime = TimestampValue(ts[2], ind[8]);
    info->seasonStateModificationTime = TimestampValue(ts[3], ind[10]);
    info->registrationTime = TimestampValue(ts[4], ind[11]);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// usp_LoadActivatedSeason / usp_LoadResultSeason
// ---------------------------------------------------------------------------------------------
bool RankingDB_LoadActivatedSeason(int* dbRet, RankingSeasonManager* seasons)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadActivatedSeason";
    if (!seasons) {
        LOG(0, 0x18, L"== CRASH == [%s], %s; invalid parameter, seasonManager:0x%p",
            kTag, kFunc, (void*)seasons);
        blood::Assert_FailW(kSourceFile, 0x18, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x1e, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadActivatedSeason}")) {
        LOG(0, 0x24, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadActivatedSeason}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[12] = { 0, SQL_NTS, 0, 0, 0, 0, SQL_NTS, SQL_NTS, SQL_NTS, 0, SQL_NTS, SQL_NTS };
    SQL_TIMESTAMP_STRUCT ts[5];
    memset(ts, 0, sizeof(ts));
    RankingSeasonInfo info;
    ClearSeason(&info);
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = BindSeasonColumns(tx, &info, ind, ts) && bound;
    if (!bound) {
        LOG(0, 0x93, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x60, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    for (;;) {
        ClearSeason(&info);
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0x71, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) {
            if (*dbRet != 0)
                LOG(0, 0x88, L"[%s], %s; failed to load activated season result schedule, "
                    L"rankingSeasonNumber:%d", kTag, kFunc, info.rankingSeasonNumber);
            break;
        }
        StoreSeasonTimes(&info, ts, ind);
        if (seasons->AddActivatedSeason(info) != 0) {
            LOG(0, 0x83, L"[%s], %s; failed to add activated season info, rankingSeasonNumber:%d",
                kTag, kFunc, info.rankingSeasonNumber);
            break;
        }
        if (!RankingDB_LoadSeasonResultSchedule(dbRet, true, info.rankingSeasonNumber, seasons)) break;
    }
    return Finish(tx, dbRet);
}

bool RankingDB_LoadResultSeason(int* dbRet, RankingSeasonManager* seasons)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadResultSeason";
    if (!seasons) {
        LOG(0, 0x9a, L"== CRASH == [%s], %s; invalid parameter, seasonManager:0x%p",
            kTag, kFunc, (void*)seasons);
        blood::Assert_FailW(kSourceFile, 0x9a, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0xa0, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadResultSeason}")) {
        LOG(0, 0xa6, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadResultSeason}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[12] = { 0, SQL_NTS, 0, 0, 0, 0, SQL_NTS, SQL_NTS, SQL_NTS, 0, SQL_NTS, SQL_NTS };
    SQL_TIMESTAMP_STRUCT ts[5];
    memset(ts, 0, sizeof(ts));
    RankingSeasonInfo info;
    ClearSeason(&info);
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = BindSeasonColumns(tx, &info, ind, ts) && bound;
    if (!bound) {
        LOG(0, 0x114, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0xe1, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    for (;;) {
        ClearSeason(&info);
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0xf2, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) {
            if (*dbRet != 0)
                LOG(0, 0x109, L"[%s], %s; failed to load result season result schedule, "
                    L"rankingSeasonNumber:%d", kTag, kFunc, info.rankingSeasonNumber);
            break;
        }
        StoreSeasonTimes(&info, ts, ind);
        if (seasons->AddResultSeason(info) != 0) {
            LOG(0, 0x104, L"[%s], %s; failed to add result season info, rankingSeasonNumber:%d",
                kTag, kFunc, info.rankingSeasonNumber);
            break;
        }
        if (!RankingDB_LoadSeasonResultSchedule(dbRet, false, info.rankingSeasonNumber, seasons)) break;
    }
    return Finish(tx, dbRet);
}

bool RankingDB_LoadSeasonResultSchedule(int* dbRet, bool isActivated, int seasonNumber,
                                        RankingSeasonManager* seasons)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadSeasonResultSchedule";
    if (!seasons) {
        LOG(0, 0x11b, L"== CRASH == [%s], %s; invalid parameter, seasonManager:0x%p",
            kTag, kFunc, (void*)seasons);
        blood::Assert_FailW(kSourceFile, 0x11b, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x121, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadSeasonResultSchedule(?)}")) {
        LOG(0, 0x127, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadSeasonResultSchedule(?)}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[7] = { 0, 0, SQL_NTS, SQL_NTS, SQL_NTS, 0, 0 };
    SQL_TIMESTAMP_STRUCT ts[2];
    memset(ts, 0, sizeof(ts));
    RankingSeasonResultScheduleInfo info;
    memset(&info, 0, sizeof(info));
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &seasonNumber, (int)sizeof(int), 0,
                          SQL_INTEGER, SQL_C_SLONG, &ind[1]) && bound;
    bound = tx->BindCol(1, SQL_C_SLONG, &info.rankingSeasonNumber, sizeof(int), &ind[2]) && bound;
    bound = tx->BindCol(2, SQL_C_SSHORT, &info.rankingResultScheduleNumber, sizeof(i16), &ind[3]) && bound;
    bound = tx->BindCol(3, SQL_C_WCHAR, info.scheduleName, 0x102, &ind[4]) && bound;
    bound = tx->BindCol(4, SQL_C_TYPE_TIMESTAMP, &ts[0], sizeof(SQL_TIMESTAMP_STRUCT), &ind[5]) && bound;
    bound = tx->BindCol(5, SQL_C_TYPE_TIMESTAMP, &ts[1], sizeof(SQL_TIMESTAMP_STRUCT), &ind[6]) && bound;
    bound = tx->BindCol(6, SQL_C_SSHORT, &info.rankingResultRewardGroupId, sizeof(u16), &ind[6]) && bound;
    bound = tx->BindCol(7, SQL_C_BIT, &info.isFinalityResult, sizeof(bool), &ind[6]) && bound;
    if (!bound) {
        LOG(0, 0x17c, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x157, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    for (;;) {
        memset(&info, 0, sizeof(info));
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0x165, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) {
            if (*dbRet == 0) break;
            LOG(0, 0x171, L"[%s], %s; failed to add result schedule, rankingSeasonNumber:%d, "
                L"rankingResultScheduleNumber:%d", kTag, kFunc, info.rankingSeasonNumber,
                info.rankingResultScheduleNumber);
            break;
        }
        info.rankingResultDetermineTime = (time_t)TimestampValue(ts[0], ind[5]);
        info.rankingResultExpirationTime = (time_t)TimestampValue(ts[1], ind[6]);
        if (seasons->AddResultSchedule(isActivated, info) != 0) {
            LOG(0, 0x171, L"[%s], %s; failed to add result schedule, rankingSeasonNumber:%d, "
                L"rankingResultScheduleNumber:%d", kTag, kFunc, info.rankingSeasonNumber,
                info.rankingResultScheduleNumber);
            break;
        }
    }
    return Finish(tx, dbRet);
}

bool RankingDB_LoadLastAccumulateSeasonScoreTaskTime(int* dbRet, RankingSeasonManager* seasons)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadLastAccumulateSeasonScoreTaskTime";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x185, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadLastAccumulateSeasonScoreTaskTime}")) {
        LOG(0, 0x18b, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadLastAccumulateSeasonScoreTaskTime}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[2] = { 0, SQL_NTS };
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    unsigned char isCompletion = 0;
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = tx->BindCol(1, SQL_C_TYPE_TIMESTAMP, &ts, sizeof(ts), &ind[1]) && bound;
    bound = tx->BindCol(2, SQL_C_BIT, &isCompletion, sizeof(isCompletion), &ind[1]) && bound;
    if (!bound) {
        LOG(0, 0x1ca, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x1ac, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    int rc = tx->Fetch();
    if (rc == -1)
        LOG(0, 0x1b5, L"[%s], %s; failed to fetch", kTag, kFunc);
    else if (rc == 0)
        LOG(1, 0x1b9, L"[%s], %s; sql no data", kTag, kFunc);
    else if (*dbRet == 0) {
        i64 taskTime = (i64)TimestampValue(ts, ind[1]);
        if (taskTime > 0 && seasons) {
            seasons->SetLastAccumulateTaskTime(taskTime, (i64)time(NULL));
        }
    }
    return Finish(tx, dbRet);
}

bool RankingDB_LoadSeasonScorePerJob(int* dbRet, int seasonContentsType, short seasonNumber,
                                     short jobNumber, PlayerManager* players, RankingBoardManager* boards)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadSeasonScorePerJob";
    if (!boards) {
        LOG(0, 0x1d1, L"== CRASH == [%s], %s; invalid parameter, scoreManager:0x%p",
            kTag, kFunc, (void*)boards);
        blood::Assert_FailW(kSourceFile, 0x1d1, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x1d7, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadSeasonScorePerJob(?, ?, ?)}")) {
        LOG(0, 0x1dd, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadSeasonScorePerJob(?, ?, ?)}");
        return Finish(tx, dbRet);
    }
    int limitCount = GetMaxRankingCount();   // original reads config+0x58 (max-ranking-count) here
    int seasonValue = static_cast<int>(seasonNumber);
    SQLLEN ind[16] = { 0, 0, 0, 0, 0, 0, SQL_NTS, 0, 0, 0, 0, 0, SQL_NTS, 0, 0, SQL_NTS };
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    int rowSeasonNumber = 0;
    i64 playerId = 0, accPrimary = 0, accSecondary = 0, guildId = 0, logId = 0;
    i16 worldId = 0, job = 0;
    wchar_t playerName[0x21] = {}, guildName[0x21] = {}, logSummary[0x191] = {};
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &seasonValue, (int)sizeof(int), 0,
                          SQL_INTEGER, SQL_C_SLONG, &ind[1]) && bound;
    bound = tx->BindParam(3, SQL_PARAM_INPUT, &limitCount, (int)sizeof(int), 0,
                          SQL_INTEGER, SQL_C_SLONG, &ind[2]) && bound;
    bound = tx->BindParam(4, SQL_PARAM_INPUT, &jobNumber, (int)sizeof(i16), 0,
                          SQL_SMALLINT, SQL_C_SSHORT, &ind[3]) && bound;
    bound = tx->BindCol(1, SQL_C_SLONG, &rowSeasonNumber, sizeof(int), &ind[4]) && bound;
    bound = tx->BindCol(2, SQL_C_SBIGINT, &playerId, sizeof(i64), &ind[5]) && bound;
    bound = tx->BindCol(3, SQL_C_WCHAR, playerName, 0x48, &ind[6]) && bound;
    bound = tx->BindCol(4, SQL_C_SBIGINT, &accPrimary, sizeof(i64), &ind[7]) && bound;
    bound = tx->BindCol(5, SQL_C_SBIGINT, &accSecondary, sizeof(i64), &ind[8]) && bound;
    bound = tx->BindCol(6, SQL_C_SSHORT, &worldId, sizeof(i16), &ind[9]) && bound;
    bound = tx->BindCol(7, SQL_C_SSHORT, &job, sizeof(i16), &ind[10]) && bound;
    bound = tx->BindCol(8, SQL_C_SBIGINT, &guildId, sizeof(i64), &ind[11]) && bound;
    bound = tx->BindCol(9, SQL_C_WCHAR, guildName, 0x48, &ind[12]) && bound;
    bound = tx->BindCol(10, SQL_C_SBIGINT, &logId, sizeof(i64), &ind[13]) && bound;
    bound = tx->BindCol(11, SQL_C_TYPE_TIMESTAMP, &ts, sizeof(ts), &ind[14]) && bound;
    bound = tx->BindCol(12, SQL_C_WCHAR, logSummary, 0x330, &ind[15]) && bound;
    if (!bound) {
        LOG(0, 0x25f, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x21b, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    const RankingSeasonInfo* season = TheSeasonManager()
        ? TheSeasonManager()->FindSeason(seasonNumber) : NULL;
    u8 playerType = season ? (u8)season->playerType : 1;
    for (;;) {
        playerId = accPrimary = accSecondary = guildId = logId = 0;
        worldId = job = 0;
        playerName[0] = guildName[0] = logSummary[0] = 0;
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0x227, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) {
            if (*dbRet == 0) break;
            break;
        }
        Player* player = players ? players->FindPlayer(playerType, playerId) : NULL;
        if (!player && players) {
            PlayerCreateInfo info = {};
            info.playerId = playerId;
            info.playerName = playerName;
            info.worldId = (u16)worldId;
            info.job = (u16)job;
            info.guildId = guildId;
            info.guildName = guildName;
            info.lastModificationLogId = logId;
            info.logSummary = logSummary;
            info.lastModificationTime = (time_t)TimestampValue(ts, ind[10]);
            player = players->AddPlayer(playerType, (u8)seasonContentsType, info);
            if (!player) {
                LOG(0, 0x236, L"== CRASH == [%s], %s; failed to add player, "
                    L"playerType:%d, seasonContentsType:%d, rankingSeasonNumber:%d, "
                    L"playerId:0x%I64X, playerName:%s, accumulatedPrimaryScore:0x%I64X, "
                    L"accumulatedSecondaryScore:0x%I64X, worldId:%d, job:%d, guildId:0x%I64X, "
                    L"guildName:%s, lastModificationLogId:0x%I64X, lastModificationTime:0x%I64X, "
                    L"logSummary:%s", kTag, kFunc, (int)playerType, seasonContentsType,
                    seasonNumber, (u64)playerId, playerName, (u64)accPrimary, (u64)accSecondary,
                    (int)worldId, (int)job, (u64)guildId, guildName, (u64)logId,
                    (u64)TimestampValue(ts, ind[10]), logSummary);
                blood::Assert_FailW(kSourceFile, 0x236, L"== CRASH == [%s], %s; ...", kTag);
                break;
            }
        }
        RankingScore score = {};
        score.v[0] = accPrimary;
        score.v[1] = accSecondary;
        score.v[2] = (u64)TimestampValue(ts, ind[10]);
        u64 accOut[3] = { (u64)accPrimary, (u64)accSecondary, 0 };
        u32 ranking = 0, perJob = 0;
        if (!boards->InsertScoreForRatingScoreType(player, (u8)seasonContentsType, playerType,
                playerId, (u16)job, score, &ranking, &perJob, accOut)) {
            LOG(0, 0x24b, L"== CRASH == [%s], %s; failed to insert score, "
                L"playerType:%d, seasonContentsType:%d, rankingSeasonNumber:%d, "
                L"playerId:0x%I64X, playerName:%s, accumulatedPrimaryScore:0x%I64X, "
                L"accumulatedSecondaryScore:0x%I64X, worldId:%d, job:%d, guildId:0x%I64X, "
                L"guildName:%s, lastModificationLogId:0x%I64X, lastModificationTime:0x%I64X, "
                L"logSummary:%s", kTag, kFunc, (int)playerType, seasonContentsType,
                seasonNumber, (u64)playerId, playerName, (u64)accPrimary, (u64)accSecondary,
                (int)worldId, (int)job, (u64)guildId, guildName, (u64)logId,
                (u64)TimestampValue(ts, ind[10]), logSummary);
            blood::Assert_FailW(kSourceFile, 0x24b, L"== CRASH == [%s], %s; ...", kTag);
            player->Release();
            break;
        }
        if (players) players->UpdateInfo(player, (u8)seasonContentsType, logId, playerName,
                                         (u16)job, guildId, guildName, logSummary);
        player->Release();
    }
    return Finish(tx, dbRet);
}

bool RankingDB_AccumulateSeasonInterimScore(int* dbRet, i64 taskBaseTime)
{
    static const wchar_t* const kFunc = L"RankingDB::AccumulateSeasonInterimScore";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x267, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_AccumulateSeasonInterimScore(?)}")) {
        LOG(0, 0x26d, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_AccumulateSeasonInterimScore(?)}");
        return Finish(tx, dbRet);
    }
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    SQLLEN indicator = 0;
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &indicator);
    blood::Db::TimeToTimestamp((time_t)taskBaseTime, &ts);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &ts, (int)sizeof(ts), 19,
                          SQL_TIMESTAMP, SQL_C_TYPE_TIMESTAMP, &indicator) && bound;
    if (!bound) {
        LOG(0, 0x293, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute())
        LOG(0, 0x289, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
    return Finish(tx, dbRet);
}

// ---------------------------------------------------------------------------------------------
// usp_InsertPlayerSeasonScore - the same procedure, two different field mappings.
// ---------------------------------------------------------------------------------------------
bool RankingDB_InsertPlayerRatingScore(int* dbRet, InsertPlayerRatingScoreJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::InsertPlayerRatingScore";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x29b, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_InsertPlayerSeasonScore(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)}")) {
        LOG(0, 0x2a1, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_InsertPlayerSeasonScore(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)}");
        return Finish(tx, dbRet);
    }
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    SQLLEN indicator = 0;
    i16 contentsType = (i16)job->seasonContentsType;
    i32 scheduleNumber = (i32)job->seasonContentsScheduleNumber;
    i64 primaryScore = job->seasonContentsType == 8
        ? (i64)job->primaryScore : (i64)((u64)(u32)job->primaryScore << 32);
    i64 secondaryScore = 0; // the original binds a zero here, not the wire isWin byte
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &indicator);
    struct { int i; int io; void* p; int len; int col; int sql; int c; } in[] = {
        {2, SQL_PARAM_INPUT, &job->rankingSeasonNumber, 0, 0, SQL_INTEGER, SQL_C_SLONG},
        {3, SQL_PARAM_INPUT, &job->requestId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {4, SQL_PARAM_INPUT, &ts, (int)sizeof(ts), 19, SQL_TIMESTAMP, SQL_C_TYPE_TIMESTAMP},
        {5, SQL_PARAM_INPUT, &contentsType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {6, SQL_PARAM_INPUT, &scheduleNumber, 0, 0, SQL_INTEGER, SQL_C_SLONG},
        {7, SQL_PARAM_INPUT, &job->playerId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {8, SQL_PARAM_INPUT, &job->playerType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {9, SQL_PARAM_INPUT, job->playerName, 0x42, 0x20, SQL_WVARCHAR, SQL_C_WCHAR},
        {10, SQL_PARAM_INPUT, &job->defaultPrimaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {11, SQL_PARAM_INPUT, &primaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {12, SQL_PARAM_INPUT, &secondaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {13, SQL_PARAM_INPUT, &job->worldId, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {14, SQL_PARAM_INPUT, &job->job, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {15, SQL_PARAM_INPUT, &job->guildId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT}
    };
    SQLLEN ind[22] = { 0 };
    for (size_t i = 0; i < sizeof(in) / sizeof(in[0]) && bound; ++i) {
        if (in[i].i == 4) { BindTimestamp(tx, 4, job->requestTime, &ts); continue; }
        ind[in[i].i] = (in[i].c == SQL_C_WCHAR) ? SQL_NTS : 0;
        bound = tx->BindParam(in[i].i, in[i].io, in[i].p, in[i].len, in[i].col,
                              in[i].sql, in[i].c, &ind[in[i].i]);
    }
    BindNullableString(tx, 16, job->guildName, 0x20, 0x42);
    BindNullableString(tx, 17, job->logSummary, 0x190, 0x322);
    bound = BindOutputInt(tx, 18, &job->lastModificationLogId, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 19, &job->accumulatedPrimaryScore, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 20, &job->accumulatedSecondaryScore, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 21, &job->isBlock, SQL_C_BIT, SQL_BIT) && bound;
    if (!bound) {
        LOG(0, 0x2fa, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x2ee, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    if (*dbRet == 0)
        LOG(1, 0x2f5, L"[%s], %s; insert player season score ok, "
            L"rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, "
            L"seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, "
            L"playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:%d, "
            L"ratingScore:%d, isWin:%d, worldId:%d, insertReason:%d, job:%d, "
            L"guildId:0x%I64X, guildName:%s, logSummary:%s, "
            L"accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d",
            kTag, kFunc, job->rankingSeasonNumber, (u64)job->requestId, (u64)job->requestTime,
            (int)job->seasonContentsType, (int)job->seasonContentsScheduleNumber,
            (int)job->playerType, (u64)job->playerId, (int)job->playerType, job->playerName,
            (u64)job->defaultPrimaryScore, job->primaryScore, (int)job->isWin,
            (int)job->worldId, (int)job->insertReason, (int)job->job, (u64)job->guildId,
            job->guildName, job->logSummary, (u64)job->accumulatedPrimaryScore,
            (u64)job->accumulatedSecondaryScore, (int)job->isBlock);
    return Finish(tx, dbRet);
}

bool RankingDB_InsertRankingScore(int* dbRet, InsertRankingScoreJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::InsertRankingScore";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x302, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_InsertPlayerSeasonScore(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)}")) {
        LOG(0, 0x308, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_InsertPlayerSeasonScore(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)}");
        return Finish(tx, dbRet);
    }
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    SQLLEN indicator = 0;
    i16 contentsType = (i16)job->seasonContentsType;
    i32 scheduleNumber = (i32)job->seasonContentsScheduleNumber;
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &indicator);
    struct { int i; int io; void* p; int len; int col; int sql; int c; } in[] = {
        {2, SQL_PARAM_INPUT, &job->rankingSeasonNumber, 0, 0, SQL_INTEGER, SQL_C_SLONG},
        {3, SQL_PARAM_INPUT, &job->requestId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {4, SQL_PARAM_INPUT, &ts, (int)sizeof(ts), 19, SQL_TIMESTAMP, SQL_C_TYPE_TIMESTAMP},
        {5, SQL_PARAM_INPUT, &contentsType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {6, SQL_PARAM_INPUT, &scheduleNumber, 0, 0, SQL_INTEGER, SQL_C_SLONG},
        {7, SQL_PARAM_INPUT, &job->playerId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {8, SQL_PARAM_INPUT, &job->playerType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {9, SQL_PARAM_INPUT, job->playerName, 0x42, 0x20, SQL_WVARCHAR, SQL_C_WCHAR},
        {10, SQL_PARAM_INPUT, &job->defaultPrimaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {11, SQL_PARAM_INPUT, &job->primaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {12, SQL_PARAM_INPUT, &job->secondaryScore, 0, 0, SQL_BIGINT, SQL_C_SBIGINT},
        {13, SQL_PARAM_INPUT, &job->worldId, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {14, SQL_PARAM_INPUT, &job->job, 0, 0, SQL_SMALLINT, SQL_C_SSHORT},
        {15, SQL_PARAM_INPUT, &job->guildId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT}
    };
    SQLLEN ind[22] = { 0 };
    for (size_t i = 0; i < sizeof(in) / sizeof(in[0]) && bound; ++i) {
        if (in[i].i == 4) { BindTimestamp(tx, 4, job->requestTime, &ts); continue; }
        ind[in[i].i] = (in[i].c == SQL_C_WCHAR) ? SQL_NTS : 0;
        bound = tx->BindParam(in[i].i, in[i].io, in[i].p, in[i].len, in[i].col,
                              in[i].sql, in[i].c, &ind[in[i].i]);
    }
    BindNullableString(tx, 16, job->guildName, 0x20, 0x40);
    BindNullableString(tx, 17, job->logSummary, 0x190, 0x320);
    bound = BindOutputInt(tx, 18, &job->lastModificationLogId, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 19, &job->accumulatedPrimaryScore, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 20, &job->accumulatedSecondaryScore, SQL_C_SBIGINT, SQL_BIGINT) && bound;
    bound = BindOutputInt(tx, 21, &job->isBlock, SQL_C_BIT, SQL_BIT) && bound;
    if (!bound) {
        LOG(0, 0x34f, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x343, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    if (*dbRet == 0)
        LOG(1, 0x34a, L"[%s], %s; insert ranking score ok, "
            L"rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, "
            L"seasonConstentsType:%d, seasonContentsScheduleNumber:%d, playerId:0x%I64X, "
            L"playerType:%d, playerName:%s, defaultPrimaryScore:0x%I64X, "
            L"primaryScore:0x%I64X, secondaryScore:0x%I64X, worldId:%d, insertReason:%d, "
            L"job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, "
            L"accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d",
            kTag, kFunc, job->rankingSeasonNumber, (u64)job->requestId, (u64)job->requestTime,
            (int)job->seasonContentsType, (int)job->seasonContentsScheduleNumber,
            (u64)job->playerId, (int)job->playerType, job->playerName,
            (u64)job->defaultPrimaryScore, (u64)job->primaryScore, (u64)job->secondaryScore,
            (int)job->worldId, (int)job->insertReason, (int)job->job, (u64)job->guildId,
            job->guildName, job->logSummary, (u64)job->accumulatedPrimaryScore,
            (u64)job->accumulatedSecondaryScore, (int)job->isBlock);
    return Finish(tx, dbRet);
}

// ---------------------------------------------------------------------------------------------
// Blacklist procedures
// ---------------------------------------------------------------------------------------------
bool RankingDB_DeleteBlackList(int* dbRet, DeleteBlackListJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::DeleteBlackList";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x357, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_DeleteBlackList(?, ?)}")) {
        LOG(0, 0x35d, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_DeleteBlackList(?, ?)}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind = 0;
    i16 playerType = (i16)job->playerType;
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &job->playerId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT, &ind) && bound;
    bound = tx->BindParam(3, SQL_PARAM_INPUT, &playerType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT, &ind) && bound;
    if (!bound) {
        LOG(0, 0x376, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x36c, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    return Finish(tx, dbRet);
}

bool RankingDB_InsertBlackList(int* dbRet, InsertBlackListJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::InsertBlackList";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x37e, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_InsertBlackList(?, ?)}")) {
        LOG(0, 900, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_InsertBlackList(?, ?)}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind = 0;
    i16 playerType = (i16)job->playerType;
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &job->playerId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT, &ind) && bound;
    bound = tx->BindParam(3, SQL_PARAM_INPUT, &playerType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT, &ind) && bound;
    if (!bound) {
        LOG(0, 0x39d, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x393, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    return Finish(tx, dbRet);
}

// ---------------------------------------------------------------------------------------------
// Result-list procedures
// ---------------------------------------------------------------------------------------------
bool RankingDB_RetrieveRankingResultList(int* dbRet, RetrieveRankingResultListJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::RetrieveRankingResultList";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x3a5, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_RetrieveRankingResultList(?, ?)}")) {
        LOG(0, 0x3ab, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_RetrieveRankingResultList(?, ?)}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[14] = { 0, 0, 0, 0, 0, 0, 0, 0, SQL_NTS, 0, 0, 0, 0, 0 };
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    RankingResultRecord r;
    memset(&r, 0, sizeof(r));
    i16 playerType = 1; // literal 1 in the original assembly (UNVERIFIED intent)
    char* p = reinterpret_cast<char*>(&r);
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &job->playerId, 0, 0, SQL_BIGINT, SQL_C_SBIGINT, &ind[1]) && bound;
    bound = tx->BindParam(3, SQL_PARAM_INPUT, &playerType, 0, 0, SQL_SMALLINT, SQL_C_SSHORT, &ind[2]) && bound;
    // columns bind at ind[col+2] (ind[0..2] belong to the three parameters)
    bound = tx->BindCol(1, SQL_C_SBIGINT, &r.v[0], sizeof(i64), &ind[3]) && bound;
    bound = tx->BindCol(2, SQL_C_SLONG, p + 0x08, sizeof(i32), &ind[4]) && bound;
    bound = tx->BindCol(3, SQL_C_SSHORT, p + 0x0c, sizeof(i16), &ind[5]) && bound;
    bound = tx->BindCol(4, SQL_C_SSHORT, p + 0x0e, sizeof(i16), &ind[6]) && bound;
    bound = tx->BindCol(5, SQL_C_SSHORT, p + 0x10, sizeof(i16), &ind[7]) && bound;
    bound = tx->BindCol(6, SQL_C_SSHORT, p + 0x12, sizeof(i16), &ind[8]) && bound;
    bound = tx->BindCol(7, SQL_C_SLONG, p + 0x14, sizeof(i32), &ind[9]) && bound;
    bound = tx->BindCol(8, SQL_C_SLONG, p + 0x18, sizeof(i32), &ind[10]) && bound;
    bound = tx->BindCol(9, SQL_C_TYPE_TIMESTAMP, &ts, sizeof(ts), &ind[11]) && bound;
    bound = tx->BindCol(10, SQL_C_SBIGINT, &r.v[5], sizeof(i64), &ind[12]) && bound;
    bound = tx->BindCol(11, SQL_C_SBIGINT, &r.v[6], sizeof(i64), &ind[13]) && bound;
    if (!bound) {
        LOG(0, 0x3ec, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x3cb, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    for (;;) {
        memset(&r, 0, sizeof(r));
        memset(&ts, 0, sizeof(ts));
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0x3d8, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) break;
        if (ind[11] != SQL_NULL_DATA) r.v[4] = (u64)blood::Db::TimestampToTime(ts);
        job->results.push_back(r);
    }
    return Finish(tx, dbRet);
}

bool RankingDB_LoadGuildRankingResultList(int* dbRet, LoadGuildRankingResultListJob* job)
{
    static const wchar_t* const kFunc = L"RankingDB::LoadGuildRankingResultList";
    blood::DbTransaction* tx = blood::Db::AcquireTransaction(kRankingDbId);
    if (!tx) {
        *dbRet = 1;
        LOG(0, 0x3f4, L"[%s], %s; failed to acquire transaction, dbId:%d", kTag, kFunc, kRankingDbId);
        return false;
    }
    ResetStatement(tx);
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadGuildRankingResultList(?, ?, ?)}")) {
        LOG(0, 0x3fa, L"[%s], %s; failed to prepare sql, query:%s", kTag, kFunc,
            L"{?=CALL dbo.usp_LoadGuildRankingResultList(?, ?, ?)}");
        return Finish(tx, dbRet);
    }
    SQLLEN ind[10] = { 0, 0, 0, 0, SQL_NTS, 0, 0, 0, SQL_NTS, 0 };
    SQL_TIMESTAMP_STRUCT ts;
    memset(&ts, 0, sizeof(ts));
    RankingResultRecord r;
    memset(&r, 0, sizeof(r));
    i64 unusedColumn10 = 0; // the original binds this column but never stores it in the record
    char* p = reinterpret_cast<char*>(&r);
    bool bound = tx->BindParam(1, SQL_PARAM_OUTPUT, dbRet, 0, 0, SQL_INTEGER, SQL_C_SLONG, &ind[0]);
    bound = tx->BindParam(2, SQL_PARAM_INPUT, &job->clusterId, 0, 0, SQL_SMALLINT, SQL_C_SSHORT, &ind[1]) && bound;
    bound = tx->BindParam(3, SQL_PARAM_INPUT, &job->worldId, (int)sizeof(int), 0, SQL_INTEGER, SQL_C_SLONG, &ind[2]) && bound;
    bound = tx->BindParam(4, SQL_PARAM_INPUT, &job->startSearchKey, 0, 0, SQL_BIGINT, SQL_C_SBIGINT, &ind[3]) && bound;
    bound = tx->BindCol(1, SQL_C_SBIGINT, &r.v[1], sizeof(i64), &ind[4]) && bound;
    bound = tx->BindCol(2, SQL_C_SLONG, p + 0x18, sizeof(i32), &ind[5]) && bound;
    bound = tx->BindCol(3, SQL_C_SSHORT, p + 0x14, sizeof(i16), &ind[6]) && bound;
    bound = tx->BindCol(4, SQL_C_SSHORT, p + 0x1c, sizeof(i16), &ind[7]) && bound;
    bound = tx->BindCol(5, SQL_C_SSHORT, p + 0x10, sizeof(i16), &ind[8]) && bound;
    bound = tx->BindCol(6, SQL_C_SSHORT, p + 0x12, sizeof(i16), &ind[9]) && bound;
    bound = tx->BindCol(7, SQL_C_SLONG, p + 0x20, sizeof(i32), &ind[9]) && bound;
    bound = tx->BindCol(8, SQL_C_TYPE_TIMESTAMP, &ts, sizeof(ts), &ind[9]) && bound;
    bound = tx->BindCol(9, SQL_C_SBIGINT, &r.v[6], sizeof(i64), &ind[9]) && bound;
    bound = tx->BindCol(10, SQL_C_SBIGINT, &unusedColumn10, sizeof(i64), &ind[9]) && bound;
    if (!bound) {
        LOG(0, 0x43d, L"[%s], %s; failed to bind sql", kTag, kFunc);
        return Finish(tx, dbRet);
    }
    if (!tx->Execute()) {
        LOG(0, 0x41c, L"[%s], %s; failed to execute stored procedure, dbRetValue:%d", kTag, kFunc, *dbRet);
        return Finish(tx, dbRet);
    }
    for (;;) {
        memset(&r, 0, sizeof(r));
        memset(&ts, 0, sizeof(ts));
        int rc = tx->Fetch();
        if (rc == -1) {
            LOG(0, 0x429, L"[%s], %s; failed to fetch", kTag, kFunc);
            break;
        }
        if (rc == 0) break;
        if (ind[9] != SQL_NULL_DATA) r.v[5] = (u64)blood::Db::TimestampToTime(ts);
        job->results.push_back(r);
    }
    return Finish(tx, dbRet);
}

} // namespace ranking
