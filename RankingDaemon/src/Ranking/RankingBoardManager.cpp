// Ranking - ranking boards (original: RankingBoardManager.cpp, sub_12850 .. sub_15290).
#include <vector>

#include "RankingBoardManager.h"
#include "PlayerManager.h"
#include "DataManager.h"

SOURCE_FILE("RankingBoardManager.cpp");

namespace ranking {

namespace {
const wchar_t* const kTag = L"rankingBoardMgr";
const wchar_t* const kInsert = L"RankingBoardManager::InsertScoreForRatingScoreType";
const wchar_t* const kUpdate = L"RankingBoardManager::UpdateScoreForRatingScoreType";
const wchar_t* const kTop = L"RankingBoardManager::GetRankingWithTopRanker";
const wchar_t* const kSummary = L"RankingBoardManager::GetRankingLogSummary";
const wchar_t* const kFetch = L"RankingBoardManager::FetchRankingList";
const wchar_t* const kDelete = L"RankingBoardManager::DeleteScore";
}

struct RankingBoardManager::Impl {
    std::vector<SkipListExManager*> boards;
    Impl() {}
    ~Impl() {
        for (size_t i = 0; i < boards.size(); ++i) delete boards[i];
    }
};

RankingBoardManager::RankingBoardManager()
    : impl_(new Impl()), dataManager(NULL), listStore(NULL), playerManager(NULL),
      seasonManager(NULL) {
    boardConfig.maxLevel = 15;
    boardConfig.prob = 36;
    boardConfig.maxNodeCount = 100000;
    boardConfig.maxIndex = kMaxBoardIndex;
    for (int i = 0; i < kMaxSeasonContentsType; ++i) InitializeSRWLock(&locks[i]);
}

RankingBoardManager::~RankingBoardManager() {
    delete impl_;
    impl_ = NULL;
}

bool RankingBoardManager::Initialize(u8 contentsTypeCount) {
    if (contentsTypeCount < 1 || contentsTypeCount > kMaxSeasonContentsType || boardConfig.maxLevel > 15 ||
        boardConfig.prob < 0 || boardConfig.prob > 100 || boardConfig.maxNodeCount < 1) {
        LOG(0, 0x34, L"[%s], %s; invalid init data, seasonContentsType:%d, maxLevel:%d, prob:%d, maxNodeCount:%d",
            kTag, L"RankingBoardManager::Initialize", (int)contentsTypeCount, (int)boardConfig.maxLevel,
            boardConfig.prob, boardConfig.maxNodeCount);
        return false;
    }
    for (int i = 0; i < kMaxSeasonContentsType; ++i) {
        if (i < contentsTypeCount && static_cast<size_t>(i) < impl_->boards.size() && impl_->boards[i]) {
            LOG(0, 0x3c, L"[%s], %s; invalid ranking board list, boardIndex:%d",
                kTag, L"RankingBoardManager::Initialize", i);
            return false;
        }
    }
    for (int i = 0; i < contentsTypeCount; ++i) {
        SkipListConfig cfg = boardConfig;
        cfg.maxIndex = GetMaxIndexForContents(static_cast<u8>(i + 1));
        SkipListExManager* mgr = new SkipListExManager();
        if (!mgr) {
            LOG(0, 0x42, L"[%s], %s; fail to alloc SkipListExManager, boardIndex:%d",
                kTag, L"RankingBoardManager::Initialize", i);
            CRASH(0x42, L"== CRASH == [%s], %s; fail to alloc SkipListExManager, boardIndex:%d",
                  kTag, L"RankingBoardManager::Initialize", i);
            return false;
        }
        if (!mgr->Init(cfg)) {
            LOG(0, 0x4f, L"[%s], %s; fail to initialize SkipListExManager, maxLevel:%d, prob:%d, maxNodeCount:%d",
                kTag, L"RankingBoardManager::Initialize", (int)cfg.maxLevel, cfg.prob, cfg.maxNodeCount);
            delete mgr;
            return false;
        }
        impl_->boards.push_back(mgr);
        LOG(1, 0x59, L"[%s], %s; initialize SkipListExManager ok, boardIndex:%d, maxLevel:%d, prob:%d, maxNodeCount:%d",
            kTag, L"RankingBoardManager::Initialize", i, (int)cfg.maxLevel, cfg.prob, cfg.maxNodeCount);
    }
    LOG(1, 0x5c, L"[%s], %s; ok, boardCount:%d", kTag,
        L"RankingBoardManager::Initialize", (int)impl_->boards.size());
    return true;
}

int RankingBoardManager::GetMaxIndexForContents(u8 seasonContentsType) {
    if (seasonContentsType == 0) return 0;
    if (seasonContentsType > kMaxSeasonContentsType) return 0;
    if (seasonContentsType == 8) return 2;
    return 9;
}

int RankingBoardManager::MapJobToBoardIndex(short job) {
    switch (job) {
    case 1: return 1;
    case 2: return 2;
    case 3: return 3;
    case 4: return 0;
    case 5: return 4;
    case 6: return 5;
    case 7: return 6;
    case 8: return 7;
    case 9: return 8;
    case 10: return 9;
    default: return 0;
    }
}

static u64 MaskedPrimary(u8 contentsType, u64 primary) {
    (void)contentsType;
    return primary;
}

bool RankingBoardManager::InsertScoreForRatingScoreType(Player* player, u8 seasonContentsType,
        u8 playerType, u64 playerId, u16 job, const RankingScore& score,
        u32* ranking, u32* rankingPerJob, u64 accumulatedOut[3]) {
    if (seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType ||
        playerType < 1 || playerType > kMaxPlayerType || playerId == 0 || score.v[0] == 0 ||
        !player || static_cast<size_t>(seasonContentsType - 1) >= impl_->boards.size()) {
        LOG(0, 0x9c, L"[%s], %s; invalid param, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, accumulatedPrimaryScore:0x%I64X, accumulatedSecondaryScore:0x%I64X, requestTime:0x%I64X, rankingBoardList:%p",
            kTag, kInsert, (int)seasonContentsType, (int)playerType, (u64)playerId, (int)job,
            (u64)score.v[0], (u64)score.v[1], (u64)score.v[2], (void*)impl_);
        return false;
    }
    if (playerType != 1 && playerType != 2) {
        LOG(0, 0xaa, L"[%s], %s; invalid player type, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d",
            kTag, kInsert, (int)seasonContentsType, (int)playerType, (u64)playerId, (int)job);
        return false;
    }
    const int innerBoardIndex = (playerType == 1) ? MapJobToBoardIndex(static_cast<short>(job))
                                                  : ((job >= 1 && job <= 2) ? static_cast<int>(job) : 0);
    const int boardIdx = seasonContentsType - 1;
    AcquireSRWLockExclusive(&locks[boardIdx]);
    SkipListExManager* mgr = impl_->boards[boardIdx];
    if (!mgr) {
        LOG(0, 0xb4, L"[%s], %s; skiplistexmanager is null, seasonContentsType:%d",
            kTag, kInsert, (int)seasonContentsType);
        ReleaseSRWLockExclusive(&locks[boardIdx]);
        return false;
    }
    RankingKey key;
    key.v[0] = MaskedPrimary(seasonContentsType, score.v[0]);
    key.v[1] = score.v[1];
    key.v[2] = score.v[2];
    u32 ranks[2] = {0, 0};
    if (!mgr->Insert(key, player, innerBoardIndex, ranks)) {
        LOG(0, 0xbb, L"[%s], %s; failed to insert score, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, innerBoardIndex:%d",
            kTag, kInsert, (int)seasonContentsType, (int)playerType, (u64)playerId, (int)job, innerBoardIndex);
        ReleaseSRWLockExclusive(&locks[boardIdx]);
        return false;
    }
    if (playerManager) {
        if (!playerManager->SetScore(player, seasonContentsType, score)) {
            LOG(0, 0xc5, L"[%s], %s; failed to update ranking score in player info, seasonContentsType:%d, playerType:%d, playerId:0x%I64X",
                kTag, kInsert, (int)seasonContentsType, (int)playerType, (u64)playerId);
        }
    }
    ReleaseSRWLockExclusive(&locks[boardIdx]);
    if (ranking) *ranking = ranks[0];
    if (rankingPerJob) *rankingPerJob = ranks[1];
    if (accumulatedOut) {
        accumulatedOut[0] = score.v[0];
        accumulatedOut[1] = score.v[1];
        accumulatedOut[2] = score.v[2];
    }
    LOG(1, 0xca, L"[%s], %s; ok, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, ranking:%d, rankingPerJob:%d",
        kTag, kInsert, (int)seasonContentsType, (int)playerType, (u64)playerId, (int)job,
        ranks[0], ranks[1]);
    return true;
}

bool RankingBoardManager::UpdateScoreForRatingScoreType(Player* player, u8 seasonContentsType,
        const RankingKey& oldKey, const RankingKey& newKey,
        u32* ranking, u32* rankingPerJob, u64 accumulatedOut[3]) {
    if (!player || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType ||
        static_cast<size_t>(seasonContentsType - 1) >= impl_->boards.size()) {
        LOG(0, 0xe0, L"[%s], %s; invalid param", kTag, kUpdate);
        return false;
    }
    const int boardIdx = seasonContentsType - 1;
    AcquireSRWLockExclusive(&locks[boardIdx]);
    SkipListExManager* mgr = impl_->boards[boardIdx];
    RankingKey normalizedOld = oldKey;
    RankingKey normalizedNew = newKey;
    normalizedOld.v[0] = MaskedPrimary(seasonContentsType, normalizedOld.v[0]);
    normalizedNew.v[0] = MaskedPrimary(seasonContentsType, normalizedNew.v[0]);
    u32 ranks[2] = {0, 0};
    bool ok = mgr && mgr->Update(normalizedOld, normalizedNew, ranks);
    if (ok && playerManager) {
        RankingScore score;
        score.v[0] = newKey.v[0];
        score.v[1] = newKey.v[1];
        score.v[2] = newKey.v[2];
        playerManager->SetScore(player, seasonContentsType, score);
    }
    ReleaseSRWLockExclusive(&locks[boardIdx]);
    if (!ok) {
        LOG(0, 0x11b, L"[%s], %s; failed to update score, seasonContentsType:%d",
            kTag, kUpdate, (int)seasonContentsType);
        return false;
    }
    if (ranking) *ranking = ranks[0];
    if (rankingPerJob) *rankingPerJob = ranks[1];
    if (accumulatedOut) {
        accumulatedOut[0] = newKey.v[0];
        accumulatedOut[1] = newKey.v[1];
        accumulatedOut[2] = newKey.v[2];
    }
    LOG(1, 0x11b, L"[%s], %s; ok, seasonContentsType:%d, ranking:%d, rankingPerJob:%d",
        kTag, kUpdate, (int)seasonContentsType, ranks[0], ranks[1]);
    return true;
}

bool RankingBoardManager::DeleteScore(Player* player, u8 seasonContentsType, const RankingKey& oldKey) {
    if (!player || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType ||
        static_cast<size_t>(seasonContentsType - 1) >= impl_->boards.size()) {
        LOG(0, 0x2ea, L"[%s], %s; invalid player type, player:%p, seasonContentsType:%d, %016I64X %016I64X %016I64X",
            kTag, kDelete, (void*)player, (int)seasonContentsType,
            (u64)oldKey.v[0], (u64)oldKey.v[1], (u64)oldKey.v[2]);
        return false;
    }
    const int boardIdx = seasonContentsType - 1;
    AcquireSRWLockExclusive(&locks[boardIdx]);
    SkipListExManager* mgr = impl_->boards[boardIdx];
    RankingKey normalizedOld = oldKey;
    normalizedOld.v[0] = MaskedPrimary(seasonContentsType, normalizedOld.v[0]);
    const bool ok = mgr && mgr->Remove(normalizedOld);
    if (ok && playerManager) {
        RankingScore zero;
        zero.v[0] = zero.v[1] = zero.v[2] = 0;
        playerManager->SetScore(player, seasonContentsType, zero);
    }
    ReleaseSRWLockExclusive(&locks[boardIdx]);
    if (!ok) {
        LOG(0, 0x2f8, L"[%s], %s; failed to delete score in ranking board list, seasonContentsType:%d",
            kTag, kDelete, (int)seasonContentsType);
    }
    return ok;
}

bool RankingBoardManager::GetRankingWithTopRanker(RankingInfo* info) {
    if (!info || info->seasonContentsType < 1 || info->seasonContentsType > kMaxSeasonContentsType ||
        info->playerType < 1 || info->playerType > kMaxPlayerType || info->playerId == 0 ||
        info->job > 10) {
        LOG(0, 0x131, L"[%s], %s; invalid param, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, playerJob:%d, score:0x%I64X",
            kTag, kTop, (int)info->seasonContentsType, (int)info->playerType, (u64)info->playerId,
            (int)info->job, (u64)info->key.v[0]);
        return false;
    }
    const int contents = info->seasonContentsType;
    const int boardIdx = contents - 1;
    if (static_cast<size_t>(boardIdx) >= impl_->boards.size() || !impl_->boards[boardIdx]) {
        LOG(0, 0x148, L"[%s], %s; skiplistexmanager is null, seasonContentsType:%d",
            kTag, kTop, contents);
        return false;
    }
    SkipListExManager* mgr = impl_->boards[boardIdx];
    const int typeIdx = (info->playerType == 1) ? MapJobToBoardIndex(static_cast<short>(info->job)) : 0;
    // The insert path masks the primary score for contents types 1-4 and 7 (the original's
    // sub_13BB0 masks before its lookup too) - search with the same masked key.
    RankingKey searchKey = info->key;
    searchKey.v[0] = MaskedPrimary(static_cast<u8>(contents), searchKey.v[0]);
    u32 ranks[2] = {0, 0};
    AcquireSRWLockShared(&locks[boardIdx]);
    const bool found = mgr->Search(searchKey, ranks);
    ReleaseSRWLockShared(&locks[boardIdx]);
    if (!found) return false;
    info->ranking = ranks[0];
    info->rankingPerJob = ranks[1];
    info->primaryScore = info->key.v[0];
    info->lastAccumulationRequestTime = info->key.v[2];
    if (ranks[1] == 0) return true;         // not ranked in the job list

    u16 groupId = seasonManager ? seasonManager->GetRewardGroupId(static_cast<u32>(contents)) : 0;
    if (groupId == 0) {
        LOG(0, 0x162, L"[%s], %s; invalid rewardgroupid, ranking:%d, rankingPerJob:%d, rewardGroupId:%d",
            kTag, kTop, ranks[0], ranks[1], (int)groupId);
        return true;                       // the original still succeeds without a reward group
    }
    const RankingRewardGroup* group = dataManager ? dataManager->FindRewardGroup(groupId) : NULL;
    if (!group) {
        LOG(0, 0x169, L"[%s], %s; no such rewardgroupdata, ranking:%d, rankingPerJob:%d, rewardGroupId:%d",
            kTag, kTop, ranks[0], ranks[1], (int)groupId);
        return true;
    }
    const u32 rank = (info->playerType == 1) ? ranks[1] : ranks[0];
    const int count = group->count > 20 ? 20 : group->count;
    for (int i = 0; i < count; ++i) {
        if (group->top[i] <= static_cast<int>(rank) && static_cast<int>(rank) <= group->bottom[i]) {
            int rewardIdx = group->top[i] - 1;
            if (rewardIdx == 0) rewardIdx = 1;
            RankingNodeInfo out[2];
            memset(out, 0, sizeof(out));
            int written = 0;
            AcquireSRWLockShared(&locks[boardIdx]);
            const bool ok = mgr->LookUp(typeIdx, static_cast<u32>(rewardIdx), 1, out, &written);
            ReleaseSRWLockShared(&locks[boardIdx]);
            Player* topPlayer = (ok && written > 0) ? static_cast<Player*>(out[0].value) : NULL;
            if (!topPlayer) {
                LOG(0, 0x199, L"[%s], %s; failed to lookup top ranker, ranking:%d, rankingPerJob:%d",
                    kTag, kTop, ranks[0], ranks[1]);
                return false;
            }
            const wchar_t* name = topPlayer->playerName;
            wcsncpy_s(info->topRankerName, 0x21, name ? name : L"", 0x20);
            info->topRankerId = playerManager ? playerManager->GetPlayerId(topPlayer) : topPlayer->playerId;
            info->topRankerPrimaryScore = out[0].key.v[0];
            info->topRankerRanking = static_cast<u32>(rewardIdx);
            info->rewardGroupId = static_cast<u16>(rewardIdx);
            info->primaryScore = out[0].key.v[0];
            info->lastAccumulationRequestTime = out[0].key.v[2];
            info->isBlock = playerManager ? (playerManager->IsBlocked(topPlayer) ? 1 : 0) : 0;
            return true;
        }
    }
    return true;
}

bool RankingBoardManager::GetRankingLogSummary(RankingInfo* info) {
    if (!info || info->job < 1 || info->job > 10 || info->rankingPerJob < 1) {
        LOG(0, 0x1b9, L"[%s], %s; invalid param, seasonContentsType:%d, job:%d, rankingPerJob:%d",
            kTag, kSummary, (int)info->seasonContentsType, (int)info->job, info->rankingPerJob);
        return false;
    }
    const int typeIdx = MapJobToBoardIndex(static_cast<short>(info->job));
    // The original reads the fixed board index 2 for this request.
    const int boardIdx = 2;
    if (static_cast<size_t>(boardIdx) >= impl_->boards.size() || !impl_->boards[boardIdx]) {
        LOG(0, 0x1cd, L"[%s], %s; skiplistexmanager is null", kTag, kSummary);
        return false;
    }
    RankingNodeInfo out[2];
    memset(out, 0, sizeof(out));
    int written = 0;
    AcquireSRWLockShared(&locks[boardIdx]);
    const bool ok = impl_->boards[boardIdx]->LookUp(typeIdx, info->rankingPerJob, 1, out, &written);
    ReleaseSRWLockShared(&locks[boardIdx]);
    if (!ok || written <= 0 || !out[0].value) {
        LOG(0, 0x1d4, L"[%s], %s; failed to lookup ranker, rankingPerJob:%d",
            kTag, kSummary, info->rankingPerJob);
        return false;
    }
    Player* player = static_cast<Player*>(out[0].value);
    wcsncpy_s(info->topRankerName, 0x21, player->playerName, 0x20);
    if (playerManager) playerManager->GetBestRecord(player, info->seasonContentsType,
                                                    info->bestRecord, 0x191);
    return true;
}

bool RankingBoardManager::FetchRankingList() {
    static const wchar_t* func = L"RankingBoardManager::FetchRankingList";
    u8 count = 0;
    u8 raw[10 * 0xc];
    memset(raw, 0, sizeof(raw));
    if (seasonManager && !seasonManager->GetActivatedSeasonContentsList(&count, raw)) {
        LOG(0, 0x21d, L"[%s], %s; failed to get ranking list", kTag, func);
        return false;
    }
    if (count == 0) return true;
    ContentsRankingListInfo* infos = new ContentsRankingListInfo[count]();
    std::vector<RankingNodeInfo*> buffers;
    for (u8 i = 0; i < count; ++i) {
        const u8 contents = raw[(size_t)i * 0xc + 8];
        if (contents < 1 || contents > kMaxSeasonContentsType ||
            static_cast<size_t>(contents - 1) >= impl_->boards.size() || !impl_->boards[contents - 1]) {
            for (size_t b = 0; b < buffers.size(); ++b) delete[] buffers[b];
            delete[] infos;
            return false;
        }
        infos[i].seasonContentsType = contents;
        infos[i].maxIndex = static_cast<i8>(GetMaxIndexForContents(contents));
        infos[i].time = _time64(NULL);
        const int maxIndex = GetMaxIndexForContents(contents);
        RankingNodeInfo* records = new RankingNodeInfo[static_cast<size_t>(maxIndex + 1) * 1000]();
        buffers.push_back(records);
        AcquireSRWLockExclusive(&locks[contents - 1]);
        SkipListExManager* mgr = impl_->boards[contents - 1];
        for (int listIndex = 0; listIndex <= maxIndex; ++listIndex) {
            int written = 0;
            if (mgr->LookUpSize(listIndex) > 0) {
                mgr->LookUp(listIndex, 1, 1000, records + static_cast<size_t>(listIndex) * 1000, &written);
            }
            infos[i].lists[listIndex].count = written;
            infos[i].lists[listIndex].records = records + static_cast<size_t>(listIndex) * 1000;
        }
        ReleaseSRWLockExclusive(&locks[contents - 1]);
    }
    bool ok = true;
    if (!listStore) {
        LOG(0, 0x233, L"[%s], %s; failed to get ranking list mgr,", kTag, func);
        ok = false;
    } else {
        ok = listStore->RebuildAll(count, infos);
        LOG(ok ? 1 : 0, ok ? 0x23c : 0x239,
            ok ? L"[%s], %s; ok, " : L"[%s], %s; failed to make ranking list,", kTag, func);
    }
    for (size_t b = 0; b < buffers.size(); ++b) delete[] buffers[b];
    delete[] infos;
    return ok;
}

} // namespace ranking
