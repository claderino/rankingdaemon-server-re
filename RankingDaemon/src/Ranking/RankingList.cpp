// Ranking - periodic ranking lists (original: RankingList.cpp, sub_1E3F0 / sub_1E720 / sub_1ED40).
#include <map>
#include <vector>

#include "RankingBoardManager.h"
#include "PlayerManager.h"
#include "RankingList.h"
#include "../BloodLib/Packet.h"

SOURCE_FILE("RankingList.cpp");

namespace ranking {

namespace {
const wchar_t* const kTag = L"rankinglist";
}

struct RankingListStore::Impl {
    // Key = (job << 8) | seasonContentsType, exactly as in sub_1EC30.
    std::map<u32, blood::PacketHolder*> packets;
    ~Impl() {
        for (std::map<u32, blood::PacketHolder*>::iterator it = packets.begin(); it != packets.end(); ++it) {
            if (it->second) it->second->Release();
        }
    }
};

RankingListStore::RankingListStore()
    : impl_(new Impl()), broadcast_(NULL), broadcastContext_(NULL) {
}

RankingListStore::~RankingListStore() {
    Clear();
    delete impl_;
    impl_ = NULL;
}

void RankingListStore::Clear() {
    for (std::map<u32, blood::PacketHolder*>::iterator it = impl_->packets.begin();
         it != impl_->packets.end(); ++it) {
        if (it->second) it->second->Release();
    }
    impl_->packets.clear();
}

blood::PacketHolder* RankingListStore::FindRankingListByKey(u8 seasonContentsType, u8 job) {
    const u32 key = (static_cast<u32>(job) << 8) | seasonContentsType;
    std::map<u32, blood::PacketHolder*>::iterator it = impl_->packets.find(key);
    if (it == impl_->packets.end() || !it->second) return NULL;
    it->second->AddRef();             // ADDED reference
    return it->second;
}

bool RankingListStore::ComposeOneList(u8 seasonContentsType, u8 job, u32 maxCount,
                                      const RankingNodeInfo* records, int count,
                                      blood::PacketHolder** outPacket) {
    if (!outPacket) return false;
    *outPacket = NULL;
    const u64 changedTime = static_cast<u64>(_time64(NULL));
    blood::PacketComposer composer(6, "hiccqCicshqsqqq;");
    composer.NewBuffer();
    // "ccq": content type, board index (job), changed time.
    composer.Compose(3, (int)seasonContentsType, (int)job, (u64)changedTime);
    composer.BeginRepeat();
    u32 composed = 0;
    for (int i = 0; i < count && composed < maxCount; ++i) {
        const RankingNodeInfo& record = records[i];
        Player* player = static_cast<Player*>(record.value);
        if (composer.Free() < 0xaf) composer.NewBuffer();
        const u32 rank = composed + 1;
        const int blocked = player ? (player->job & 0xff) : 0;
        const wchar_t* name = player ? player->playerName : L"";
        const int worldId = player ? player->worldId : 0;
        const u64 logId = player ? player->lastModificationLogId : 0;
        const wchar_t* summary = player ? player->logSummary : L"";
        const u64 scoreA = record.key.v[0];
        const u64 scoreB = player ? player->perContentsTime[seasonContentsType - 1] : 0;
        const u64 scoreC = scoreB;   // both sub_5530 calls in sub_1E3F0 use the same type
        composer.Compose(9, (i32)rank, blocked, (wchar_t*)name, worldId, (u64)logId,
                         (wchar_t*)summary, (u64)scoreA, (u64)scoreB, (u64)scoreC);
        composer.util.NextElement();
        ++composed;
    }
    composer.EndRepeat();
    composer.Finalize();

    blood::PacketHolder* holder = new blood::PacketHolder();
    if (!holder) return false;
    holder->packet.first = composer.packet.first;
    holder->packet.last = composer.packet.last;
    holder->packet.current = composer.packet.current;
    holder->packet.splitter = NULL;   // the composer's splitter lives on its stack
    composer.packet.first = composer.packet.last = composer.packet.current = NULL;
    composer.packet.splitter = NULL;
    *outPacket = holder;              // caller owns the initial reference
    return true;
}

bool RankingListStore::RebuildAll(int count, ContentsRankingListInfo* infos) {
    if (count <= 0 || !infos) return false;
    std::map<u32, blood::PacketHolder*> fresh;
    for (int i = 0; i < count; ++i) {
        ContentsRankingListInfo& info = infos[i];
        if (info.seasonContentsType < 1 || info.seasonContentsType > kMaxSeasonContentsType) continue;
        for (int listIndex = 0; listIndex <= info.maxIndex; ++listIndex) {
            const ContentsRankingListInfo::List& list = info.lists[listIndex];
            if (list.count <= 0 || !list.records) continue;
            blood::PacketHolder* holder = NULL;
            if (!ComposeOneList(static_cast<u8>(info.seasonContentsType), static_cast<u8>(listIndex), 1000,
                                list.records, list.count, &holder)) continue;
            fresh[(static_cast<u32>(listIndex) << 8) | info.seasonContentsType] = holder;
        }
    }
    // Replace the stored set (release old holders).
    for (std::map<u32, blood::PacketHolder*>::iterator it = impl_->packets.begin();
         it != impl_->packets.end(); ++it) {
        if (it->second) it->second->Release();
    }
    impl_->packets.swap(fresh);

    if (broadcast_) {
        std::map<u8, bool> notified;
        for (int i = 0; i < count; ++i) {
            u8 type = static_cast<u8>(infos[i].seasonContentsType);
            if (notified[type]) continue;
            notified[type] = true;
            broadcast_(broadcastContext_, type, static_cast<u64>(_time64(NULL)));
        }
    }
    return true;
}

RankingListMaker::RankingListMaker()
    : periodMs(600000), lastTick_(0), boardManager_(NULL), store_(NULL), timers_(NULL) {
}

RankingListMaker::~RankingListMaker() {
}

void RankingListMaker::Arm(blood::TimerQueue* timers) {
    timers_ = timers;
    if (timers_) timers_->Add(static_cast<u32>(periodMs), this);
}

void RankingListMaker::HandleEvent() {
    static const wchar_t* func = L"RankingListMaker::HandleEvent";
    if (!boardManager_) return;
    const u64 before = GetTickCount64();
    const bool ok = boardManager_->FetchRankingList();
    if (!ok) return;
    const u64 duration = GetTickCount64() - before;
    int interval = periodMs - static_cast<int>(duration % static_cast<u64>(periodMs));
    LOG(1, 0xff, L"[%s], %s; duration:%d, interval:%d", kTag, func,
        static_cast<int>(duration), interval);
    Arm(timers_ ? timers_ : blood::DaemonTimers());
}

} // namespace ranking
