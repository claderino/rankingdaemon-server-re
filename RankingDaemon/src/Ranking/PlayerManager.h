// Ranking - player table (original: PlayerManager.cpp).
//
// Players are hashed by playerId % hashCount ("pc-list-hash-count") into per-playerType buckets
// (a red-black tree each, guarded by a critical section). A Player keeps, for every
// seasonContentsType 1..9, the score triple {primaryScore, secondaryScore, requestTime}, the time
// of the last modification, and the "best record" text (time attack).
#pragma once
#include "RankingTypes.h"

namespace ranking {

class PlayerManager;

class Player : public blood::RefCntObject {
public:
    Player();
    virtual ~Player();

    u8 playerType;                          // +0x40
    u64 playerId;                           // +0x48
    wchar_t playerName[0x21];               // +0x50
    u16 worldId;                            // +0x92
    u16 job;                                // +0x94 (see PlayerManager::IsBlocked for the block flag)
    u64 guildId;
    u64 lastModificationLogId;              // +0x98
    wchar_t guildName[0x21];
    wchar_t logSummary[0x21];               // +0xA0
    u64 lastModificationTime;               // +0xE8
    RankingScore scores[kMaxSeasonContentsType];          // +0xF0 + ct * 0x18 (index ct-1)
    u64 perContentsTime[kMaxSeasonContentsType];          // +0x1E0 + ct * 8  (index ct-1)
    wchar_t* bestRecord[kMaxSeasonContentsType];          // +0x230 + ct * 8  (index ct-1)
    CRITICAL_SECTION lock;                  // +0x18 guards the fields above

private:
    Player(const Player&);
    Player& operator=(const Player&);
};

// Fields used to create a player (AddPlayer) - original arguments of sub_11880 / sub_0B0AD0.
struct PlayerCreateInfo {
    u64 playerId;
    const wchar_t* playerName;
    u16 worldId;
    u16 job;
    u64 guildId;
    const wchar_t* guildName;
    u64 lastModificationLogId;
    const wchar_t* logSummary;
    time_t lastModificationTime;
};

class PlayerManager {
public:
    PlayerManager();
    ~PlayerManager();

    bool Initialize(int hashCount);                         // sub_110F0
    void Release();                                         // sub_11360

    // Returns the player with an ADDED reference, or NULL.
    Player* FindPlayer(u8 playerType, u64 playerId);        // sub_115C0
    // Finds or creates the player; returns it with an ADDED reference.
    Player* AddPlayer(u8 playerType, u8 seasonContentsType, const PlayerCreateInfo& info);   // sub_11880
    void RemovePlayer(Player* player);

    bool SetScore(Player* player, u8 seasonContentsType, const RankingScore& score);        // sub_10AD0
    void UpdateInfo(Player* player, u8 seasonContentsType, u64 logId, const wchar_t* name, u16 job,
                    u64 guildId, const wchar_t* guildName, const wchar_t* logSummary);     // sub_10B70
    bool SetBestRecord(Player* player, u8 seasonContentsType, const wchar_t* record);       // sub_10D80
    bool GetScore(Player* player, u8 seasonContentsType, RankingScore* score) const;        // sub_10E70
    bool GetBestRecord(Player* player, u8 seasonContentsType, wchar_t* out, size_t cap) const;   // sub_10FB0
    bool IsBlocked(const Player* player) const;             // sub_05440 (reads +0x94 under the lock)
    u64 GetRanking(const Player* player, u8 seasonContentsType) const;   // sub_05530: +0x1E0 + (type-1)*8
    u64 GetPlayerId(const Player* player) const;            // sub_12680
    u8 GetPlayerType(const Player* player) const;           // sub_12760

    int hashCount() const { return hashCount_; }

private:
    PlayerManager(const PlayerManager&);
    PlayerManager& operator=(const PlayerManager&);
    struct Impl;
    Impl* impl_;
    int hashCount_;
};

} // namespace ranking
