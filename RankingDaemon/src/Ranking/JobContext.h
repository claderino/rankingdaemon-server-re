// Jobs of the ranking daemon (original: JobContext.cpp).
//
// The packet handlers instantiate these jobs on the stack, call Initialize(packet),
// verifyParameter(failReason) and handleJob(failReason) (the two virtual slots of the
// original), and then send ReplySuccess / ReplyFailure.  Database access is performed by
// RankingDB.cpp directly on the public fields below.
#pragma once
#include "../BloodLib/Packet.h"
#include "../BloodLib/Session.h"
#include "RankingTypes.h"

namespace ranking {

class RankingSeasonManager;
class PlayerManager;
class RankingBoardManager;
class RankingListStore;

// Daemon-wide ranking-list store. Implemented by RankingDaemon.cpp; previously only
// declared locally by InfoGatePacketHandler.cpp.
RankingListStore* TheRankingListStore();

// DAT_A0C00 in the original: insert-score jobs currently executing. Defined by
// GamePacketHandler.cpp; this is only a declaration, so it is safe to include widely.
extern volatile long g_activeInsertJobs;

// One row returned by usp_RetrieveRankingResultList / usp_LoadGuildRankingResultList.
// The original allocates 0x38 bytes and binds the ODBC result columns at fixed byte
// offsets; the seven qwords below preserve those offsets exactly.
//   retrieve: [0] PlayerID, [1] seasonNumber(low i32)/scheduleNo(hi i16),
//             [2] contentsType/scheduleNumber/ranking, [3] rankingPerJob,
//             [4] lastAccumulationRequestTime, [5] accumulatedPrimary,
//             [6] accumulatedSecondary.
//   guild:    [0] unused, [1] PlayerID, [2] contents/schedule/scheduleNo/rewardGroup,
//             [3] seasonNumber(low i32)/ranking(hi i16), [4] ranking,
//             [5] lastAccumulationRequestTime, [6] accumulatedPrimary.
struct RankingResultRecord {
    u64 v[7];
};

// Daemon-wide accessors. Implemented by RankingDaemon.cpp (NOT by this translation unit).
extern RankingSeasonManager* TheSeasonManager();
extern PlayerManager* ThePlayerManager();
extern RankingBoardManager* TheBoardManager();
extern bool IsServiceAvailable();
extern u16 GetServiceWorldId();
extern int GetMaxSearchCountOneTime();
extern int GetMaxRankingCount();   // config max-ranking-count (the original reads config+0x58 here)
extern int GetWorldId();

// Common base: the three virtuals are the original vtable slots +0x00 (dtor),
// +0x08 (verifyParameter) and +0x10 (handleJob).
class Job {
public:
    virtual ~Job();
    virtual bool Initialize(blood::Packet* packet);
    virtual bool verifyParameter(u16* failReason);
    virtual bool handleJob(u16* failReason);
};

// cmd 14: "hiqQqhQiQqchsqcqss" (wire fields in decompose order).
// All stored-procedure parameter numbers below are the parameters of
// dbo.usp_InsertPlayerSeasonScore; ?=1 (the procedure return value) is not stored.
class InsertPlayerRatingScoreJob : public Job {
public:
    InsertPlayerRatingScoreJob();
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    void ReplySuccess(blood::Session* session);
    void ReplyFailure(blood::Session* session, u16 failReason);

    int  rankingSeasonNumber;          // SP #2  (wire i, +0x08)
    u64  requestId;                    // SP #3  (wire q, +0x10)
    i64  requestTime;                  // SP #4  (wire q, +0x30, bound as SQL_TIMESTAMP)
    u8   seasonContentsType;           // SP #5  (wire c, +0x38)
    i16  seasonContentsScheduleNumber; // SP #6  (wire h, +0x3a)
    u64  playerId;                     // SP #7  (wire q, +0x18)
    i16  playerType;                   // SP #8  (wire Q, +0x3c)
    wchar_t playerName[0x21];          // SP #9  (wire s, +0x3e)
    u64  defaultPrimaryScore;          // SP #10 (wire q, +0x80)
    i32  primaryScore;                 // SP #11 (wire i at +0x24; scaled for type != 8)
    i64  secondaryScore;               // SP #12 (wire Q at +0x28; the binary binds 0)
    i16  worldId;                      // SP #13 (wire h, +0x20)
    i16  job;                          // SP #14 (wire c, +0x88)
    u64  guildId;                      // SP #15 (wire q, +0x90)
    wchar_t guildName[0x21];           // SP #16 (wire s, +0x98, nullable)
    wchar_t logSummary[0x191];         // SP #17 (wire s, +0xda, nullable)
    i64  lastModificationLogId;        // SP #18 (OUTPUT, +0x400)
    u64  accumulatedPrimaryScore;      // SP #19 (OUTPUT, +0x408)
    u64  accumulatedSecondaryScore;    // SP #20 (OUTPUT, +0x410)
    u8   isBlock;                      // SP #21 (OUTPUT, +0x418)
    i8   insertReason;                 // wire only (+0x22)
    i8   isWin;                        // wire only (+0x28), echoed in the long log
    u32  ranking;                      // output of the board manager (+0x438)
    u32  rankingPerJob;                // output of the board manager (+0x43c)
};

// cmd 16: "hiqqhQqqqchscqss". Same stored procedure as above, different field mapping.
class InsertRankingScoreJob : public Job {
public:
    InsertRankingScoreJob();
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    void ReplySuccess(blood::Session* session);
    void ReplyFailure(blood::Session* session, u16 failReason);

    int  rankingSeasonNumber;          // SP #2  (wire i, +0x08)
    u64  requestId;                    // SP #3  (wire q, +0x10)
    i64  requestTime;                  // SP #4  (+0x40, timestamp; set at construction)
    u8   seasonContentsType;           // SP #5  (wire c, +0x48)
    i16  seasonContentsScheduleNumber; // SP #6  (wire h, +0x4a)
    u64  playerId;                     // SP #7  (wire q, +0x18)
    i16  playerType;                   // SP #8  (wire q, +0x4c)
    wchar_t playerName[0x21];          // SP #9  (wire s, +0x4e)
    u64  defaultPrimaryScore;          // SP #10 (wire q, +0x28)
    u64  primaryScore;                 // SP #11 (wire q, +0x30)
    u64  secondaryScore;               // SP #12 (wire q, +0x38)
    i16  worldId;                      // SP #13 (wire h, +0x20)
    i16  job;                          // SP #14 (wire c, +0x90)
    u64  guildId;                      // SP #15 (wire q, +0x98)
    wchar_t guildName[0x21];           // SP #16 (wire s, +0xa0, nullable)
    wchar_t logSummary[0x191];         // SP #17 (wire s, +0xe2, nullable)
    i64  lastModificationLogId;        // SP #18 (OUTPUT, +0x408)
    u64  accumulatedPrimaryScore;      // SP #19 (OUTPUT, +0x410)
    u64  accumulatedSecondaryScore;    // SP #20 (OUTPUT, +0x418)
    u8   isBlock;                      // SP #21 (OUTPUT, +0x420)
    i8   insertReason;                 // wire only (+0x22)
    u32  ranking;                      // board manager output (+0x440)
    u32  rankingPerJob;                // board manager output (+0x444)
};

// cmd 18 "hQq": blacklist the player and delete all of its scores. No reply packet.
class DeletePlayerJob : public Job {
public:
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;

    u8  playerType;   // SP #3 of usp_InsertBlackList (wire Q, +0x08)
    u64 playerId;     // SP #2 of usp_InsertBlackList (wire q, +0x10)
};

// cmd 12 "hhq": guild ranking result list; reply command 2 / "hihqChqchhihiqq;".
class LoadGuildRankingResultListJob : public Job {
public:
    LoadGuildRankingResultListJob();
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    // Composes the body; the caller calls composer.Finalize() and sends it.
    bool ComposeReply(blood::PacketComposer* composer);
    void ReplySuccess(blood::Session* session);
    void ReplyFailure(blood::Session* session, u16 failReason);

    int  worldId;          // SP #3 of usp_LoadGuildRankingResultList (+0x08)
    u16  clusterId;        // SP #2 (@WorldClusterID, wire h, +0x0c)
    u64  startSearchKey;   // SP #4 (@SearchKey, wire q, +0x10)
    std::vector<RankingResultRecord> results;
};

// cmd 9 "hhq": player's result list; reply composed by the handler (command 10).
class RetrieveRankingResultListJob : public Job {
public:
    ~RetrieveRankingResultListJob() override;
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    bool ComposeReply(blood::PacketComposer* composer);

    u16  worldId;    // SP #3 of usp_RetrieveRankingResultList (@PlayerType, wire h, +0x08)
    u64  playerId;   // SP #2 (@PlayerID, wire q, +0x10)
    std::vector<RankingResultRecord> results;
};

// Management cmd 4 / 7: "hqqQ".
class DeleteBlackListJob : public Job {
public:
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    void ReplySuccess(blood::Session* session);
    void ReplyFailure(blood::Session* session, u16 failReason);

    u64 tid;        // reply value (wire q, +0x08)
    u64 playerId;   // SP #2 of usp_DeleteBlackList/@PlayerID (wire q, +0x10)
    u8  playerType; // SP #3 (@PlayerType, wire Q, +0x18)
};

class InsertBlackListJob : public Job {
public:
    bool Initialize(blood::Packet* packet) override;
    bool verifyParameter(u16* failReason) override;
    bool handleJob(u16* failReason) override;
    void ReplySuccess(blood::Session* session);
    void ReplyFailure(blood::Session* session, u16 failReason);

    u64 tid;        // reply value (wire q, +0x08)
    u64 playerId;   // SP #2 of usp_InsertBlackList/@PlayerID (wire q, +0x10)
    u8  playerType; // SP #3 (@PlayerType, wire Q, +0x18)
};

} // namespace ranking
