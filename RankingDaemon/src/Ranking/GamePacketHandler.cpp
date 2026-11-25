// Ranking - game/world packet handlers (original: GamePacketHandler.cpp.c).
// The channel declarations come from GameChannel.cpp (implementation suppressed).
#define RANKING_GAMECHANNEL_IMPL_SKIP
#include "GameChannel.cpp"

#include "JobContext.h"
#include "RankingSeason.h"
#include "PlayerManager.h"
#include "RankingBoardManager.h"

SOURCE_FILE("GamePacketHandler.cpp");

namespace ranking {
namespace {

static const wchar_t* const kTag = L"game";
static const wchar_t* const kFuncHello = L"HandleRankingGame_HelloReq";
static const wchar_t* const kFuncPing = L"HandleRankingGame_PingReq";
static const wchar_t* const kFuncRetrievePlayer = L"RetrievePlayerRankingInfo";
static const wchar_t* const kFuncRetrievePc = L"RetrievePcRankingResultList";
static const wchar_t* const kFuncGuild = L"LoadGuildRankingResultList";
static const wchar_t* const kFuncRating = L"InsertPlayerRatingScore";
static const wchar_t* const kFuncScore = L"InsertRankingScore";
static const wchar_t* const kFuncDelete = L"DeletePlayer";

// The not-authed log is identical in every authed handler; keep the original line numbers.
void LogNotAuthed(int line, const wchar_t* func, blood::Session* s) {
    LOG(0, line, L"[game], 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X",
        kTag, func, (u64)s->id, (u64)0, (u64)s->id);
}

bool IsAuthed(blood::Session* s) { return s->channel != NULL && !s->unbound; }

} // namespace

// DAT_A0C00 in the original: number of insert-score jobs currently executing.
extern volatile long g_activeInsertJobs;
volatile long g_activeInsertJobs = 0;

bool HandleRankingGame_HelloReq(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (IsAuthed(session)) {
        blood::Channel* bound = blood::Session::GetBoundChannel(session);
        LOG(0, 43, L"[%s], %s; already authed session, session:0x%.16I64X",
            kTag, kFuncHello, (u64)session->id);
        if (bound) bound->Release();
        return false;
    }

    u16 cmd = 0, version = 0, clusterId = 0;
    if (blood::Packet_Decompose(packet, "hhh", &cmd, &version, &clusterId) == 0) {
        LOG(0, 49, L"[%s], %s; failed to decompose packet", kTag, kFuncHello);
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    if (version != 6) {
        // The middle value is the REQUIRED version, the last one the client's value.
        LOG(0, 58, L"[%s], %s; invalid packet version, cluster-id:%d, ranking-game-packet-version:%d, client version:%d",
            kTag, kFuncHello, static_cast<int>(clusterId), 6, static_cast<int>(version));
        blood::Session::SendFmt(session, "hh", 3, 7);
        return false;
    }
    if (!IsServiceAvailable()) {
        LOG(0, 65, L"[%s], %s; service not available, ranking-game-packet-version:%d, cluster-id:%d",
            kTag, kFuncHello, 6, static_cast<int>(clusterId));
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    LOG(1, 70, L"[%s], %s; decomposed packet, ranking-game-packet-version:%d, cluster-id:%d",
        kTag, kFuncHello, 6, static_cast<int>(clusterId));

    const u16 serviceType = static_cast<u16>(1 + (clusterId >= 10000));
    GameChannel* game = TheGameChannelMgr()->FindGame(serviceType, clusterId);
    if (!game) {
        LOG(0, 76, L"[%s], %s; register game fail, not capable world, cluster-id:%d",
            kTag, kFuncHello, static_cast<int>(clusterId));
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    if (game->ip != session->peerAddress.s_addr) {
        wchar_t remote[16], required[16];
        wcsncpy_s(remote, 16, blood::IpToWideString(session->peerAddress.s_addr), 15);
        wcsncpy_s(required, 16, blood::IpToWideString(game->ip), 15);
        LOG(0, 86, L"[%s], %s; register game fail, ip validation fail, cluster-id:%d, ip:%s, required-ip:%s ",
            kTag, kFuncHello, static_cast<int>(clusterId), remote, required);
        blood::Session::SendFmt(session, "hh", 3, 9);
        game->Release();
        return false;
    }
    blood::Session* old = game->GetSession();     // vtable +0x30, AddRef
    if (old) {
        LOG(0, 95, L"[%s], %s; register game fail, session already exists, old-session:0x%016I64X",
            kTag, kFuncHello, (u64)old->id);
        // A fresh entry clears the old entry's session slot before the old session is closed.
        GameChannel* replacement = new GameChannel(game->serviceType, game->id, game->ip, game->port);
        if (!TheGameChannelMgr()->replaceGame(replacement)) {
            CRASH(100, L"== CRASH == [%s], %s; replace world channel fail, worldId:%d",
                  kTag, kFuncHello, static_cast<int>(game->id));
            replacement->Release();
            old->Release();
            game->Release();
            return false;
        }
        game->CloseSession();                     // Channel::close(old, s, 0)
        LOG(1, 104, L"[%s], %s; close old session, old-session:0x%016I64X",
            kTag, kFuncHello, (u64)old->id);
        blood::Session::SendFmt(session, "hh", 3, 11);
        replacement->Release();
        old->Release();
        game->Release();
        return false;
    }
    game->Bind(session);                          // vtable +0x20: sets session->channel

    blood::Packet snapshot;
    blood::Packet_Init(&snapshot);
    RankingSeasonManager* seasons = TheSeasonManager();
    if (seasons && seasons->ComposeSeasonsForHello(&snapshot)) {
        blood::Session::SendPacketPtr(session, &snapshot);
    } else {
        blood::Session::SendFmt(session, "hh", 3, 5);
    }
    blood::Packet_Release(&snapshot);

    wchar_t ipText[16];
    wcsncpy_s(ipText, 16, blood::IpToWideString(game->ip), 15);
    LOG(3, 128, L"[%s], %s; hello success, cluster-Id:%d, ip:%s",
        kTag, kFuncHello, static_cast<int>(game->id), ipText);
    game->Release();
    return true;
}

bool HandleRankingGame_PingReq(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    u16 cmd = 0, clusterId = 0;
    u64 count = 0;
    if (blood::Packet_Decompose(packet, "hqh", &cmd, &count, &clusterId) == 0) {
        LOG(0, 144, L"[%s], %s; ping failed; decompose failed", kTag, kFuncPing);
        return true;
    }
    blood::Session::SendFmt(session, "hqh", 5, (u64)count, static_cast<int>(clusterId));
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    if (ch) {
        // The original refreshes the channel's +0x38 idle tick on every ping.
        session->lastActivity = blood::DaemonMillis();
        ch->Release();
    }
    LOG(1, 157, L"[%s], %s; ping received, cluster-id:%d, count:%I64d",
        kTag, kFuncPing, static_cast<int>(clusterId), (u64)count);
    return true;
}

bool RetrievePlayerRankingInfo(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(165, kFuncRetrievePlayer, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    u16 cmd = 0, season = 0, failReason = 2;
    u8 playerType = 0;
    u64 tid = 0, playerId = 0;
    Player* player = NULL;
    RankingInfo info;
    memset(&info, 0, sizeof(info));
    if (blood::Packet_Decompose(packet, "hqQqc", &cmd, &tid, &playerType, &playerId, &season) == 0) {
        LOG(0, 185, L"[game], 0x%.16I64X, %I64d, failed to decompose packet",
            kTag, kFuncRetrievePlayer, (u64)session->id, (u64)0);
        goto fail;
    }
    if (tid == 0 || playerId == 0 || static_cast<u8>(season - 1) > 8) {
        LOG(0, 193, L"[game], 0x%.16I64X, %I64d, invalid param, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d",
            kTag, kFuncRetrievePlayer, (u64)session->id, (u64)0, static_cast<int>(cmd),
            (u64)tid, static_cast<int>(playerType), (u64)playerId, static_cast<int>(season));
        failReason = 6;
        goto fail;
    }
    info.seasonContentsType = static_cast<u8>(season);
    info.playerType = playerType;
    info.playerId = playerId;

    PlayerManager* players = ThePlayerManager();
    player = players ? players->FindPlayer(playerType, playerId) : NULL;
    if (!player) {
        if (tid) SendRetrievePlayerRankingInfoOk(static_cast<GameChannel*>(ch), tid, &info);
        goto done;
    }
    info.job = static_cast<u8>(player->job);
    if (playerType == 1 || playerType == 2) {
        info.isBlock = (players && players->IsBlocked(player)) ? 1 : 0;
    }
    {
        RankingScore score;
        if (!players || !players->GetScore(player, static_cast<u8>(season), &score)) {
            if (tid) SendRetrievePlayerRankingInfoOk(static_cast<GameChannel*>(ch), tid, &info);
            goto done;
        }
        info.key = score;
        info.lastAccumulationRequestTime = score.v[2];
        info.rankingPerJob = static_cast<u32>(players->GetRanking(player, static_cast<u8>(season)));
        // The original compares the score with three global qwords at 0xA1008..0xA1018 (all zero).
        if (score.v[0] == 0 && score.v[1] == 0 && score.v[2] == 0) {
            LOG(0, 216, L"[game], 0x%.16I64X, %I64d, has no score, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d",
                kTag, kFuncRetrievePlayer, (u64)session->id, (u64)0, static_cast<int>(cmd),
                (u64)tid, static_cast<int>(playerType), (u64)playerId, static_cast<int>(season));
            if (tid) SendRetrievePlayerRankingInfoOk(static_cast<GameChannel*>(ch), tid, &info);
            goto done;
        }
    }
    {
        RankingBoardManager* boards = TheBoardManager();
        if (!boards || !boards->GetRankingWithTopRanker(&info)) {
            LOG(0, 223, L"[game], 0x%.16I64X, %I64d, failed to get ranking with top ranker, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d",
                kTag, kFuncRetrievePlayer, (u64)session->id, (u64)0, static_cast<int>(cmd),
                (u64)tid, static_cast<int>(playerType), (u64)playerId, static_cast<int>(season));
            failReason = 2;
            goto fail;
        }
    }
    if (tid && !SendRetrievePlayerRankingInfoOk(static_cast<GameChannel*>(ch), tid, &info)) {
        LOG(0, 231, L"[game], 0x%.16I64X, %I64d, failed to compose response packet, cmd:%d, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d",
            kTag, kFuncRetrievePlayer, (u64)session->id, (u64)0, static_cast<int>(cmd),
            (u64)tid, static_cast<int>(playerType), (u64)playerId, static_cast<int>(season));
        failReason = 2;
        goto fail;
    }
done:
    if (player) player->Release();
    if (ch) ch->Release();
    return true;
fail:
    SendRetrievePlayerRankingInfoFail(static_cast<GameChannel*>(ch), tid, playerType, playerId,
                                      static_cast<u8>(season), failReason);
    if (player) player->Release();
    if (ch) ch->Release();
    return true;
}

bool RetrievePcRankingResultList(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(259, kFuncRetrievePc, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    u16 cmd = 0, wid = 0, failReason = 2;
    u64 pcdbid = 0;
    // The composer's first two format chars (h,i) are written by the fragment header.
    blood::PacketComposer composer(10, "hihqCihhchiqq;", 2);
    if (blood::Packet_Decompose(packet, "hhq", &cmd, &wid, &pcdbid) == 0) {
        LOG(0, 275, L"[game], 0x%.16I64X, %I64d, failed to decompose packet",
            kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0));
        goto ack;
    }
    if (wid == 0 || pcdbid == 0) {
        LOG(0, 275, L"[game], 0x%.16I64X, %I64d, invalid param, cmd:%d, wid:%d, pcdbid:0x%I64X",
            kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(cmd), static_cast<int>(wid), (u64)pcdbid);
        failReason = 6;
        goto ack;
    }
    {
        RetrieveRankingResultListJob job;
        u16 reason = 1;
        if (!job.Initialize(packet) || !job.verifyParameter(&reason) || !job.handleJob(&reason)) {
            failReason = reason;
            goto ack;
        }
        if (!composer.NewBuffer() ||
            !composer.Compose(2, static_cast<i32>(wid), (u64)pcdbid)) {
            LOG(0, 292, L"[game], 0x%.16I64X, %I64d, failed to compose packet",
                kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0));
            goto ack;
        }
        if (!job.ComposeReply(&composer)) {
            LOG(0, 292, L"[game], 0x%.16I64X, %I64d, failed to compose packet",
                kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0));
            goto ack;
        }
        composer.Finalize();
        if (composer.packet.first == NULL) {
            LOG(0, 298, L"[game], 0x%.16I64X, %I64d, failed to compose response packet",
                kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0));
            goto ack;
        }
        blood::Session::SendPacketPtr(session, &composer.packet);
    }
    if (ch) ch->Release();
    return true;
ack:
    blood::Session::SendFmt(session, "hhqE", 11, static_cast<int>(wid), (u64)pcdbid,
                            static_cast<int>(failReason));
    LOG(0, 316, L"[game], 0x%.16I64X, %I64d, sent retrieve pc ranking result list failure ack, cmd:%d, wid:%d, pcdbid:0x%I64X, failReason:%d",
        kTag, kFuncRetrievePc, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0),
        11, static_cast<int>(wid), (u64)pcdbid, static_cast<int>(failReason));
    if (ch) ch->Release();
    return true;
}

bool LoadGuildRankingResultList(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(326, kFuncGuild, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    LoadGuildRankingResultListJob job;
    u16 reason = 1;
    if (!job.Initialize(packet)) {
        if (ch) ch->Release();
        return false;
    }
    if (job.verifyParameter(&reason) && job.handleJob(&reason)) {
        job.ReplySuccess(session);
    } else {
        job.ReplyFailure(session, reason);
    }
    if (ch) ch->Release();
    return true;
}

bool InsertPlayerRatingScore(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(351, kFuncRating, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    InsertPlayerRatingScoreJob job;
    if (!job.Initialize(packet)) {
        if (ch) ch->Release();
        return false;
    }
    InterlockedIncrement(&g_activeInsertJobs);
    u16 reason = 1;
    if (job.verifyParameter(&reason) && job.handleJob(&reason)) {
        job.ReplySuccess(session);
    } else {
        job.ReplyFailure(session, reason);
    }
    InterlockedDecrement(&g_activeInsertJobs);
    if (ch) ch->Release();
    return true;
}

bool InsertRankingScore(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(376, kFuncScore, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    InsertRankingScoreJob job;
    if (!job.Initialize(packet)) {
        if (ch) ch->Release();
        return false;
    }
    InterlockedIncrement(&g_activeInsertJobs);
    u16 reason = 1;
    if (job.verifyParameter(&reason) && job.handleJob(&reason)) {
        job.ReplySuccess(session);
    } else {
        job.ReplyFailure(session, reason);
    }
    InterlockedDecrement(&g_activeInsertJobs);
    if (ch) ch->Release();
    return true;
}

bool DeletePlayer(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LogNotAuthed(401, kFuncDelete, session);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    DeletePlayerJob job;
    if (!job.Initialize(packet)) {
        if (ch) ch->Release();
        return false;
    }
    u16 reason = 1;
    if (job.verifyParameter(&reason)) {
        job.handleJob(&reason);
    }
    if (ch) ch->Release();
    return true;
}

} // namespace ranking
