// Ranking - InfoGate packet handlers (original: InfoGatePacketHandler.cpp.c).
#define RANKING_INFOGATECHANNEL_IMPL_SKIP
#include "InfoGateChannel.cpp"

#include "JobContext.h"
#include "RankingList.h"
#include "RankingSeason.h"
#include "RankingBoardManager.h"
#include "PlayerManager.h"

SOURCE_FILE("InfoGatePacketHandler.cpp");

namespace ranking {

// Implemented by RankingDaemon.cpp (the store shared with RankingList.cpp).
// CONTRACT GAP: no header declares this accessor.
extern RankingListStore* TheRankingListStore();

namespace {

static const wchar_t* const kTag = L"infogate";
static const wchar_t* const kHello = L"HandleRankingInfoGate_HelloReq";
static const wchar_t* const kList = L"HandleRankingInfoGate_RetrieveRankingListReq";
static const wchar_t* const kBest = L"HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq";

bool IsAuthed(blood::Session* s) { return s->channel != NULL && !s->unbound; }

struct GuidParts { u32 data1, data2, data3, b[8]; };

GuidParts SplitGuid(const u8* tid) {
    GuidParts p = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
    if (!tid) return p;
    memcpy(&p.data1, tid, 4);
    memcpy(&p.data2, tid + 4, 2);
    memcpy(&p.data3, tid + 6, 2);
    for (int i = 0; i < 8; ++i) p.b[i] = tid[8 + i];
    return p;
}

} // namespace

bool HandleRankingInfoGate_HelloReq(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (IsAuthed(session)) {
        blood::Channel* bound = blood::Session::GetBoundChannel(session);
        LOG(0, 43, L"[%s], %s; already authed session, session:0x%.16I64X",
            kTag, kHello, (u64)session->id);
        if (bound) bound->Release();
        return false;
    }
    u16 cmd = 0, version = 0, wid = 0, port = 0;
    if (blood::Packet_Decompose(packet, "hhhh", &cmd, &version, &wid, &port) == 0) {
        LOG(0, 49, L"[%s], %s; failed to decompose packet", kTag, kHello);
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    if (version != 4) {
        LOG(0, 58, L"[%s], %s; invalid packet version, infogate-id:%d, ranking-infogate-packet-version:%d, client version:%d",
            kTag, kHello, static_cast<int>(wid), 4, static_cast<int>(version));
        blood::Session::SendFmt(session, "hh", 3, 7);
        return false;
    }
    if (!IsServiceAvailable()) {
        LOG(0, 65, L"[%s], %s; service not available, infogate-packet-version:%d, infogate-id:%d, internal-port:%d",
            kTag, kHello, 4, static_cast<int>(wid), static_cast<int>(port));
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    LOG(1, 70, L"[%s], %s; decomposed packet, infogate-packet-version:%d, infogate-id:%d, internal-port:%d",
        kTag, kHello, 4, static_cast<int>(wid), static_cast<int>(port));

    InfoGateChannel* gate = TheInfoGateChannelMgr()->FindInfoGate(wid);
    if (!gate) {
        LOG(0, 75, L"[%s], %s; register infogate fail, not capable infogate, infogate-id:%d",
            kTag, kHello, static_cast<int>(wid));
        blood::Session::SendFmt(session, "hh", 3, 2);
        return false;
    }
    wchar_t peerText[16], requiredText[16];
    wcsncpy_s(peerText, 16, blood::IpToWideString(session->peerAddress.s_addr), 15);
    wcsncpy_s(requiredText, 16, blood::IpToWideString(gate->ip), 15);
    if (gate->ip != session->peerAddress.s_addr) {
        LOG(0, 85, L"[%s], %s; register infogate fail, ip validation fail, infogate-id:%d, ip:%s, required-ip:%s ",
            kTag, kHello, static_cast<int>(wid), peerText, requiredText);
        blood::Session::SendFmt(session, "hh", 3, 9);
        gate->Release();
        return false;
    }
    if (gate->port != port) {
        LOG(0, 94, L"[%s], %s; register infogate fail, port validation fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ",
            kTag, kHello, static_cast<int>(wid), peerText, static_cast<int>(port),
            static_cast<int>(gate->port));
        blood::Session::SendFmt(session, "hh", 3, 10);
        gate->Release();
        return false;
    }
    blood::Session* old = gate->GetSession();       // vtable +0x30, AddRef
    if (old) {
        LOG(0, 103, L"[%s], %s; register infogate fail, session already exists, old-session:0x%016I64X",
            kTag, kHello, (u64)old->id);
        InfoGateChannel* replacement = new InfoGateChannel(gate->wid, gate->ip, gate->port);
        if (!TheInfoGateChannelMgr()->replaceInfoGate(replacement)) {
            CRASH(108, L"== CRASH == [%s], %s; replace infogate channel fail, infogateId:%d",
                  kTag, kHello, static_cast<int>(gate->wid));
            replacement->Release();
            old->Release();
            gate->Release();
            return false;
        }
        gate->CloseSession();
        LOG(1, 112, L"[%s], %s; close old session, old-session:0x%016I64X",
            kTag, kHello, (u64)old->id);
        blood::Session::SendFmt(session, "hh", 3, 11);
        replacement->Release();
        old->Release();
        gate->Release();
        return false;
    }

    blood::Packet seasonList;
    blood::Packet_Init(&seasonList);
    RankingSeasonManager* seasons = TheSeasonManager();
    if (!seasons || !seasons->FetchCurrentSeasonContentsList(&seasonList)) {
        LOG(0, 126, L"[%s], %s; register infogate fail, fetch current season contents list fail, infogate-id:%d, ip:%s, port:%d, required-port:%d ",
            kTag, kHello, static_cast<int>(wid), peerText, static_cast<int>(port),
            static_cast<int>(gate->port));
        blood::Session::SendFmt(session, "hh", 3, 3);
        blood::Packet_Release(&seasonList);
        gate->Release();
        return false;
    }
    gate->Bind(session);                              // vtable +0x20
    // The original copies the precomposed holder into the session's send pool under its lock.
    // Session::SendPacketPtr does the same queueing with its own reference handling.
    blood::Session::SendPacketPtr(session, &seasonList);
    LOG(3, 134, L"[%s], %s; hello success, infogateId:%d, ip:%s",
        kTag, kHello, static_cast<int>(gate->wid), requiredText);
    blood::Packet_Release(&seasonList);
    gate->Release();
    return true;
}

bool HandleRankingInfoGate_RetrieveRankingListReq(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LOG(0, 144, L"[%s], %s; 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X",
            kTag, kList, (u64)session->id, (u64)0, (u64)session->id);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    u16 cmd = 0;
    u8 season = 0, job = 0;
    if (blood::Packet_Decompose(packet, "hcc", &cmd, &season, &job) == 0) {
        LOG(0, 158, L"[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, seasonContentsType:%d",
            kTag, kList, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(cmd), static_cast<int>(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(season));
        if (ch) ch->Release();
        return false;                                   // no reply
    }
    RankingListStore* store = TheRankingListStore();
    if (!store) {
        LOG(0, 167, L"[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, seasonContentsType:%d",
            kTag, kList, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(cmd), static_cast<int>(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(season));
        ch->SendFmt("hccE", 7, static_cast<int>(season), static_cast<int>(job), 2);
        if (ch) ch->Release();
        return false;
    }
    // showfn 1EC30: the store key is the u16 (job << 8) | seasonContentsType.
    blood::PacketHolder* holder = store->FindRankingListByKey(season, job);
    if (!holder) {
        LOG(0, 176, L"[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, seasonContentsType:%d",
            kTag, kList, (u64)session->id, (u64)(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(cmd), static_cast<int>(ch ? ch->GetChannelValue() : 0),
            static_cast<int>(season));
        ch->SendFmt("hccE", 7, static_cast<int>(season), static_cast<int>(job), 2);
        if (ch) ch->Release();
        return false;
    }
    blood::Session::SendPacketPtr(session, &holder->packet);   // precomposed "hiccqCicshqsqqq;"
    holder->Release();
    if (ch) ch->Release();
    return true;
}

bool HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq(blood::Session* session,
                                                           blood::Packet* packet) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        LOG(0, 192, L"[%s], %s; 0x%.16I64X, %I64d, not authed session, session:0x%.16I64X",
            kTag, kBest, (u64)session->id, (u64)0, (u64)session->id);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    const u64 widValue = ch ? ch->GetChannelValue() : 0;
    u16 cmd = 0;
    u8 tid[16];
    u8 season = 0, job = 0;
    u32 rankingPerJob = 0;
    u64 guildMemberPcId = 0;
    wchar_t rankerName[33];
    wchar_t bestRecord[407];
    memset(tid, 0, sizeof(tid));
    memset(rankerName, 0, sizeof(rankerName));
    memset(bestRecord, 0, sizeof(bestRecord));
    if (blood::Packet_Decompose(packet, "hocciq", &cmd, tid, &season, &job,
                                &rankingPerJob, &guildMemberPcId) == 0) {
        const GuidParts g = SplitGuid(tid);
        LOG(0, 208, L"[%s], %s; 0x%.16I64X, %I64d, decompose packet fail, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
            kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
            static_cast<int>(widValue), g.data1, g.data2, g.data3,
            (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
            (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
            static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
        if (ch) ch->Release();
        return false;                                   // no reply
    }
    const GuidParts g = SplitGuid(tid);
    bool badTid = true;
    for (int i = 0; i < 16; ++i) if (tid[i] != 0) { badTid = false; break; }
    const bool badJob = static_cast<i8>(job) <= 0;
    const bool badCount = static_cast<i32>(rankingPerJob) <= 0 && guildMemberPcId == 0;
    if (badTid || badJob || badCount) {
        LOG(0, 215, L"[%s], %s; 0x%.16I64X, %I64d, invalid param, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
            kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
            static_cast<int>(widValue), g.data1, g.data2, g.data3,
            (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
            (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
            static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
        ch->SendFmt("hoE", 10, tid, 15);
        if (ch) ch->Release();
        return false;
    }
    if (season != 6) {                                  // time attack only
        LOG(0, 223, L"[%s], %s; 0x%.16I64X, %I64d, invalid season contents type time attack, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
            kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
            static_cast<int>(widValue), g.data1, g.data2, g.data3,
            (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
            (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
            static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
        ch->SendFmt("hoE", 10, tid, 15);
        if (ch) ch->Release();
        return false;
    }
    if (job > 0) {
        RankingBoardManager* boards = TheBoardManager();
        if (!boards) {
            LOG(0, 234, L"[%s], %s; 0x%.16I64X, %I64d, service not available, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
                kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
                static_cast<int>(widValue), g.data1, g.data2, g.data3,
                (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
                (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
                static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
            ch->SendFmt("hoE", 10, tid, 14);
            if (ch) ch->Release();
            return false;
        }
        RankingInfo info;
        memset(&info, 0, sizeof(info));
        info.seasonContentsType = season;
        info.job = job;
        info.rankingPerJob = rankingPerJob;
        info.playerId = guildMemberPcId;
        if (!boards->GetRankingLogSummary(&info)) {
            LOG(0, 242, L"[%s], %s; 0x%.16I64X, %I64d, failed to get log summary, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
                kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
                static_cast<int>(widValue), g.data1, g.data2, g.data3,
                (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
                (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
                static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
            ch->SendFmt("hoE", 10, tid, 16);
            if (ch) ch->Release();
            return false;
        }
        // The log summary of the top ranker is the one we echo to the InfoGate.
        wcsncpy_s(rankerName, 33, info.topRankerName, 32);
    }
    PlayerManager* players = ThePlayerManager();
    Player* member = players ? players->FindPlayer(1, guildMemberPcId) : NULL;
    if (!member) {
        LOG(0, 253, L"[%s], %s; 0x%.16I64X, %I64d, failed to get guild member, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
            kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
            static_cast<int>(widValue), g.data1, g.data2, g.data3,
            (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
            (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
            static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
        ch->SendFmt("hoE", 10, tid, 17);
        if (ch) ch->Release();
        return false;
    }
    wcsncpy_s(rankerName, 33, member->playerName, 32);
    if (players) players->GetBestRecord(member, season, bestRecord, 407);
    member->Release();

    blood::Session::SendFmt(session, "hocciqss", 9, tid, static_cast<int>(season),
                            static_cast<int>(job), (u64)rankingPerJob,
                            (u64)guildMemberPcId, rankerName, bestRecord);
    LOG(1, 274, L"[%s], %s; 0x%.16I64X, %I64d, send ok, cmd:%d, wid:%d, tid:%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, seasonContentsType:%d, job:%d, rankingPerJob:%d, guildMemberPcId:0x%I64X, rankerName:%s bestRecord:%s",
        kTag, kBest, (u64)session->id, (u64)widValue, static_cast<int>(cmd),
        static_cast<int>(widValue), g.data1, g.data2, g.data3,
        (int)g.b[0], (int)g.b[1], (int)g.b[2], (int)g.b[3], (int)g.b[4], (int)g.b[5],
        (int)g.b[6], (int)g.b[7], static_cast<int>(season), static_cast<int>(job),
        static_cast<int>(rankingPerJob), (u64)guildMemberPcId, rankerName, bestRecord);
    if (ch) ch->Release();
    return true;
}

} // namespace ranking
