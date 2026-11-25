// Ranking - manager of all lists of one board (original: SkipListExManager.cpp, sub_24D40 ..
// sub_25D90). Insert/Remove/Update always touch list 0 and the node's job list.
#include "SkipListExImpl.h"

SOURCE_FILE("SkipListExManager.cpp");

namespace ranking {

SkipListExManager::SkipListExManager() : pool_(NULL), error_(0) {
    config_.maxLevel = 0;
    config_.prob = 0;
    config_.maxNodeCount = 0;
    config_.maxIndex = 0;
}

SkipListExManager::~SkipListExManager() {
    for (size_t i = 0; i < lists_.size(); ++i) delete lists_[i];
    lists_.clear();
    delete pool_;
    pool_ = NULL;
}

bool SkipListExManager::Init(const SkipListConfig& config) {
    config_ = config;
    if (config_.maxLevel > 15 || config_.prob < 0 || config_.prob > 100 ||
        config_.maxNodeCount < 1 || config_.maxIndex < 1 || config_.maxIndex > 10) {
        LOG(0, 0x38, L"[%s], Init; input parameters are not valid, max-level:%d, prob:%d, max-node-count:%d, max-index:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (int)config_.maxLevel, config_.prob, config_.maxNodeCount,
            config_.maxIndex, 1);
        error_ = 1;
        return false;
    }
    pool_ = new SkipListExNodePool();
    if (!pool_) {
        LOG(0, 0x40, L"[%s], Init; SkipListExNodePool memory allocation failed, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 1);
        error_ = 1;
        return false;
    }
    if (!pool_->Init(config_)) {
        LOG(0, 0x47, L"[%s], Init; NodePool initialization failed, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 1);
        error_ = 1;
        return false;
    }
    for (int i = 0; i <= config_.maxIndex; ++i) {
        SkipListEx* list = new SkipListEx();
        if (!list) {
            LOG(0, 0x51, L"[%s], Init; SkipListEx memory allocation failed, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 1);
            error_ = 1;
            return false;
        }
        if (!list->Init(pool_, i)) {
            LOG(0, 0x58, L"[%s], Init; SkipListEx initialization failed, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 1);
            delete list;
            error_ = 1;
            return false;
        }
        lists_.push_back(list);
    }
    error_ = 0;
    return true;
}

bool SkipListExManager::IsInitialized() const {
    if (!pool_) {
        LOG(0, 0x1fa, L"[%s], isInitialized; node-pool is NULL", L"skiplist", L"SkipListExManager::Handle");
        return false;
    }
    for (size_t i = 0; i < lists_.size(); ++i) {
        if (!lists_[i]) {
            LOG(0, 0x202, L"[%s], isInitialized; skip-list-ex is NULL", L"skiplist", L"SkipListExManager::Handle");
            return false;
        }
    }
    return !lists_.empty() && static_cast<int>(lists_.size()) == config_.maxIndex + 1;
}

SkipListExNode* SkipListExManager::CreateNode(const RankingKey& key, void* value, int index) {
    int level = 0;
    for (;;) {
        const int roll = rand() % 100 + 1;
        if (config_.prob < roll || static_cast<int>(config_.maxLevel) <= level) break;
        ++level;
    }
    SkipListExNode* node = pool_->AllocNode(static_cast<u8>(level));
    if (!node) return NULL;
    node->key = key;
    node->value = value;
    node->boardIndex = index;
    return node;
}

bool SkipListExManager::InsertNodeAtIndex(int index, SkipListExNode* node, u32* rank) {
    if (index < 0 || index >= static_cast<int>(lists_.size()) || !lists_[index]) {
        error_ = 3;
        if (rank) *rank = 0;
        return false;
    }
    SkipListEx* list = lists_[index];
    const int size = list->Size();
    if (size == config_.maxNodeCount) {
        SkipListExNode* tail = list->Tail();
        if (!tail) {
            LOG(0, 0x228, L"[%s], insertNode; tail-node is null when skip-list-ex-size is not 0, skip-list-index:%d, size:%d",
                L"skiplist", L"SkipListExManager::Handle", index, size);
            error_ = 1;
            if (rank) *rank = 0;
            return false;
        }
        if (KeyLess(node->key, tail->key)) {
            // Original 0x25D90: tail > new, so the new key is worse and is not inserted.
            if (rank) *rank = 0;
            return true;
        }
        if (KeyEqual(node->key, tail->key)) {
            // Only a strictly better key evicts. Equality is the normal duplicate-key path.
            const bool ok = list->LinkNode(node, rank);
            error_ = list->error();
            if (!ok && rank) *rank = 0;
            return ok;
        }
        // new > tail: evict the tail and insert the strictly better key.
        if (!list->RemoveNode(tail)) {
            LOG(0, 0x23b, L"[%s], insertNode; RemoveNode on tail-node failed, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, skip-list-index:%d, error-code:%d",
                L"skiplist", L"SkipListExManager::Handle", (u64)tail->key.v[0], (u64)tail->key.v[1], (u64)tail->key.v[2],
                tail->value, tail->boardIndex, index, list->error());
            error_ = list->error();
            if (rank) *rank = 0;
            return false;
        }
        error_ = list->error();   // original sets manager error after RemoveNode too (sub_25D90:0x852)
        // The original reads the tail's backward link at the tail's own level (sub_25D90:0x871-0x873).
        if (!tail->GetBwd(list->Type(), tail->level)) pool_->Deallocate(tail);
    }
    const bool ok = list->LinkNode(node, rank);
    error_ = list->error();       // unconditional (sub_25D90:0x888)
    if (!ok) {
        LOG(0, 0x24d, L"[%s], insertNode; InsertNode failed, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, skip-list-index:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (u64)node->key.v[0], (u64)node->key.v[1], (u64)node->key.v[2],
            node->value, index, index, list->error());
        error_ = list->error();
    }
    return ok;
}

bool SkipListExManager::Insert(const RankingKey& key, void* value, int index, u32* rank) {
    u32 ranks[2] = {0, 0};
    if (!IsInitialized()) {
        LOG(0, 0x6d, L"[%s], Insert; skip-list-ex-manager is not initialized, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 2);
        error_ = 2;
        if (rank) *rank = 0;
        return false;
    }
    // The original rejects index 0; the board manager maps some jobs to board index 0, so we
    // accept it and link the node only once (list 0 == the node's own list in that case).
    if (index < 0 || index > config_.maxIndex) {
        LOG(0, 0x74, L"[%s], Insert; invalid input, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], value, index, 3);
        error_ = 3;
        if (rank) *rank = 0;
        return false;
    }
    SkipListExNode* node = CreateNode(key, value, index);
    if (!node) {
        LOG(0, 0x7d, L"[%s], Insert; create node failed, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], value, index, 1);
        error_ = 1;
        if (rank) *rank = 0;
        return false;
    }
    bool ok0 = InsertNodeAtIndex(0, node, &ranks[0]);
    if (!ok0) {
        LOG(0, 0x84, L"[%s], Insert; insert node failed, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, skip-list-index:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], value, index, 0, error_);
        pool_->Deallocate(node);
        if (rank) *rank = 0;
        return false;
    }
    if (index != 0) {
        if (!InsertNodeAtIndex(index, node, &ranks[1])) {
            LOG(0, 0x92, L"[%s], Insert; insert node failed, key:0x%016I64X %016I64X %016I64X, value:0x%p, index:%d, skip-list-index:%d, error-code:%d",
                L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], value, index, index, error_);
            completeRemoveNode(index, node, true);
            if (rank) *rank = 0;
            return false;
        }
    } else {
        ranks[1] = ranks[0];
    }
    if (ranks[0] == 0 && ranks[1] == 0) pool_->Deallocate(node);
    error_ = 0;
    if (rank) rank[0] = ranks[0];
    if (rank && index != 0) rank[1] = ranks[1];
    return true;
}

bool SkipListExManager::completeSearchNode(int index, const RankingKey& key, void* value,
                                           u32* rank) {
    (void)value;
    if (index < 0 || index >= static_cast<int>(lists_.size())) {
        error_ = 3;
        return false;
    }
    u32 r = 0;
    SkipListExNode* node = lists_[index]->Search(key, &r);
    if (node && rank) rank[0] = r;
    if (!node) {
        LOG(0, 0x25e, L"[%s], completeSearchNode; SearchNode failed, key:0x%016I64X %016I64X %016I64X, index:%d skip-list-index:%d error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], index, index, lists_[index]->error());
        error_ = lists_[index]->error();
        return false;
    }
    if (index != 0) {
        r = 0;
        SkipListExNode* node0 = lists_[0]->Search(key, &r);
        if (node0 && rank) rank[1] = r;
        if (!node0) {
            LOG(0, 0x26c, L"[%s], completeSearchNode; SearchNode failed, key:0x%016I64X %016I64X %016I64X, index:%d skip-list-index:%d error-code:%d",
                L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2], index, 0, lists_[0]->error());
            error_ = lists_[0]->error();
            return false;
        }
    } else if (rank) {
        rank[1] = rank[0];
    }
    error_ = 0;
    return true;
}

bool SkipListExManager::Remove(const RankingKey& key) {
    u32 ranks[2] = {0, 0};
    if (!IsInitialized()) {
        LOG(0, 0xb3, L"[%s], Remove; skip-list-ex-manager is not initialized, error-code:%d", L"skiplist", L"SkipListExManager::Handle", 2);
        error_ = 2;
        return false;
    }
    // Searching list 0 gives us the node; its boardIndex identifies the second list.
    u32 rank0 = 0;
    SkipListExNode* node = lists_[0]->Search(key, &rank0);
    if (!node) {
        error_ = lists_[0]->error() ? lists_[0]->error() : 3;
        return false;
    }
    completeRemoveNode(node->boardIndex, node, true);
    error_ = 0;
    return true;
}

void SkipListExManager::completeRemoveNode(int index, SkipListExNode* node, bool toPool) {
    if (!node) {
        LOG(0, 0x281, L"[%s], completeRemoveNode; removing-node is null", L"skiplist", L"SkipListExManager::Handle");
        error_ = 1;
        return;
    }
    if (index < 0 || index >= static_cast<int>(lists_.size())) {
        error_ = 3;
        return;
    }
    lists_[0]->RemoveNode(node);
    if (index != 0) lists_[index]->RemoveNode(node);
    if (toPool && pool_) pool_->Deallocate(node);
}

bool SkipListExManager::Update(const RankingKey& oldKey, const RankingKey& newKey, u32* rank) {
    u32 ranks[2] = {0, 0};
    int index = 0;
    if (!IsInitialized()) {
        error_ = 2;
        return false;
    }
    SkipListExNode* node = lists_[0]->Search(oldKey, &ranks[0]);
    if (!node) {
        error_ = lists_[0]->error() ? lists_[0]->error() : 3;
        return false;
    }
    index = node->boardIndex;
    if (index < 0 || index > config_.maxIndex) { error_ = 3; return false; }
    completeRemoveNode(index, node, false);   // keep the node object
    node->key = newKey;
    node->insertError = 0;
    bool ok = InsertNodeAtIndex(0, node, &ranks[0]);
    if (ok && index != 0) ok = InsertNodeAtIndex(index, node, &ranks[1]);
    if (!ok) {
        if (index != 0 && ranks[1] > 0) lists_[index]->RemoveNode(node);
        if (ranks[0] > 0) lists_[0]->RemoveNode(node);
        pool_->Deallocate(node);
        if (rank) *rank = 0;
        return false;
    }
    if (ranks[0] == 0 && ranks[1] == 0) pool_->Deallocate(node);
    error_ = 0;
    if (rank) rank[0] = ranks[0];
    if (rank && index != 0) rank[1] = ranks[1];
    return true;
}

bool SkipListExManager::Search(const RankingKey& key, u32* rank) {
    if (!IsInitialized()) { error_ = 2; return false; }
    u32 r0 = 0, r1 = 0;
    SkipListExNode* node = lists_[0]->Search(key, &r0);
    if (!node) {
        LOG(0, 0x141, L"[%s], Search; SearchNode failed, key:0x%016I64X %016I64X %016I64X",
            L"skiplist", L"SkipListExManager::Handle", (u64)key.v[0], (u64)key.v[1], (u64)key.v[2]);
        error_ = lists_[0]->error() ? lists_[0]->error() : 3;
        if (rank) *rank = 0;
        return false;
    }
    const int index = node->boardIndex;
    if (index > 0 && index <= config_.maxIndex) {
        u32 r = 0;
        if (!lists_[index]->Search(key, &r)) {
            error_ = lists_[index]->error();
            if (rank) *rank = 0;
            return false;
        }
        r1 = r;
    } else {
        r1 = r0;
    }
    if (rank) { rank[0] = r0; rank[1] = r1; }
    error_ = 0;
    return true;
}

bool SkipListExManager::LookUp(int index, u32 startRank, int count, RankingNodeInfo* out, int* readCount) {
    if (!IsInitialized()) {
        LOG(0, 0x156, L"[%s], LookUp; not initialized", L"skiplist", L"SkipListExManager::Handle");
        error_ = 2;
        if (readCount) *readCount = 0;
        return false;
    }
    if (index < 0 || index > config_.maxIndex || startRank < 1 || count < 1 || !out || !readCount) {
        LOG(0, 0x15d, L"[%s], LookUp; input is not valid, skip-list-index:%d, start-rank:%d, count:%d, error-code:%d",
            L"skiplist", L"SkipListExManager::Handle", index, (int)startRank, count, 3);
        error_ = 3;
        *readCount = 0;
        return false;
    }
    *readCount = lists_[index]->LookUp(startRank, count, out);
    if (*readCount == 0) {
        LOG(0, 0x16b, L"[%s], LookUp; ranker is not found, skip-list-index:%d, start-rank:%d",
            L"skiplist", L"SkipListExManager::Handle", index, (int)startRank);
    }
    error_ = 0;
    return true;
}

int SkipListExManager::LookUpSize(int index) const {
    if (index < 0 || index >= static_cast<int>(lists_.size()) || !lists_[index]) {
        LOG(0, 0x1ce, L"[%s], GetSize; skip-list-ex is null", L"skiplist", L"SkipListExManager::Handle");
        return 0;
    }
    return lists_[index]->Size();
}

} // namespace ranking
