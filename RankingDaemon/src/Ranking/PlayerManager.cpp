// Ranking - player table (original: PlayerManager.cpp, sub_109C0 .. sub_12760).
// The original stores per-playerType buckets as red-black trees; std::map is used here with the
// same semantics. Every bucket has its own critical section, as in the original.
#include <map>
#include <vector>

#include "PlayerManager.h"

SOURCE_FILE("PlayerManager.cpp");

namespace ranking {

struct PlayerManager::Impl {
    struct Bucket {
        CRITICAL_SECTION lock;
        std::map<u64, Player*> players;
        Bucket() { InitializeCriticalSection(&lock); }
        ~Bucket() { DeleteCriticalSection(&lock); }
        Bucket(const Bucket&);
        Bucket& operator=(const Bucket&);
    };
    std::vector<Bucket*> buckets[3];
    CRITICAL_SECTION lock;
    Impl() { InitializeCriticalSection(&lock); }
    ~Impl() {
        DeleteCriticalSection(&lock);
        for (int type = 0; type < 3; ++type) {
            for (size_t i = 0; i < buckets[type].size(); ++i) delete buckets[type][i];
        }
    }
};

Player::Player() : playerType(0), playerId(0), worldId(0), job(0), guildId(0),
                   lastModificationLogId(0), lastModificationTime(0) {
    memset(playerName, 0, sizeof(playerName));
    memset(guildName, 0, sizeof(guildName));
    memset(logSummary, 0, sizeof(logSummary));
    for (int i = 0; i < kMaxSeasonContentsType; ++i) {
        scores[i] = RankingScore();
        perContentsTime[i] = 0;
        bestRecord[i] = NULL;
    }
    InitializeCriticalSection(&lock);
}

Player::~Player() {
    for (int i = 0; i < kMaxSeasonContentsType; ++i) delete[] bestRecord[i];
    DeleteCriticalSection(&lock);
}

PlayerManager::PlayerManager() : impl_(new Impl()), hashCount_(0) {
}

PlayerManager::~PlayerManager() {
    Release();
    delete impl_;
    impl_ = NULL;
}

bool PlayerManager::Initialize(int hashCount) {
    if (hashCount <= 0) return false;
    Release();
    hashCount_ = hashCount;
    for (int type = 0; type < 3; ++type) {
        impl_->buckets[type].assign(hashCount, NULL);
        for (int i = 0; i < hashCount; ++i) impl_->buckets[type][i] = new Impl::Bucket();
    }
    return true;
}

void PlayerManager::Release() {
    for (int type = 0; type < 3; ++type) {
        for (size_t i = 0; i < impl_->buckets[type].size(); ++i) {
            Impl::Bucket* b = impl_->buckets[type][i];
            if (!b) continue;
            EnterCriticalSection(&b->lock);
            for (std::map<u64, Player*>::iterator it = b->players.begin(); it != b->players.end(); ++it) {
                if (it->second) it->second->Release();
            }
            b->players.clear();
            LeaveCriticalSection(&b->lock);
            delete b;
        }
        impl_->buckets[type].clear();
    }
    hashCount_ = 0;
}

Player* PlayerManager::FindPlayer(u8 playerType, u64 playerId) {
    if (playerType > 2 || playerId == 0 || hashCount_ <= 0) return NULL;
    Impl::Bucket* b = impl_->buckets[playerType][playerId % static_cast<u64>(hashCount_)];
    EnterCriticalSection(&b->lock);
    std::map<u64, Player*>::iterator it = b->players.find(playerId);
    Player* player = (it == b->players.end()) ? NULL : it->second;
    if (player) player->AddRef();       // ADDED reference
    LeaveCriticalSection(&b->lock);
    return player;
}

Player* PlayerManager::AddPlayer(u8 playerType, u8 seasonContentsType, const PlayerCreateInfo& info) {
    if (playerType < 1 || playerType > 2 || info.playerId == 0 || hashCount_ <= 0) return NULL;
    if (seasonContentsType >= 1 && seasonContentsType <= kMaxSeasonContentsType) {
        // validated, as in the original's contents-type range check
    } else if (seasonContentsType != 0) {
        return NULL;
    }
    Impl::Bucket* b = impl_->buckets[playerType][info.playerId % static_cast<u64>(hashCount_)];
    EnterCriticalSection(&b->lock);
    std::map<u64, Player*>::iterator it = b->players.find(info.playerId);
    if (it != b->players.end()) {
        Player* existing = it->second;
        if (existing) existing->AddRef();   // ADDED reference
        LeaveCriticalSection(&b->lock);
        return existing;
    }
    Player* player = new Player();
    if (!player) { LeaveCriticalSection(&b->lock); return NULL; }
    player->playerType = playerType;
    player->playerId = info.playerId;
    if (info.playerName) wcsncpy_s(player->playerName, 0x21, info.playerName, 0x20);
    player->worldId = info.worldId;
    // The original keeps the low byte of the job at +0x94; the same byte is returned by
    // Player_IsBlocked (sub_05440) and sent as the "blocked" byte of ranking-list packets.
    player->job = static_cast<u16>(static_cast<u8>(info.job));
    player->guildId = info.guildId;
    if (info.guildName) wcsncpy_s(player->guildName, 0x21, info.guildName, 0x20);
    player->lastModificationLogId = info.lastModificationLogId;
    if (info.logSummary) wcsncpy_s(player->logSummary, 0x21, info.logSummary, 0x20);
    player->lastModificationTime = static_cast<u64>(info.lastModificationTime);
    if (seasonContentsType >= 1 && seasonContentsType <= kMaxSeasonContentsType && info.logSummary) {
        // The original calls SetBestRecord with the job's log summary/best record string.
        SetBestRecord(player, seasonContentsType, info.logSummary);
    }
    b->players[info.playerId] = player;  // bucket owns one reference; caller gets another
    player->AddRef();
    LeaveCriticalSection(&b->lock);
    return player;
}

void PlayerManager::RemovePlayer(Player* player) {
    if (!player || hashCount_ <= 0) return;
    if (player->playerType > 2) return;
    Impl::Bucket* b = impl_->buckets[player->playerType][player->playerId % static_cast<u64>(hashCount_)];
    EnterCriticalSection(&b->lock);
    std::map<u64, Player*>::iterator it = b->players.find(player->playerId);
    if (it != b->players.end() && it->second == player) {
        b->players.erase(it);
        player->Release();
    }
    LeaveCriticalSection(&b->lock);
}

bool PlayerManager::SetScore(Player* player, u8 seasonContentsType, const RankingScore& score) {
    if (!player || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType) return false;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    player->scores[seasonContentsType - 1] = score;
    player->perContentsTime[seasonContentsType - 1] = score.v[2];  // request time
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return true;
}

void PlayerManager::UpdateInfo(Player* player, u8 seasonContentsType, u64 logId,
                               const wchar_t* name, u16 job, u64 guildId,
                               const wchar_t* guildName, const wchar_t* logSummary) {
    if (!player) return;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    // The original only refreshes metadata when the record is newer than the stored one.
    if (logId > player->lastModificationLogId) {
        if (name) wcsncpy_s(player->playerName, 0x21, name, 0x20);
        if (logSummary) wcsncpy_s(player->logSummary, 0x21, logSummary, 0x20);
        if (guildName) wcsncpy_s(player->guildName, 0x21, guildName, 0x20);
        player->job = job;
        player->guildId = guildId;
        player->lastModificationLogId = logId;
        player->lastModificationTime = static_cast<u64>(_time64(NULL));
    }
    (void)seasonContentsType;
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
}

bool PlayerManager::SetBestRecord(Player* player, u8 seasonContentsType, const wchar_t* record) {
    if (!player || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType) return false;
    // Only time-attack contents types (5, 6, 9) use the best record in the original.
    if (seasonContentsType != 5 && seasonContentsType != 6 && seasonContentsType != 9) return false;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    wchar_t*& dest = player->bestRecord[seasonContentsType - 1];
    if (!dest) dest = new wchar_t[0x322]();
    if (!dest) { LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock)); return false; }
    if (record) wcsncpy_s(dest, 0x322, record, 0x191);
    else dest[0] = 0;
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return true;
}

bool PlayerManager::GetScore(Player* player, u8 seasonContentsType, RankingScore* score) const {
    if (!player || !score || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType) return false;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    *score = player->scores[seasonContentsType - 1];
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return true;
}

bool PlayerManager::GetBestRecord(Player* player, u8 seasonContentsType, wchar_t* out, size_t cap) const {
    if (!player || !out || cap == 0 || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType) return false;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    const wchar_t* rec = player->bestRecord[seasonContentsType - 1];
    if (rec) wcsncpy_s(out, cap, rec, cap - 1);
    else out[0] = 0;
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return rec != NULL;
}

bool PlayerManager::IsBlocked(const Player* player) const {
    if (!player) return false;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    const bool blocked = (player->job & 0xff) != 0;
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return blocked;
}

u64 PlayerManager::GetRanking(const Player* player, u8 seasonContentsType) const {
    if (!player || seasonContentsType < 1 || seasonContentsType > kMaxSeasonContentsType) return 0;
    EnterCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    const u64 value = player->perContentsTime[seasonContentsType - 1];
    LeaveCriticalSection(&const_cast<CRITICAL_SECTION&>(player->lock));
    return value;
}

u64 PlayerManager::GetPlayerId(const Player* player) const {
    return player ? player->playerId : 0;
}

u8 PlayerManager::GetPlayerType(const Player* player) const {
    return player ? player->playerType : 0;
}

} // namespace ranking
