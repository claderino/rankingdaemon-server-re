// Ranking - management channel (original: ManageChannel.cpp).
// Declarations are shared with ManagePacketHandler.cpp via RANKING_MANAGECHANNEL_IMPL_SKIP.

#ifndef RANKING_MANAGECHANNEL_DECL
#define RANKING_MANAGECHANNEL_DECL

#include "../BloodLib/BloodLib.h"
#include "../BloodLib/Channel.h"
#include "../BloodLib/Session.h"
#include "../BloodLib/Packet.h"
#include "RankingTypes.h"

namespace ranking {

// The object bound to an authenticated manager session (vtable 0x89860 in the original).
class ManagerChannel : public blood::Channel {
public:
    explicit ManagerChannel(u16 mgtWid);

    // vtable +0x38: the management world id of this session.
    u64 GetChannelValue() override;

    u16 mgtWid;    // +0x2a
};

struct ManageHandlerEntry {
    blood::PacketHandlerFn fn;
    u8 flag8;     // +8: requires a bound manager session
    u8 flag9;     // +9: resolve an alternative (reassembled) packet first
};

class ManageChannelMgr : public blood::ChannelManager {
public:
    ManageChannelMgr();
    ~ManageChannelMgr() override;

    bool OnAccept(blood::Session* session) override;             // sub_10250
    bool OnConnect(blood::Session* session) override;            // sub_10290: forbidden
    void OnClose(blood::Session* session) override;              // sub_102D0
    bool PacketHandler(blood::Session* session, blood::Packet* packet) override; // sub_103B0

    CRITICAL_SECTION lock_;
};

ManageChannelMgr* TheManageChannelMgr();

bool HandleManage_HelloReq(blood::Session* session, blood::Packet* packet);   // sub_28420
bool HandleManage_DeleteBlackList(blood::Session* session, blood::Packet* packet); // sub_28600
bool HandleManage_InsertBlackList(blood::Session* session, blood::Packet* packet); // sub_287C0

} // namespace ranking

#endif // RANKING_MANAGECHANNEL_DECL

#ifndef RANKING_MANAGECHANNEL_IMPL_SKIP

SOURCE_FILE("ManageChannel.cpp");

namespace ranking {
namespace {

static const wchar_t* const kTag = L"manage";
static const wchar_t* const kDispatch = L"ManageChannel::PacketHandler";

// Static table at RVA 0x9F190, 16-byte stride, commands 1..9. Only 1, 4 and 7 are populated.
ManageHandlerEntry g_manageHandlers[10] = {
    { NULL, 0, 0 },
    { &HandleManage_HelloReq, 0, 0 },
    { NULL, 0, 0 }, { NULL, 0, 0 },
    { &HandleManage_DeleteBlackList, 1, 0 },
    { NULL, 0, 0 }, { NULL, 0, 0 },
    { &HandleManage_InsertBlackList, 1, 0 },
    { NULL, 0, 0 }, { NULL, 0, 0 }
};

} // namespace

ManagerChannel::ManagerChannel(u16 mgtWid_) : mgtWid(mgtWid_) {}

u64 ManagerChannel::GetChannelValue() { return mgtWid; }

ManageChannelMgr::ManageChannelMgr() {
    InitializeCriticalSection(&lock_);
}

ManageChannelMgr::~ManageChannelMgr() {
    DeleteCriticalSection(&lock_);
}

bool ManageChannelMgr::OnAccept(blood::Session* session) {
    LOG(3, 21, L"[manage], accepted manager session, session-id:0x%I64X",
        kTag, L"ManageChannelMgr::OnAccept", (u64)(session ? session->id : 0));
    return true;
}

bool ManageChannelMgr::OnConnect(blood::Session* session) {
    LOG(0, 27, L"[manage], connect forbidden, session-id:0x%I64X",
        kTag, L"ManageChannelMgr::OnConnectForbidden", (u64)(session ? session->id : 0));
    return false;
}

void ManageChannelMgr::OnClose(blood::Session* session) {
    static const wchar_t* func = L"ManageChannelMgr::OnClose";
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    if (ch) {
        LOG(0, 40, L"[manage], closed, mgt-wid:%d, session-id:0x%I64X", kTag, func,
            static_cast<int>(ch->GetChannelValue()), (u64)session->id);
        ch->Detach(session, false);
        ch->Release();
    } else {
        LOG(0, 45, L"[manage], not authed session closed, session-id:0x%I64X",
            kTag, func, (u64)session->id);
    }
}

bool ManageChannelMgr::PacketHandler(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) {
        CRASH(57, L"== CRASH == [manage], handle packet failed; invalid parameter", kTag, kDispatch);
        return false;
    }
    if (!packet->current) {
        LOG(0, 63, L"[manage], handle packet failed; invalid packet size, size:%d, session-id:0x%I64X",
            kTag, kDispatch, 0, (u64)session->id);
        return false;
    }
    const int sizeMinus2 = blood::Packet_GetSize(packet) - 2;
    if (sizeMinus2 < 2) {
        LOG(0, 63, L"[manage], handle packet failed; invalid packet size, size:%d, session-id:0x%I64X",
            kTag, kDispatch, sizeMinus2, (u64)session->id);
        return false;
    }
    const u16 cmd = blood::Packet_GetCommand(packet);
    if (static_cast<u16>(cmd - 1) > 8) {
        LOG(0, 71, L"[manage], handle packet failed; packet command out of range, cmd:%d, session-id:0x%I64X",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id);
        return false;
    }
    const ManageHandlerEntry& entry = g_manageHandlers[cmd];
    if (!entry.fn) {
        LOG(0, 78, L"[manage], handle packet failed; handler not exists, cmd:%d, session-id:0x%I64X",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id);
        return false;
    }
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    bool handled = false;
    if (!entry.flag8) {
        LOG(1, 87, L"[manage], handle begin, cmd:%d, session-id:0x%I64X",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id);
        handled = entry.fn(session, packet);
        LOG(1, 89, L"[manage], handle end, cmd:%d, session-id:0x%I64X",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id);
    } else if (!ch) {
        LOG(0, 115, L"[manage], handle packet fail; unknown handler type, cmd:%d, session-id:0x%I64X",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id);
        handled = true;
    } else if (!entry.flag9) {
        const int wid = static_cast<int>(ch->GetChannelValue());
        LOG(1, 108, L"[manage], handle begin, cmd:%d, session-id:0x%I64X, mgt-wid:%d",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id, wid);
        entry.fn(session, packet);
        LOG(1, 110, L"[manage], handle end, cmd:%d, session-id:0x%I64X, mgt-wid:%d",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id, wid);
        handled = true;
    } else {
        // UNVERIFIED: sub_2B7AA0 resolves an alternative (fragment-reassembled) packet. The
        // flag9 branch is never taken by the installed table (both job entries have flag9 = 0),
        // so the received packet is used as the alternative here.
        const int wid = static_cast<int>(ch->GetChannelValue());
        LOG(1, 100, L"[manage], handle begin, cmd:%d, session-id:0x%I64X, mgt-wid:%d",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id, wid);
        entry.fn(session, packet);
        LOG(1, 102, L"[manage], handle end, cmd:%d, session-id:0x%I64X, mgt-wid:%d",
            kTag, kDispatch, static_cast<int>(cmd), (u64)session->id, wid);
        handled = true;
    }
    if (ch) ch->Release();
    return handled;
}

ManageChannelMgr* TheManageChannelMgr() {
    static ManageChannelMgr* mgr = new ManageChannelMgr();
    return mgr;
}

} // namespace ranking

#endif // RANKING_MANAGECHANNEL_IMPL_SKIP
