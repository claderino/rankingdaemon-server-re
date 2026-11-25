// Original: JobContext.cpp - asynchronous jobs and their wire replies.
// PlayerManager.h must come before RankingBoardManager.h: the frozen board header names
// Player without declaring it.
#include "PlayerManager.h"
#include "JobContext.h"
#include "RankingDB.h"
#include "RankingSeason.h"
#include "RankingBoardManager.h"

SOURCE_FILE("JobContext.cpp");

namespace ranking {
namespace {

const wchar_t* const kTag = L"job context";

// Layout of a seasonContentsType -> player-type group (sub_0B760 / sub_0D6F0):
// <1 -> 0, 1..7 -> 1, 8 -> 2, 9 -> 1.
int PlayerTypeGroup(u8 contentsType) {
    if (contentsType < 1) return 0;
    if (contentsType <= 7) return 1;
    if (contentsType == 8) return 2;
    return 1; // 9
}

// The global default score triple of the original (DAT_...0A1008..0A1018) is in the
// daemon's BSS.  It is not exposed by the frozen headers; UNVERIFIED: assumed to be zero.
RankingScore DefaultScore() {
    RankingScore s = {};
    return s;
}

#define RATING_FIELDS(j) \
    (j)->rankingSeasonNumber, (u64)(j)->requestId, (u64)(j)->requestTime, \
    (int)(j)->seasonContentsType, (int)(j)->seasonContentsScheduleNumber, \
    (int)(j)->playerType, (u64)(j)->playerId, (int)(j)->playerType, \
    (j)->playerName, (u64)(j)->defaultPrimaryScore, (j)->primaryScore, \
    (int)(j)->isWin, (int)(j)->worldId, (int)(j)->insertReason, \
    (int)(j)->job, (u64)(j)->guildId, (j)->guildName, (j)->logSummary, \
    (u64)(j)->accumulatedPrimaryScore, (u64)(j)->accumulatedSecondaryScore, \
    (int)(j)->isBlock

#define RANKING_FIELDS(j) \
    (j)->rankingSeasonNumber, (u64)(j)->requestId, (u64)(j)->requestTime, \
    (int)(j)->seasonContentsType, (int)(j)->seasonContentsScheduleNumber, \
    (u64)(j)->playerId, (int)(j)->playerType, (j)->playerName, \
    (u64)(j)->defaultPrimaryScore, (u64)(j)->primaryScore, (u64)(j)->secondaryScore, \
    (int)(j)->worldId, (int)(j)->insertReason, (int)(j)->job, \
    (u64)(j)->guildId, (j)->guildName, (j)->logSummary, \
    (u64)(j)->accumulatedPrimaryScore, (u64)(j)->accumulatedSecondaryScore, \
    (int)(j)->isBlock

// Verbatim log formats (the duplicated "playerType" is present in the original).
// Defined as macros so that they concatenate with the per-call message prefix at compile time.
#define RATING_STATE_FMT \
    L"rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, " \
    L"seasonContentsScheduleNumber:%d, playerType:%d, playerId:0x%I64X, playerType:%d, " \
    L"playerName:%s, defaultPrimaryScore:%d, ratingScore:%d, isWin:%d, worldId:%d, " \
    L"insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, " \
    L"accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d"
#define RANKING_STATE_FMT \
    L"rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:0x%I64X, seasonConstentsType:%d, " \
    L"seasonContentsScheduleNumber:%d, playerId:0x%I64X, playerType:%d, playerName:%s, " \
    L"defaultPrimaryScore:0x%I64X, primaryScore:0x%I64X, secondaryScore:0x%I64X, " \
    L"worldId:%d, insertReason:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s, " \
    L"accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, isBlock:%d"

} // namespace

Job::~Job() {}
bool Job::Initialize(blood::Packet*) { return false; }
bool Job::verifyParameter(u16*) { return false; }
bool Job::handleJob(u16*) { return false; }

// ---------------------------------------------------------------------------------------------
// InsertPlayerRatingScoreJob
// ---------------------------------------------------------------------------------------------
InsertPlayerRatingScoreJob::InsertPlayerRatingScoreJob()
    : rankingSeasonNumber(0), requestId(0), requestTime((i64)time(NULL)),
      seasonContentsType(0), seasonContentsScheduleNumber(0), playerId(0), playerType(0),
      defaultPrimaryScore(0), primaryScore(0), secondaryScore(0), worldId(0), job(0),
      guildId(0), lastModificationLogId(0), accumulatedPrimaryScore(0),
      accumulatedSecondaryScore(0), isBlock(0), insertReason(0), isWin(0),
      ranking(0), rankingPerJob(0)
{
    memset(playerName, 0, sizeof(playerName));
    memset(guildName, 0, sizeof(guildName));
    memset(logSummary, 0, sizeof(logSummary));
}

bool InsertPlayerRatingScoreJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x9e, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"InsertPlayerRatingScoreJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x9e,
            L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    // Packet_Decompose reads the command first; "hi" is the command and the first field.
    // Wire order (REPORT_channels 4.1) mapped onto the SP parameters named in the SQL source.
    short n = 0;
    n = blood::Packet_Decompose(packet, "hiqQqhQiQqchsqcqss", &n,
        &rankingSeasonNumber, &requestId, &playerType, &playerId, &worldId, &insertReason,
        &primaryScore, &isWin, &requestTime, &seasonContentsType,
        &seasonContentsScheduleNumber, playerName, 0x21, &defaultPrimaryScore,
        &job, &guildId, guildName, 0x21, logSummary, 0x191);
    if (n) {
        LOG(1, 0xba, L"[%s], %s; initialize ok, , " RATING_STATE_FMT, kTag,
            L"InsertPlayerRatingScoreJob::Initialize", RATING_FIELDS(this));
        return true;
    }
    LOG(0, 0xb6, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
        L"InsertPlayerRatingScoreJob::Initialize", packet);
    return false;
}

bool InsertPlayerRatingScoreJob::verifyParameter(u16* failReason)
{
    if (rankingSeasonNumber == 0 || requestId == 0 || requestTime == 0 ||
        seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType ||
        seasonContentsScheduleNumber == 0 ||
        playerType < 1 || playerType > 2 ||
        playerId == 0 || isWin > 1 || worldId == 0 || job < 1 || job > 10) {
        LOG(0, 0xfe, L"[%s], %s; failed to insert player rating score, invalid param, " RATING_STATE_FMT,
            kTag, L"InsertPlayerRatingScoreJob::verifyParameter", RATING_FIELDS(this));
        *failReason = 6;
        return false;
    }
    return true;
}

bool InsertPlayerRatingScoreJob::handleJob(u16* failReason)
{
    RankingBoardManager* boards = TheBoardManager();
    if (!boards) {
        LOG(0, 0x10b, L"== CRASH == [%s], %s; failed to insert player season score, "
            L"invalid ranking board manager, " RATING_STATE_FMT, kTag,
            L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        blood::Assert_FailW(kSourceFile, 0x10b, L"== CRASH == [%s], %s; ...", kTag);
        *failReason = 2;
        return false;
    }
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x114, L"== CRASH == [%s], %s; failed to get ranking season mgr, " RATING_STATE_FMT, kTag,
            L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        blood::Assert_FailW(kSourceFile, 0x114, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    if (seasons->IsSeasonExpiredForTime(rankingSeasonNumber) == 1) {
        LOG(0, 0x119, L"[%s], %s; is expired ranking season, " RATING_STATE_FMT, kTag,
            L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        *failReason = 0x10;
        return false;
    }
    *failReason = 4;
    int dbRet = 0;
    bool ok = RankingDB_InsertPlayerRatingScore(&dbRet, this);
    if (!ok) {
        LOG(0, 0x123, L"[%s], %s; failed to insert player season score, dbRetValue:%d, " RATING_STATE_FMT,
            kTag, L"InsertPlayerRatingScoreJob::handleJob", dbRet, RATING_FIELDS(this));
        if (dbRet == 2) *failReason = 0x12;
        return false;
    }
    if (isBlock) {
        LOG(0, 0x12e, L"[%s], %s; failed to insert player season score, blocked player, " RATING_STATE_FMT,
            kTag, L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        *failReason = 0x11;
        return false;
    }
    if ((i16)PlayerTypeGroup(seasonContentsType) != playerType) {
        LOG(0, 0x136, L"[%s], %s; failed to insert player season score, invalid player type, " RATING_STATE_FMT,
            kTag, L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        *failReason = 6;
        return false;
    }

    PlayerManager* players = ThePlayerManager();
    Player* player = players ? players->FindPlayer((u8)playerType, playerId) : NULL;
    RankingScore oldScore = {};
    if (player) players->GetScore(player, seasonContentsType, &oldScore);

    bool rankable = seasons->IsSeasonRankableAtRequestTime(rankingSeasonNumber,
                                                           (i64)requestTime) != 0;
    if (!rankable) {
        LOG(1, 0x144, L"[%s], %s; is not rankable score, " RATING_STATE_FMT, kTag,
            L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
        RankingScore def = DefaultScore();
        if (oldScore != def) {
            if (!player || !boards->DeleteScore(player, seasonContentsType, oldScore)) {
                LOG(0, 0x14b, L"== CRASH == [%s], %s; failed to delete old score, " RATING_STATE_FMT, kTag,
                    L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
                blood::Assert_FailW(kSourceFile, 0x14b, L"== CRASH == [%s], %s; ...", kTag);
                *failReason = 2;
                if (player) player->Release();
                return false;
            }
            players->SetScore(player, seasonContentsType, def);
            players->UpdateInfo(player, seasonContentsType, lastModificationLogId, playerName,
                                (u16)job, guildId, guildName, NULL);
        }
    } else {
        if (!player) {
            PlayerCreateInfo info = {};
            info.playerId = playerId;
            info.playerName = playerName;
            info.worldId = (u16)worldId;
            info.job = (u16)job;
            info.guildId = guildId;
            info.guildName = guildName;
            info.lastModificationLogId = lastModificationLogId;
            info.logSummary = logSummary;
            info.lastModificationTime = (time_t)requestTime;
            player = players ? players->AddPlayer((u8)playerType, (u8)seasonContentsType, info) : NULL;
            if (!player) {
                LOG(0, 0x175, L"[%s], %s; failed to add player, " RATING_STATE_FMT, kTag,
                    L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
                *failReason = 2;
                return false;
            }
        }
        RankingScore score = {};
        score.v[0] = accumulatedPrimaryScore;
        score.v[1] = accumulatedSecondaryScore;
        score.v[2] = defaultPrimaryScore;
        u64 accOut[3] = { (u64)lastModificationLogId, 0, 0 };
        if (oldScore == DefaultScore()) {
            ok = boards->InsertScoreForRatingScoreType(player, (u8)seasonContentsType,
                     (u8)playerType, playerId, (u16)job, score, &ranking, &rankingPerJob, accOut);
        } else {
            RankingScore newKey = score;
            ok = boards->UpdateScoreForRatingScoreType(player, (u8)seasonContentsType,
                     oldScore, newKey, &ranking, &rankingPerJob, accOut);
            players->UpdateInfo(player, seasonContentsType, lastModificationLogId, playerName,
                                (u16)job, guildId, guildName, L"");
        }
        if (!ok) {
            if (oldScore == DefaultScore()) {
                LOG(0, 0x19f, L"[%s], %s; failed to insert ranking board, " RATING_STATE_FMT, kTag,
                    L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this));
            } else {
                LOG(0, 0x1a1, L"[%s], %s; failed to update ranking board, %s, "
                    L"oldScore:%016I64X %016I64X %016I64X", kTag,
                    L"InsertPlayerRatingScoreJob::handleJob", RATING_FIELDS(this),
                    (u64)oldScore.v[0], (u64)oldScore.v[1], (u64)oldScore.v[2]);
            }
            *failReason = 2;
            player->Release();
            return false;
        }
    }
    if (player) player->Release();
    *failReason = 0;
    return true;
}

void InsertPlayerRatingScoreJob::ReplySuccess(blood::Session* session)
{
    if (!session) {
        LOG(0, 0xc2, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"InsertPlayerRatingScoreJob::ReplySuccess", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0xc2, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hiqQqhQiQcii", 0x10,
        (u32)rankingSeasonNumber, (u64)requestId, (u64)playerType, (u64)playerId,
        (u16)worldId, (u64)insertReason, primaryScore, (int)isWin,
        (int)seasonContentsType, (int)ranking, (int)rankingPerJob);
    LOG(1, 0xd4, L"[%s], %s; insert player season score ok, %s, ranking:%d, rankingPerJob:%d",
        kTag, L"InsertPlayerRatingScoreJob::ReplySuccess", RATING_FIELDS(this),
        (int)ranking, (int)rankingPerJob);
}

void InsertPlayerRatingScoreJob::ReplyFailure(blood::Session* session, u16 failReason)
{
    if (!session) {
        LOG(0, 0xdc, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"InsertPlayerRatingScoreJob::ReplyFailure", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0xdc, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hiqQqhQcE", 0x11,
        (u32)rankingSeasonNumber, (u64)requestId, (u64)playerType, (u64)playerId,
        (u16)worldId, (u64)insertReason, (int)seasonContentsType, (int)failReason);
    LOG(1, 0xeb, L"[%s], %s; insert player season score fail, %s, failReason:%d",
        kTag, L"InsertPlayerRatingScoreJob::ReplyFailure", RATING_FIELDS(this),
        (int)failReason);
}

// ---------------------------------------------------------------------------------------------
// InsertRankingScoreJob
// ---------------------------------------------------------------------------------------------
InsertRankingScoreJob::InsertRankingScoreJob()
    : rankingSeasonNumber(0), requestId(0), requestTime((i64)time(NULL)),
      seasonContentsType(0), seasonContentsScheduleNumber(0), playerId(0), playerType(0),
      defaultPrimaryScore(0), primaryScore(0), secondaryScore(0), worldId(0), job(0),
      guildId(0), lastModificationLogId(0), accumulatedPrimaryScore(0),
      accumulatedSecondaryScore(0), isBlock(0), insertReason(0), ranking(0), rankingPerJob(0)
{
    memset(playerName, 0, sizeof(playerName));
    memset(guildName, 0, sizeof(guildName));
    memset(logSummary, 0, sizeof(logSummary));
}

bool InsertRankingScoreJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x1bd, L"== CRASH == [%s], %s; insert ranking score job initialize fail, "
            L"invalid param, packet:%p", kTag, L"InsertRankingScoreJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x1bd, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    short n = 0;
    u16 world = 0;
    u8 reason = 0;
    u8 contents = 0;
    u16 schedule = 0;
    u8 wireJob = 0;
    blood::Packet_Decompose(packet, "hiqqhQqqqchscqss", &n,
        &rankingSeasonNumber, &requestId, &playerId, &world, &reason,
        &defaultPrimaryScore, &primaryScore, &secondaryScore,
        &contents, &schedule, playerName, 0x21, &wireJob, &guildId,
        guildName, 0x21, logSummary, 0x191);
    if (n == 0) {
        LOG(0, 0x1d3, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
            L"InsertRankingScoreJob::Initialize", packet);
        return false;
    }
    worldId = static_cast<i16>(world);
    insertReason = static_cast<i8>(reason);
    seasonContentsType = contents;
    seasonContentsScheduleNumber = static_cast<i16>(schedule);
    job = static_cast<i16>(wireJob);
    playerType = 1;
    LOG(1, 0x1d7, L"[%s], %s; insert ranking score job initialize ok, " RANKING_STATE_FMT, kTag,
        L"InsertRankingScoreJob::Initialize", RANKING_FIELDS(this));
    return true;
}

bool InsertRankingScoreJob::verifyParameter(u16* failReason)
{
    if (rankingSeasonNumber == 0 || requestId == 0 || requestTime == 0 ||
        (u8)(seasonContentsType - 1) > 8 || seasonContentsScheduleNumber == 0 ||
        playerId == 0 || worldId == 0 || (u8)(job - 1) > 8) {
        LOG(0, 0x212, L"[%s], %s; failed to insert ranking score, invalid param, " RANKING_STATE_FMT,
            kTag, L"InsertRankingScoreJob::verifyParameter", RANKING_FIELDS(this));
        *failReason = 6;
        return false;
    }
    return true;
}

bool InsertRankingScoreJob::handleJob(u16* failReason)
{
    RankingBoardManager* boards = TheBoardManager();
    if (!boards) {
        LOG(0, 0x21f, L"== CRASH == [%s], %s; invalid ranking board manager, " RANKING_STATE_FMT, kTag,
            L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
        blood::Assert_FailW(kSourceFile, 0x21f, L"== CRASH == [%s], %s; ...", kTag);
        *failReason = 2;
        return false;
    }
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x226, L"== CRASH == [%s], %s; failed to get ranking season mgr, " RANKING_STATE_FMT, kTag,
            L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
        blood::Assert_FailW(kSourceFile, 0x226, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    if (seasons->IsSeasonExpiredForTime(rankingSeasonNumber) == 1) {
        LOG(0, 0x22b, L"[%s], %s; is expired ranking season, " RANKING_STATE_FMT, kTag,
            L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
        *failReason = 0x14;
        return false;
    }
    *failReason = 4;
    int dbRet = 0;
    bool ok = RankingDB_InsertRankingScore(&dbRet, this);
    if (!ok) {
        LOG(0, 0x235, L"[%s], %s; failed to insert ranking score, dbRetValue:%d, " RANKING_STATE_FMT,
            kTag, L"InsertRankingScoreJob::handleJob", dbRet, RANKING_FIELDS(this));
        if (dbRet == 2) *failReason = 0x12;
        return false;
    }
    if (isBlock) {
        LOG(0, 0x240, L"[%s], %s; failed to insert player season score, blocked player, " RANKING_STATE_FMT,
            kTag, L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
        *failReason = 0x11;
        return false;
    }
    *failReason = 0;

    PlayerManager* players = ThePlayerManager();
    Player* player = players ? players->FindPlayer(1, playerId) : NULL; // hard-coded type 1
    RankingScore oldScore = {};
    if (player) players->GetScore(player, seasonContentsType, &oldScore);

    bool rankable = seasons->IsSeasonRankableAtRequestTime(rankingSeasonNumber,
                                                           (i64)requestTime) != 0;
    if (!rankable) {
        LOG(1, 0x24e, L"[%s], %s; is not rankable score, " RANKING_STATE_FMT, kTag,
            L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
        RankingScore def = DefaultScore();
        if (oldScore != def) {
            if (!player || !boards->DeleteScore(player, seasonContentsType, oldScore)) {
                LOG(0, 0x255, L"== CRASH == [%s], %s; failed to delete old score, " RANKING_STATE_FMT, kTag,
                    L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
                blood::Assert_FailW(kSourceFile, 0x255, L"== CRASH == [%s], %s; ...", kTag);
                *failReason = 2;
                if (player) player->Release();
                return false;
            }
            players->SetScore(player, seasonContentsType, def);
            players->UpdateInfo(player, seasonContentsType, lastModificationLogId, playerName,
                                (u16)job, guildId, guildName, logSummary);
        }
    } else {
        if (!player) {
            PlayerCreateInfo info = {};
            info.playerId = playerId;
            info.playerName = playerName;
            info.worldId = (u16)worldId;
            info.job = (u16)job;
            info.guildId = guildId;
            info.guildName = guildName;
            info.lastModificationLogId = lastModificationLogId;
            info.logSummary = logSummary;
            info.lastModificationTime = (time_t)requestTime;
            player = players ? players->AddPlayer(1, (u8)seasonContentsType, info) : NULL;
            if (!player) {
                LOG(0, 0x281, L"[%s], %s; failed to add player, " RANKING_STATE_FMT, kTag,
                    L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
                *failReason = 2;
                return false;
            }
        }
        RankingScore score = {};
        score.v[0] = accumulatedPrimaryScore;
        score.v[1] = accumulatedSecondaryScore;
        score.v[2] = defaultPrimaryScore;
        u64 accOut[3] = { (u64)lastModificationLogId, 0, 0 };
        if (oldScore == DefaultScore()) {
            ok = boards->InsertScoreForRatingScoreType(player, (u8)seasonContentsType, 1,
                     playerId, (u16)job, score, &ranking, &rankingPerJob, accOut);
        } else {
            ok = boards->UpdateScoreForRatingScoreType(player, (u8)seasonContentsType,
                     oldScore, score, &ranking, &rankingPerJob, accOut);
            players->UpdateInfo(player, seasonContentsType, lastModificationLogId, playerName,
                                (u16)job, guildId, guildName, logSummary);
        }
        if (!ok) {
            if (oldScore == DefaultScore()) {
                LOG(0, 0x2ad, L"[%s], %s; failed to insert ranking board, " RANKING_STATE_FMT, kTag,
                    L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this));
            } else {
                LOG(0, 0x2af, L"[%s], %s; failed to update ranking board, %s, "
                    L"oldScore:%016I64X %016I64X %016I64X", kTag,
                    L"InsertRankingScoreJob::handleJob", RANKING_FIELDS(this),
                    (u64)oldScore.v[0], (u64)oldScore.v[1], (u64)oldScore.v[2]);
            }
            *failReason = 2;
            player->Release();
            return false;
        }
    }
    if (player) player->Release();
    *failReason = 0;
    return true;
}

void InsertRankingScoreJob::ReplySuccess(blood::Session* session)
{
    if (!session) {
        LOG(0, 0x1df, L"== CRASH == [%s], %s; insert ranking score job, reply success, "
            L"invalid session, session:%p", kTag, L"InsertRankingScoreJob::ReplySuccess", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x1df, L"== CRASH == [%s], %s; ...", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hiqqhQqcii", 0x13,
        (u32)rankingSeasonNumber, (u64)requestId, (u64)requestTime,
        (u16)seasonContentsType, (u64)job, (u64)playerId, (int)playerType,
        (int)ranking, (int)rankingPerJob);
    LOG(1, 0x1ef, L"[%s], %s; insert ranking score ok, " RANKING_STATE_FMT ", ranking:%d, rankingPerJob:%d",
        kTag, L"InsertRankingScoreJob::ReplySuccess", RANKING_FIELDS(this),
        (int)ranking, (int)rankingPerJob);
}

void InsertRankingScoreJob::ReplyFailure(blood::Session* session, u16 failReason)
{
    if (!session) {
        LOG(0, 0x1f7, L"== CRASH == [%s], %s; insert ranking score job reply failure, "
            L"invalid session, session:%p", kTag, L"InsertRankingScoreJob::ReplyFailure", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x1f7, L"== CRASH == [%s], %s; ...", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hiqqhQcE", 0x14,
        (u32)rankingSeasonNumber, (u64)requestId, (u64)requestTime,
        (u16)seasonContentsType, (u64)job, (int)playerType, (int)failReason);
    LOG(1, 0x205, L"[%s], %s; insert ranking score job fail, " RANKING_STATE_FMT ", failReason:%d",
        kTag, L"InsertRankingScoreJob::ReplyFailure", RANKING_FIELDS(this),
        (int)failReason);
}

// ---------------------------------------------------------------------------------------------
// Black-list jobs (management port, "hqqQ")
// ---------------------------------------------------------------------------------------------
bool DeleteBlackListJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x2c7, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"DeleteBlackListJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x2c7, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    short n = 0;
    n = blood::Packet_Decompose(packet, "hqqQ", &n, &tid, &playerId, &playerType);
    if (n)
        LOG(1, 0x2d7, L"[%s], %s; initialize ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d",
            kTag, L"DeleteBlackListJob::Initialize", (u64)tid, (u64)playerId, (int)playerType);
    else
        LOG(0, 0x2d3, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
            L"DeleteBlackListJob::Initialize", packet);
    return n != 0;
}

bool DeleteBlackListJob::verifyParameter(u16* failReason)
{
    // The original has no dedicated verifyParameter for this job: its vtable +0x8 slot
    // is the shared/default one, which accepts the request. handleJob's first stage
    // likewise performs no up-front validation (it just writes its default fail reason
    // and calls RankingDB). Our base slot returns false, so override it here with that
    // accept-all behaviour; only the player id that the first DB stage binds is checked.
    if (playerId == 0) {
        if (failReason) *failReason = JobFailInvalidParam;
        return false;
    }
    return true;
}

bool DeleteBlackListJob::handleJob(u16* failReason)
{
    int dbRet = 0;
    *failReason = 3;
    bool ok = RankingDB_DeleteBlackList(&dbRet, this);
    if (!ok) {
        if (dbRet == 2) *failReason = 7;
        LOG(0, 0x314, L"[%s], %s; failed to delete black list job, dbRetValue:%d, "
            L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
            L"DeleteBlackListJob::handleJob", dbRet, (u64)tid, (u64)playerId, (int)playerType);
        return false;
    }
    return true;
}

void DeleteBlackListJob::ReplySuccess(blood::Session* session)
{
    if (!session) {
        LOG(0, 0x2df, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"DeleteBlackListJob::ReplySuccess", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x2df, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hq", 5, (u64)tid);
    LOG(1, 0x2e5, L"[%s], %s; delete black list job ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d",
        kTag, L"DeleteBlackListJob::ReplySuccess", (u64)tid, (u64)playerId, (int)playerType);
}

void DeleteBlackListJob::ReplyFailure(blood::Session* session, u16 failReason)
{
    if (!session) {
        LOG(0, 0x2f3, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"DeleteBlackListJob::ReplyFailure", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x2f3, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hqE", 6, (u64)tid, (u16)failReason);
    LOG(1, 0x2f3, L"[%s], %s; delete black list job fail, tid:0x%I64X, playerId:0x%I64X, "
        L"playerType:%d, failReason:%d", kTag, L"DeleteBlackListJob::ReplyFailure",
        (u64)tid, (u64)playerId, (int)playerType, (int)failReason);
}

bool InsertBlackListJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x328, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"InsertBlackListJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x328, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    short n = 0;
    n = blood::Packet_Decompose(packet, "hqqQ", &n, &tid, &playerId, &playerType);
    if (n)
        LOG(1, 0x338, L"[%s], %s; initialize ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d",
            kTag, L"InsertBlackListJob::Initialize", (u64)tid, (u64)playerId, (int)playerType);
    else
        LOG(0, 0x334, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
            L"InsertBlackListJob::Initialize", packet);
    return n != 0;
}

bool InsertBlackListJob::verifyParameter(u16* failReason)
{
    // See DeleteBlackListJob::verifyParameter: the original uses the shared/default
    // vtable slot here, so keep the same minimal first-stage (SP #2 player id) check.
    if (playerId == 0) {
        if (failReason) *failReason = JobFailInvalidParam;
        return false;
    }
    return true;
}

bool InsertBlackListJob::handleJob(u16* failReason)
{
    int dbRet = 0;
    *failReason = 3;
    bool ok = RankingDB_InsertBlackList(&dbRet, this);
    if (!ok) {
        if (dbRet == 2) *failReason = 8;
        LOG(0, 0x375, L"[%s], %s; failed to insert black list job, dbRetValue:%d, "
            L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
            L"InsertBlackListJob::handleJob", dbRet, (u64)tid, (u64)playerId, (int)playerType);
        return false;
    }
    RankingBoardManager* boards = TheBoardManager();
    if (!boards) {
        LOG(0, 0x37b, L"[%s], %s; failed to insert black list job, invalid ranking board manager, "
            L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
            L"InsertBlackListJob::handleJob", (u64)tid, (u64)playerId, (int)playerType);
        *failReason = 2;
        return false;
    }
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x382, L"[%s], %s; failed to insert black list job, invalid ranking season manager, "
            L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
            L"InsertBlackListJob::handleJob", (u64)tid, (u64)playerId, (int)playerType);
        *failReason = 2;
        return false;
    }
    u8 count = 0;
    u16 seasonsInfo[64];
    memset(seasonsInfo, 0, sizeof(seasonsInfo));
    if (!seasons->GetActivatedSeasonContentsList(&count, seasonsInfo)) {
        LOG(0, 0x38d, L"[%s], %s; failed to insert black list job, failed to get activated season info, "
            L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
            L"InsertBlackListJob::handleJob", (u64)tid, (u64)playerId, (int)playerType);
        *failReason = 2;
        return false;
    }
    PlayerManager* players = ThePlayerManager();
    Player* player = (playerType == 1 && players) ? players->FindPlayer(1, playerId) : NULL;
    if (player) {
        RankingScore def = DefaultScore();
        for (u8 i = 0; i < count; ++i) {
            u16 type = seasonsInfo[i * 6];
            RankingScore score = {};
            players->GetScore(player, (u8)type, &score);
            if (score != def && !boards->DeleteScore(player, (u8)type, score)) {
                LOG(0, 0x3a2, L"[%s], %s; failed to delete player score, "
                    L"tid:0x%I64X, playerId:0x%I64X, playerType:%d", kTag,
                    L"InsertBlackListJob::handleJob", (u64)tid, (u64)playerId, (int)playerType);
                *failReason = 2;
                player->Release();
                return false;
            }
        }
        player->Release();
    }
    return true;
}

void InsertBlackListJob::ReplySuccess(blood::Session* session)
{
    if (!session) {
        LOG(0, 0x340, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"InsertBlackListJob::ReplySuccess", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x340, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hq", 8, (u64)tid);
    LOG(1, 0x346, L"[%s], %s; insert black list job ok, tid:0x%I64X, playerId:0x%I64X, playerType:%d",
        kTag, L"InsertBlackListJob::ReplySuccess", (u64)tid, (u64)playerId, (int)playerType);
}

void InsertBlackListJob::ReplyFailure(blood::Session* session, u16 failReason)
{
    if (!session) {
        LOG(0, 0x354, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"InsertBlackListJob::ReplyFailure", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x354, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hqE", 9, (u64)tid, (u16)failReason);
    LOG(1, 0x354, L"[%s], %s; insert black list job fail, tid:0x%I64X, playerId:0x%I64X, "
        L"playerType:%d, failReason:%d", kTag, L"InsertBlackListJob::ReplyFailure",
        (u64)tid, (u64)playerId, (int)playerType, (int)failReason);
}

// ---------------------------------------------------------------------------------------------
// DeletePlayerJob (no reply)
// ---------------------------------------------------------------------------------------------
bool DeletePlayerJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x3bd, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"DeletePlayerJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x3bd, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    short n = 0;
    n = blood::Packet_Decompose(packet, "hQq", &n, &playerType, &playerId);
    if (n)
        LOG(1, 0x3cc, L"[%s], %s; initialize ok, playerType:%d, playerId:0x%I64X", kTag,
            L"DeletePlayerJob::Initialize", (int)playerType, (u64)playerId);
    else
        LOG(0, 0x3c8, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
            L"DeletePlayerJob::Initialize", packet);
    return n != 0;
}

bool DeletePlayerJob::verifyParameter(u16* failReason)
{
    // No dedicated verifyParameter exists in the original (REPORT_jobs_db.md sec.3.2;
    // the vtable slot is the default one). Mirror handleJob's first-stage check:
    // it binds the player id to usp_InsertBlackList and cannot use a zero value.
    if (playerId == 0) {
        if (failReason) *failReason = JobFailInvalidParam;
        return false;
    }
    return true;
}

bool DeletePlayerJob::handleJob(u16* failReason)
{
    (void)failReason;
    // The frozen RankingDB.h takes the blacklist job as its argument.
    InsertBlackListJob bl;
    bl.playerId = playerId;
    bl.playerType = playerType;
    int dbRet = 0;
    bool ok = RankingDB_InsertBlackList(&dbRet, &bl);
    if (!ok) {
        LOG(0, 0x3dd, L"[%s], %s; delete player job, failed to insert black list, dbRetValue:%d, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob", dbRet,
            (int)playerType, (u64)playerId);
        return false;
    }
    RankingBoardManager* boards = TheBoardManager();
    if (!boards) {
        LOG(0, 0x3e3, L"[%s], %s; delete player job, invalid ranking board manager, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
            (int)playerType, (u64)playerId);
        return false;
    }
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x3e9, L"[%s], %s; delete player job, invalid ranking season manager, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
            (int)playerType, (u64)playerId);
        return false;
    }
    u8 count = 0;
    u16 seasonsInfo[64];
    memset(seasonsInfo, 0, sizeof(seasonsInfo));
    if (!seasons->GetActivatedSeasonContentsList(&count, seasonsInfo)) {
        LOG(0, 0x3f4, L"[%s], %s; delete player job, failed to get activated season info, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
            (int)playerType, (u64)playerId);
        return false;
    }
    PlayerManager* players = ThePlayerManager();
    Player* player = players ? players->FindPlayer(playerType, playerId) : NULL;
    if (!player) {
        LOG(0, 0x3fa, L"[%s], %s; delete player job, failed to get player, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
            (int)playerType, (u64)playerId);
        return false;
    }
    RankingScore def = DefaultScore();
    for (u8 i = 0; i < count; ++i) {
        u16 type = seasonsInfo[i * 6];
        RankingScore score = {};
        players->GetScore(player, (u8)type, &score);
        if (score == def) continue;
        if (!boards->DeleteScore(player, (u8)type, score)) {
            LOG(0, 0x406, L"[%s], %s; delete player job, failed to delete score, "
                L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
                (int)playerType, (u64)playerId);
            player->Release();
            return false;
        }
        LOG(1, 0x40a, L"[%s], %s; delete player job, delete score ok, seasonContentsType:%d, "
            L"playerType:%d, playerId:0x%I64X", kTag, L"DeletePlayerJob::handleJob",
            (int)type, (int)playerType, (u64)playerId);
    }
    player->Release();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Guild / ranking result list jobs
// ---------------------------------------------------------------------------------------------
LoadGuildRankingResultListJob::LoadGuildRankingResultListJob()
    : worldId((int)GetWorldId()), clusterId(0), startSearchKey(0) {}

bool LoadGuildRankingResultListJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x450, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"LoadGuildRankingResultListJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x450, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    short n = 0;
    n = blood::Packet_Decompose(packet, "hhq", &n, &clusterId, &startSearchKey);
    if (n) {
        worldId = (int)GetWorldId();
        LOG(1, 0x461, L"[%s], %s; initialize ok, clusterId:%d, startSearchKey:%d", kTag,
            L"LoadGuildRankingResultListJob::Initialize", (int)clusterId, (u64)startSearchKey);
        return true;
    }
    LOG(0, 0x45b, L"[%s], %s; failed to decompose packet, packet:%p", kTag,
        L"LoadGuildRankingResultListJob::Initialize", packet);
    return false;
}

bool LoadGuildRankingResultListJob::verifyParameter(u16* failReason)
{
    if (clusterId == 0) {
        LOG(0, 0x421, L"[%s], %s; already loaded, clusterId:%d, startSearchKey:0x%I64X",
            kTag, L"LoadGuildRankingResultListJob::verifyParameter", 0, (u64)startSearchKey);
        if (failReason) *failReason = JobFailAlreadyLoaded;
        return false;
    }
    return true;
}

bool LoadGuildRankingResultListJob::handleJob(u16* failReason)
{
    int dbRet = 0;
    *failReason = 4;
    bool ok = RankingDB_LoadGuildRankingResultList(&dbRet, this);
    if (!ok)
        LOG(0, 0x42d, L"[%s], %s; failed to retrieve ranking result list, dbRetValue:%d",
            kTag, L"LoadGuildRankingResultListJob::handleJob", dbRet);
    return ok;
}

namespace {
// season +0x110 (rankingMinimumPrimaryScore) must be >= the score stored in the row.
bool GuildResultValid(LoadGuildRankingResultListJob* job, const RankingResultRecord& r)
{
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x43d, L"== CRASH == [%s], %s; failed to get ranking season mgr for verify result info, "
            L"clusterId:%d, startSearchKey:0x%I64X", kTag,
            L"LoadGuildRankingResultListJob::verifyResultInfo", (int)job->clusterId,
            (u64)job->startSearchKey);
        blood::Assert_FailW(kSourceFile, 0x43d, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    const RankingSeasonInfo* season = seasons->FindSeason((int)(u32)r.v[3]);
    return season && (i64)season->rankingMinimumPrimaryScore >= (i64)r.v[6];
}
bool RetrieveResultValid(RetrieveRankingResultListJob* job, const RankingResultRecord& r)
{
    (void)job;
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons) {
        LOG(0, 0x49, L"== CRASH == [%s], %s; failed to get ranking season mgr for verify result info, "
            L"worldId:%d, playerId:%d", kTag,
            L"RetrieveRankingResultListJob::verifyResultInfo", (int)0, (int)0);
        blood::Assert_FailW(kSourceFile, 0x49, L"== CRASH == [%s], %s; ...", kTag);
        return false;
    }
    const RankingSeasonInfo* season = seasons->FindSeason((int)(u32)r.v[1]);
    return season && (i64)season->rankingMinimumPrimaryScore >= (i64)r.v[5];
}
} // namespace

bool LoadGuildRankingResultListJob::ComposeReply(blood::PacketComposer* composer)
{
    if (composer->Free() < 0xb) composer->NewBuffer();
    if (!composer->Compose(2, (i32)clusterId, (u64)startSearchKey)) return false;
    composer->BeginRepeat();
    for (size_t i = 0; i < results.size(); ++i) {
        const RankingResultRecord& r = results[i];
        if (!GuildResultValid(this, r)) continue;
        if (composer->Free() < 0x39) composer->NewBuffer();
        u16 v0 = (u16)(i16)r.v[0];
        i16 v4 = (i16)(u16)(r.v[2] >> 16);        // +0x12
        i16 v5 = (i16)(u16)(r.v[2] >> 32);        // +0x14
        i32 v6 = (i32)(u32)r.v[3];                // +0x18
        i16 v7 = (i16)(u16)(r.v[3] >> 32);        // +0x1c
        i32 v8 = (i32)(u32)r.v[4];                // +0x20
        if (!composer->Compose(10, (int)v0, (u64)r.v[1],
                (int)(i8)(u16)r.v[2], (int)v4, (int)v5, v6, (int)v7, v8,
                (u64)r.v[5], (u64)r.v[6])) return false;
        composer->util.NextElement();
    }
    composer->EndRepeat();
    return true;
}

void LoadGuildRankingResultListJob::ReplySuccess(blood::Session* session)
{
    if (!session) {
        LOG(0, 0x49c, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"LoadGuildRankingResultListJob::ReplySuccess", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x49c, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    // sub_0FF10: one fragmented reply, command 2 / "hihqChqchhihiqq;". On a compose
    // failure the original falls back to ReplyFailure(2) but still writes its
    // "reply success" record afterwards.
    blood::PacketComposer composer(2, "hihqChqchhihiqq;", 2);
    composer.NewBuffer();
    if (!ComposeReply(&composer)) {
        ReplyFailure(session, 2);
    } else {
        composer.Finalize();
        blood::Session::SendPacketPtr(session, &composer.packet);
    }
    LOG(1, 0x4ae, L"[%s], %s; reply success, clusterId:%d, startSearchKey:%d",
        kTag, L"LoadGuildRankingResultListJob::ReplySuccess", (int)clusterId, (u64)startSearchKey);
}

void LoadGuildRankingResultListJob::ReplyFailure(blood::Session* session, u16 failReason)
{
    if (!session) {
        LOG(0, 0x4b6, L"== CRASH == [%s], %s; invalid param, session:%p", kTag,
            L"LoadGuildRankingResultListJob::ReplyFailure", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x4b6, L"== CRASH == [%s], %s; invalid param, session:%p", kTag);
        return;
    }
    blood::Session::SendFmt(session, "hhqE", 0xe, (u16)clusterId, (u64)startSearchKey, (u16)failReason);
    LOG(1, 0x4c0, L"[%s], %s; replay fail, clusterId:%d, startSearchKey:%d, failReason:%d",
        kTag, L"LoadGuildRankingResultListJob::ReplyFailure", (int)clusterId,
        (u64)startSearchKey, (int)failReason);
}

RetrieveRankingResultListJob::~RetrieveRankingResultListJob() {}

bool RetrieveRankingResultListJob::Initialize(blood::Packet* packet)
{
    if (!packet) {
        LOG(0, 0x9e, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag,
            L"RetrieveRankingResultListJob::Initialize", (void*)NULL);
        blood::Assert_FailW(kSourceFile, 0x9e, L"== CRASH == [%s], %s; invalid param, packet:%p", kTag);
        return false;
    }
    short n = 0;
    n = blood::Packet_Decompose(packet, "hhq", &n, &worldId, &playerId);
    return n != 0;
}

bool RetrieveRankingResultListJob::verifyParameter(u16* failReason)
{
    if (worldId == 0 || playerId == 0) {
        LOG(0, 0x2d, L"[%s], %s; already loaded, worldId:%d, playerId:0x%I64X", kTag,
            L"RetrieveRankingResultListJob::verifyParameter", (int)worldId, (u64)playerId);
        if (failReason) *failReason = JobFailInvalidParam;
        return false;
    }
    return true;
}

bool RetrieveRankingResultListJob::handleJob(u16* failReason)
{
    int dbRet = 0;
    *failReason = 4;
    bool ok = RankingDB_RetrieveRankingResultList(&dbRet, this);
    if (!ok)
        LOG(0, 0x39, L"[%s], %s; failed to retrieve ranking result list, dbRetValue:%d",
            kTag, L"RetrieveRankingResultListJob::handleJob", dbRet);
    return ok;
}

bool RetrieveRankingResultListJob::ComposeReply(blood::PacketComposer* composer)
{
    if (composer->Free() < 2) composer->NewBuffer();
    composer->BeginRepeat();
    for (size_t i = 0; i < results.size(); ++i) {
        const RankingResultRecord& r = results[i];
        if (!RetrieveResultValid(this, r)) continue;
        if (composer->Free() < 0x21) composer->NewBuffer();
        u16 v3 = (u16)(i8)(u16)(r.v[1] >> 48);      // +0xe
        u8  v4 = (u8)(u16)r.v[2];                   // +0x10
        u16 v5 = (u16)(i16)(u16)(r.v[2] >> 16);     // +0x12
        i32 v6 = (i32)(u32)r.v[3];                  // +0x18
        if (!composer->Compose(8, (i32)(u32)r.v[1], (int)(i16)(u16)(r.v[1] >> 32),
                (int)v3, (int)v4, (int)v5, v6, (u64)r.v[4], (u64)r.v[5])) return false;
        composer->util.NextElement();
    }
    composer->EndRepeat();
    return true;
}

} // namespace ranking
