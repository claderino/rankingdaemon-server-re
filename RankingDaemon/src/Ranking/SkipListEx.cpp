// Ranking - one skip list of one board index (original: SkipListEx.cpp, sub_23750 / sub_24080 /
// sub_24600 / sub_246E0 / sub_26090).
#include "SkipListExImpl.h"

SOURCE_FILE("SkipListEx.cpp");

namespace ranking {

SkipListEx::SkipListEx() : pool_(NULL), index_(0), type_(0), size_(0), currentLevel_(0),
                           head_(NULL), tail_(NULL), error_(0) {
}

SkipListEx::~SkipListEx() {
    // The head node belongs to the pool; the manager releases the pool separately.
    head_ = NULL;
    tail_ = NULL;
}

bool SkipListEx::Init(SkipListExNodePool* pool, int index) {
    if (!pool) { error_ = 1; return false; }
    pool_ = pool;
    index_ = index;
    type_ = (index != 0) ? 1 : 0;
    head_ = pool_->AllocNode(15);
    if (!head_) { error_ = 1; return false; }
    head_->level = 15;
    head_->links[0] = head_->links[1] = 16;
    head_->impl_->resize(15);
    head_->boardIndex = index;
    head_->currentListLevel = 0;
    head_->listSize_[0] = head_->listSize_[1] = 0;
    head_->listTail_[0] = head_->listTail_[1] = NULL;
    for (int type = 0; type < 2; ++type) {
        for (int t = 0; t <= 15; ++t) {
            head_->SetSpan(type, t, 0);
            head_->SetFwd(type, t, NULL);
            head_->SetBwd(type, t, NULL);
        }
    }
    size_ = 0;
    currentLevel_ = 0;
    tail_ = NULL;
    error_ = 0;
    return true;
}

SkipListExNode* SkipListEx::Tail() const {
    SkipListExNode* tail = head_ ? head_->listTailFor(type_) : NULL;
    if (tail && tail->GetFwd(type_, 0) != NULL) {
        // The original logs the three key words twice (a copy/paste bug); keep the format only.
        LOG(0, 0x163, L"[%s], GetTail; invalid tail node; fwd-node is not NULL, skip-list-index:%d, current-size:%d, key:0x%016I64X %016I64X %016I64X, value:0x%p, index : %d",
            L"skiplist", L"SkipListEx::Handle", index_, size_, (u64)tail->key.v[0], (u64)tail->key.v[1],
            (u64)tail->key.v[2], tail->value, tail->boardIndex);
        return NULL;
    }
    return tail;
}

SkipListExNode* SkipListEx::Insert(const RankingKey& key, void* value, int boardIndex, u32* rank) {
    if (!pool_ || !head_) { error_ = 1; if (rank) *rank = 0; return NULL; }
    int level = 0;
    for (;;) {
        const int roll = rand() % 100 + 1;
        if (pool_->config().prob < roll || static_cast<int>(pool_->config().maxLevel) <= level) break;
        ++level;
    }
    SkipListExNode* node = pool_->AllocNode(static_cast<u8>(level));
    if (!node) { error_ = 1; if (rank) *rank = 0; return NULL; }
    node->key = key;
    node->value = value;
    node->boardIndex = boardIndex;
    if (!LinkNode(node, rank)) {
        pool_->Deallocate(node);
        return NULL;
    }
    return node;
}

bool SkipListEx::LinkNode(SkipListExNode* node, u32* rank) {
    if (!head_ || !node || !rank) {
        LOG(0, 0x59, L"[%s], InsertNode; skiplist headnode is null; must initialize SkipListEx first, skip-list-index:%d, size:%d, current-level:%d",
            L"skiplist", L"SkipListEx::Handle", index_, size_, currentLevel_);
        error_ = 1;
        *rank = 0;
        return false;
    }
    const bool ok = node->InsertNode(type_, head_, rank);
    size_ = head_->listSizeFor(type_);
    currentLevel_ = head_->currentListLevel;
    tail_ = head_->listTailFor(type_);
    error_ = ok ? 0 : node->insertError;
    return ok;
}

SkipListExNode* SkipListEx::Search(const RankingKey& key, u32* rank) {
    if (!head_) {
        LOG(0, 0x133, L"[%s], SearchNode; skiplist headnode is null; must initialize SkipListEx first, skip-list-index:%d, size:%d, current-level:%d",
            L"skiplist", L"SkipListEx::Handle", index_, size_, currentLevel_);
        error_ = 1;
        if (rank) *rank = 0;
        return NULL;
    }
    u32 ignored = 0;
    return head_->SearchNode(type_, head_, key, rank ? rank : &ignored);
}

SkipListExNode* SkipListEx::FindRanker(u32 rank) {
    if (rank < 1 || rank > static_cast<u32>(size_)) {
        LOG(0, rank < 1 ? 0x145 : 0x14c, L"[%s], FindRanker; invalid rank, rank:%d, current-list-size:%d",
            L"skiplist", L"SkipListEx::Handle", (int)rank, size_);
        error_ = 3;
        return NULL;
    }
    if (rank == static_cast<u32>(size_)) return Tail();
    // Walk the level-0 links: equivalent to the original's span walk from the outside, but it
    // cannot return a node that is no longer linked into this list.
    SkipListExNode* node = head_;
    for (u32 r = 0; r < rank && node; ++r) node = node->GetFwd(type_, 0);
    return node;
}

int SkipListEx::LookUp(u32 startRank, int count, RankingNodeInfo* out) {
    if (!out || count <= 0 || startRank < 1) return 0;
    SkipListExNode* node = FindRanker(startRank);
    int written = 0;
    while (node && written < count) {
        out[written].key = node->key;
        out[written].value = node->value;
        ++written;
        node = node->GetFwd(type_, 0);
    }
    return written;
}

bool SkipListEx::RemoveNode(SkipListExNode* node) {
    if (!head_) {
        LOG(0, 0xcc, L"[%s], RemoveNode; skiplist headnode is null; must initialize SkipListEx first, skip-list-index:%d",
            L"skiplist", L"SkipListEx::Handle", index_);
        error_ = 1;
        return false;
    }
    if (!node) {
        LOG(0, 0xd2, L"[%s], RemoveNode; removing node is null, skip-list-index:%d", L"skiplist", L"SkipListEx::Handle", index_);
        error_ = 1;
        return false;
    }
    if (node->level > currentLevel_) {
        LOG(0, 0xe7, L"[%s], RemoveNode; removing node leve is higher than skip-list current-level, skip-list-current-level:%d, level:%d",
            L"skiplist", L"SkipListEx::Handle", currentLevel_, (int)node->level);
        error_ = 1;
        return false;
    }
    // Tail update (the original does this before unlinking).
    if (node == head_->listTailFor(type_)) {
        head_->listTailFor(type_) = (size_ == 1) ? NULL : node->GetBwd(type_, 0);
    }
    for (int t = node->level; t >= 0; --t) {
        SkipListExNode* prev = node->GetBwd(type_, t);
        if (!prev) {
            LOG(0, 0x101, L"[%s], RemoveNode; removing node has null prev-node, skip-list-index:%d, level:%d",
                L"skiplist", L"SkipListEx::Handle", index_, t);
            error_ = 1;
            return false;
        }
        SkipListExNode* next = node->GetFwd(type_, t);
        const u32 span = node->GetSpan(type_, t);
        prev->SetSpan(type_, t, prev->GetSpan(type_, t) + span - 1);
        prev->SetFwd(type_, t, next);
        if (next) next->SetBwd(type_, t, prev);
        node->SetSpan(type_, t, 0);
        node->SetFwd(type_, t, NULL);
        node->SetBwd(type_, t, NULL);
    }
    // Levels the node did not reach had their spans incremented by InsertNode.
    for (int t = currentLevel_; t > node->level; --t) {
        SkipListExNode* cur = head_;
        for (;;) {
            SkipListExNode* next = cur->GetFwd(type_, t);
            if (!next) break;
            if (KeyLE(next->key, node->key)) break;
            cur = next;
        }
        cur->SetSpan(type_, t, cur->GetSpan(type_, t) - 1);
    }
    while (currentLevel_ > 0 && head_->GetFwd(type_, currentLevel_) == NULL) {
        head_->SetSpan(type_, currentLevel_, 0);
        --currentLevel_;
    }
    head_->currentListLevel = currentLevel_;
    size_ = head_->listSizeFor(type_) - 1;
    head_->listSizeFor(type_) = size_;
    tail_ = head_->listTailFor(type_);
    error_ = 0;
    return true;
}

} // namespace ranking
