// Ranking - management packet handlers (original: ManagePacketHandler.cpp.c).
#define RANKING_MANAGECHANNEL_IMPL_SKIP
#include "ManageChannel.cpp"

#include "JobContext.h"

SOURCE_FILE("ManagePacketHandler.cpp");

namespace ranking {
namespace {

static const wchar_t* const kTag = L"manage";
static const wchar_t* const kHello = L"HandleManage_HelloReq";
static const wchar_t* const kDelete = L"HandleManage_DeleteBlackList";
static const wchar_t* const kInsert = L"HandleManage_InsertBlackList";

bool IsAuthed(blood::Session* s) { return s->channel != NULL && !s->unbound; }

// sub_28600 / sub_287C0 have the same shape.
template <class Job>
bool HandleBlackList(blood::Session* session, blood::Packet* packet, const wchar_t* func,
                     const wchar_t* failText, int logLine) {
    if (!session || !packet) return false;
    if (!IsAuthed(session)) {
        // UNVERIFIED: the original's source line for this record was not recovered.
        LOG(0, 26, L"[%s], not authed session, session:0x%.16I64X", kTag, func,
            (u64)session->id);
        return false;
    }
    Job job;
    u16 reason = 1;
    if (job.Initialize(packet)) {
        if (!job.verifyParameter(&reason) || !job.handleJob(&reason)) {
            job.ReplyFailure(session, reason);
            LOG(1, logLine, L"[manage], %s, tid:0x%I64X, playerId:0x%I64X, playerType:%d, failReason:%d",
                kTag, func, failText, (u64)job.tid, (u64)job.playerId,
                static_cast<int>(job.playerType), static_cast<int>(reason));
        } else {
            job.ReplySuccess(session);
        }
    }
    return true;
}

} // namespace

bool HandleManage_HelloReq(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) return false;
    u16 cmd = 0, mgtWid = 0, version = 0;
    if (blood::Packet_Decompose(packet, "hhh", &cmd, &mgtWid, &version) == 0) {
        LOG(0, 30, L"[manage], handle hello fail; decompose fail, session-id:0x%I64X, mgt-wid:%d, packet-version:%d",
            kTag, kHello, (u64)session->id, static_cast<int>(mgtWid), static_cast<int>(version));
        blood::Session::SendFmt(session, "hh", 3, 1);
        return false;
    }
    if (version == 1) {
        ManagerChannel* ch = new ManagerChannel(mgtWid);
        ch->Bind(session);                              // vtable +0x20
        blood::Session::SendFmt(session, "h", 2);
        LOG(3, 46, L"[manage], handle hello ok, session-id:0x%I64X, mgt-wid:%d, packet-version:%d",
            kTag, kHello, (u64)session->id, static_cast<int>(mgtWid), static_cast<int>(version));
        ch->Release();
        return true;
    }
    LOG(0, 36, L"[manage], handle hello fail; packet version mismatch, require-packet-version:%d, session-id:0x%I64X, mgt-wid:%d, packet-version:%d",
        kTag, kHello, 1, (u64)session->id, static_cast<int>(mgtWid), static_cast<int>(version));
    blood::Session::SendFmt(session, "hh", 3, 6);
    return false;
}

bool HandleManage_DeleteBlackList(blood::Session* session, blood::Packet* packet) {
    // UNVERIFIED: source line of the job-failure log was not recovered.
    return HandleBlackList<DeleteBlackListJob>(session, packet, kDelete,
                                               L"delete black list job fail", 55);
}

bool HandleManage_InsertBlackList(blood::Session* session, blood::Packet* packet) {
    // UNVERIFIED: source line of the job-failure log was not recovered.
    return HandleBlackList<InsertBlackListJob>(session, packet, kInsert,
                                               L"insert black list job fail", 80);
}

} // namespace ranking
