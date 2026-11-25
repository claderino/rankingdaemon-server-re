// Ranking - skip list with rank support (original: SkipListEx.cpp, SkipListExNode.cpp,
// SkipListExManager.cpp, SkipListExNodePool.cpp).
//
// A board manager owns several skip lists ("board index" 0 = all jobs, 1..N = one per job group).
// Every list is sorted ascending by a 3 x u64 key {primaryScore, requestTime, extra}
// (lexicographic; an equal key means "already present"). Each node keeps span counts so that a
// rank (1-based position) can be found in O(log n) in both directions.
//
// Each node carries link/span arrays for TWO list families ("type" 0 = board index 0 and
// type 1 = every other index), so the same node object is linked into list 0 and its job list.
#pragma once
#include <vector>

#include "RankingTypes.h"

namespace ranking {

struct SkipListConfig {
    u8 maxLevel;            // skip-list-ex-max-level (0..15; shipped 11)
    int prob;               // skip-list-ex-prob (0..100; shipped 36): promotion probability in percent
    int maxNodeCount;       // skip-list-ex-max-node-count (max-ranking-count)
    int maxIndex;           // highest board index (9, or 2 for contents type 8)
};

class SkipListExNode {
public:
    SkipListExNode();
    virtual ~SkipListExNode();

    u8 level;               // +0x08 0..maxLevel
    RankingKey key;         // +0x28
    void* value;            // +0x40 (Player*)
    int boardIndex;         // +0x48
    int links[2];           // number of valid (span, forward, backward) slots per family = level + 1

    // The original keeps the owning list's state on its head node (node and list are one class).
    // These three members let the node algorithms work after the split into SkipListEx/SkipListExNode.
    int currentListLevel;   // valid only on a head node
    int insertError;        // error of the last InsertNode call (0 ok, 4 duplicate key)
    int& listSizeFor(int type) { return listSize_[type]; }
    SkipListExNode*& listTailFor(int type) { return listTail_[type]; }

    // Slot accessors (original GetSpan/SetSpan/GetFwdNode/... with type t in {0,1} and level L).
    u32 GetSpan(int type, int level_) const;
    void SetSpan(int type, int level_, u32 span);
    SkipListExNode* GetFwd(int type, int level_) const;
    void SetFwd(int type, int level_, SkipListExNode* node);
    SkipListExNode* GetBwd(int type, int level_) const;
    void SetBwd(int type, int level_, SkipListExNode* node);

    // Links this node into `list` (family `type`) keeping spans consistent; returns the 1-based
    // rank or false when the key already exists / on error.
    bool InsertNode(int type, SkipListExNode* head, u32* rank);
    // Walks from `head` to the predecessor of `key`; sets *rank and returns the node with exactly
    // this key or NULL.
    SkipListExNode* SearchNode(int type, SkipListExNode* head, const RankingKey& key, u32* rank) const;
    // Follows spans from `from` to the node at 1-based `rank`.
    static SkipListExNode* FindRankerBySpan(int type, SkipListExNode* from, u32 rank);

private:
    friend class SkipListEx;
    friend class SkipListExNodePool;
    SkipListExNode(const SkipListExNode&);
    SkipListExNode& operator=(const SkipListExNode&);
    struct Impl;
    Impl* impl_;
    int listSize_[2];
    SkipListExNode* listTail_[2];
};

// Pre-allocates nodes of every level and recycles them (original: SkipListExNodePool).
class SkipListExNodePool {
public:
    SkipListExNodePool();
    ~SkipListExNodePool();

    bool Init(const SkipListConfig& config);                // sub_26EE0
    SkipListExNode* AllocNode(u8 level);                    // sub_27DA0
    bool Deallocate(SkipListExNode* node);                  // sub_282C0
    const SkipListConfig& config() const { return config_; }

private:
    SkipListExNodePool(const SkipListExNodePool&);
    SkipListExNodePool& operator=(const SkipListExNodePool&);
    struct Impl;
    Impl* impl_;
    SkipListConfig config_;
};

// One ordered list of one board index (original: SkipListEx, 0x30 bytes).
class SkipListEx {
public:
    SkipListEx();
    ~SkipListEx();

    bool Init(SkipListExNodePool* pool, int index);         // sub_23750
    SkipListExNode* Head() const { return head_; }
    SkipListExNode* Tail() const;                           // sub_246E0
    int Size() const { return size_; }
    int Index() const { return index_; }
    int Type() const { return type_; }

    SkipListExNode* Insert(const RankingKey& key, void* value, int boardIndex, u32* rank);
    // Links an already allocated node (used by SkipListExManager::insertNode so that the same
    // node object can be linked into list 0 and its job list).
    bool LinkNode(SkipListExNode* node, u32* rank);         // sub_23820
    bool RemoveNode(SkipListExNode* node);                  // sub_24080
    SkipListExNode* Search(const RankingKey& key, u32* rank);
    SkipListExNode* FindRanker(u32 rank);                   // sub_24600 (1..size)
    // Reads up to `count` nodes starting at 1-based `startRank` into `out`; returns the number read.
    int LookUp(u32 startRank, int count, RankingNodeInfo* out);

    int error() const { return error_; }

private:
    SkipListEx(const SkipListEx&);
    SkipListEx& operator=(const SkipListEx&);
    SkipListExNodePool* pool_;
    int index_;             // +0x08 board index
    int type_;              // +0x0C 0 for index 0, 1 otherwise
    int size_;              // +0x10
    int currentLevel_;      // +0x14
    SkipListExNode* head_;  // +0x18
    SkipListExNode* tail_;  // +0x20
    int error_;             // +0x28
};

// All lists of one board (original: SkipListExManager).
class SkipListExManager {
public:
    SkipListExManager();
    ~SkipListExManager();

    bool Init(const SkipListConfig& config);                // sub_24D40
    bool IsInitialized() const;                             // sub_25B90

    // Inserts (key, value) into list 0 and list `index`. *rank receives the rank in list 0.
    bool Insert(const RankingKey& key, void* value, int index, u32* rank);        // sub_24FD0
    // Removes the node with this key from both lists and recycles it.
    bool Remove(const RankingKey& key);                     // sub_25240
    // Moves the node from oldKey to newKey (the node object is kept).
    bool Update(const RankingKey& oldKey, const RankingKey& newKey, u32* rank);   // sub_25370
    bool Search(const RankingKey& key, u32* rank);          // sub_256E0
    bool LookUp(int index, u32 startRank, int count, RankingNodeInfo* out, int* readCount);   // sub_25950
    int LookUpSize(int index) const;

    const SkipListConfig& config() const { return config_; }
    int error() const { return error_; }

private:
    SkipListExManager(const SkipListExManager&);
    SkipListExManager& operator=(const SkipListExManager&);
    SkipListExNode* CreateNode(const RankingKey& key, void* value, int index);   // sub_25CD0
    bool InsertNodeAtIndex(int index, SkipListExNode* node, u32* rank);         // sub_25D90
    bool completeSearchNode(int index, const RankingKey& key, void* value, u32* rank);
    void completeRemoveNode(int index, SkipListExNode* node, bool toPool);

    SkipListConfig config_;
    std::vector<SkipListEx*> lists_;     // +0x10.. (maxIndex + 1) lists
    SkipListExNodePool* pool_;           // +0x68
    int error_;                          // +0x70
};

} // namespace ranking
