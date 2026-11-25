// Ranking - skip list node (original: SkipListExNode.cpp, sub_23820 / sub_24820 / sub_24A90 and
// the guarded slot accessors sub_26350..sub_26650).
#include "SkipListExImpl.h"

SOURCE_FILE("SkipListExNode.cpp");

namespace ranking {

SkipListExNode::SkipListExNode() : level(0), value(NULL), boardIndex(0), impl_(NULL),
                                   currentListLevel(0), insertError(0) {
    links[0] = links[1] = 1;
    listSize_[0] = listSize_[1] = 0;
    listTail_[0] = listTail_[1] = NULL;
    impl_ = new Impl(level);
}

SkipListExNode::~SkipListExNode() {
    delete impl_;
    impl_ = NULL;
}

u32 SkipListExNode::GetSpan(int type, int level_) const {
    if (type < 0 || type >= 2) {
        LOG(0, 0x39, L"[%s], GetSpan; skip-list-type is out of bound, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return 0;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x3f, L"[%s], GetSpan: invalid level, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return 0;
    }
    return impl_->span[impl_->slot(type, level_)];
}

void SkipListExNode::SetSpan(int type, int level_, u32 span) {
    if (type < 0 || type >= 2) {
        LOG(0, 0x4a, L"[%s], SetSpan; skip-list-type is out of bound, skip-list-type:%d, level:%d, span:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_, (int)span);
        return;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x50, L"[%s], SetSpan; invalid level, skip-list-type:%d, level:%d, span:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_, (int)span);
        return;
    }
    impl_->span[impl_->slot(type, level_)] = span;
}

SkipListExNode* SkipListExNode::GetFwd(int type, int level_) const {
    if (type < 0 || type >= 2) {
        LOG(0, 99, L"[%s], GetFwdNode; skip-list-type is out of bound, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return NULL;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x69, L"[%s], GetFwdNode: invalid level, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return NULL;
    }
    return impl_->fwd[impl_->slot(type, level_)];
}

void SkipListExNode::SetFwd(int type, int level_, SkipListExNode* node) {
    if (type < 0 || type >= 2) {
        LOG(0, 0x74, L"[%s], SetFwdNode; skip-list-type is out of bound, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x7a, L"[%s], SetFwdNode; invalid level, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return;
    }
    impl_->fwd[impl_->slot(type, level_)] = node;
}

SkipListExNode* SkipListExNode::GetBwd(int type, int level_) const {
    if (type < 0 || type >= 2) {
        LOG(0, 0x87, L"[%s], GetBwdNode; skip-list-type is out of bound, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return NULL;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x8d, L"[%s], GetBwdNode: invalid level, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return NULL;
    }
    return impl_->bwd[impl_->slot(type, level_)];
}

void SkipListExNode::SetBwd(int type, int level_, SkipListExNode* node) {
    if (type < 0 || type >= 2) {
        LOG(0, 0x98, L"[%s], SetBwdNode; skip-list-type is out of bound, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return;
    }
    if (level_ < 0 || level_ > level) {
        LOG(0, 0x9e, L"[%s], SetBwdNode; invalid level, skip-list-type:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", type, level_);
        return;
    }
    impl_->bwd[impl_->slot(type, level_)] = node;
}

// sub_23820: splice `this` into the list headed by `head` (family `type`).
// The rank (1-based position) is written to *rank. The duplicated-key check is the original's
// error 4; callers keep the node out of the pool in that case.
bool SkipListExNode::InsertNode(int type, SkipListExNode* head, u32* rank) {
    insertError = 1;
    if (!head || !rank) {
        if (rank) *rank = 0;
        return false;
    }
    // `this` was the list object in the original; the list index lives on every node.
    const int listIndex = head->boardIndex;
    if (listIndex != 0 && boardIndex != listIndex) {
        LOG(0, 0x69, L"[%s], InsertNode; inserting node does not belong to this skip-list, skip-list-index:%d, node-index:%d",
            L"skiplist", L"SkipListExNode::Handle", listIndex, boardIndex);
        *rank = 0;
        insertError = 3;
        return false;
    }
    if (level < 0 || level > 15) {
        LOG(0, 0x8b, L"[%s], InsertNode; level is out of bound, skip-list-index:%d, level:%d",
            L"skiplist", L"SkipListExNode::Handle", listIndex, (int)level);
        *rank = 0;
        return false;
    }

    SkipListExNode* pred[16];
    u32 savedSpan[16];
    const int top = head->level;
    for (int t = 0; t < 16; ++t) { pred[t] = head; savedSpan[t] = 0; }

    // Walk each level from the top down. savedSpan[t] counts the nodes skipped at levels >= t;
    // savedSpan[0] is the total number of nodes before the insertion point.
    for (int t = top; t >= 0; --t) {
        if (t < top) savedSpan[t] = savedSpan[t + 1];
        SkipListExNode* cur = head;
        for (;;) {
            SkipListExNode* next = cur->GetFwd(type, t);
            if (!next || KeyLE(next->key, key)) break;  // descending list: stop at first key <= ours
            savedSpan[t] += cur->GetSpan(type, t);
            cur = next;
        }
        pred[t] = cur;
    }
    // The 1-based rank is the number of nodes that sort before the new key. Counting the
    // level-0 links directly is exact; the original derived this from span[] accumulators,
    // which are only ever read by FindRankerBySpan (we keep them consistent enough for that).
    u32 sum = 0;
    for (SkipListExNode* n = head->GetFwd(type, 0); n && KeyGreater(n->key, key);
         n = n->GetFwd(type, 0)) ++sum;

    // An exactly equal key is error 4 and is not inserted.
    SkipListExNode* succ = pred[0]->GetFwd(type, 0);
    if (succ && KeyEqual(succ->key, key)) {
        LOG(0, 0x81, L"[%s], InsertNode; key already exists, skip-list-index:%d, key:0x%016I64X %016I64X %016I64X",
            L"skiplist", L"SkipListExNode::Handle", listIndex, (u64)key.v[0], (u64)key.v[1], (u64)key.v[2]);
        *rank = 0;
        insertError = 4;
        return false;
    }

    // New top levels: the original initializes head.span to the current list size.
    for (int t = head->currentListLevel + 1; t <= level; ++t) {
        pred[t] = head;
        savedSpan[t] = 0;
        head->SetSpan(type, t, head->listSizeFor(type));
    }
    if (level > head->currentListLevel) head->currentListLevel = level;

    for (int t = level; t >= 0; --t) {
        SkipListExNode* p = pred[t];
        SkipListExNode* n = p->GetFwd(type, t);
        const u32 predSpan = p->GetSpan(type, t);
        SetFwd(type, t, n);
        p->SetFwd(type, t, this);
        SetBwd(type, t, p);
        if (n) n->SetBwd(type, t, this);
        SetSpan(type, t, savedSpan[t] - sum + predSpan);
        p->SetSpan(type, t, sum - savedSpan[t] + 1);
    }
    // Levels above the new node's level gain one node of span.
    for (int t = level + 1; t <= head->currentListLevel; ++t) {
        SkipListExNode* p = pred[t];
        p->SetSpan(type, t, p->GetSpan(type, t) + 1);
    }
    if (!GetFwd(type, 0)) head->listTailFor(type) = this;
    head->listSizeFor(type) += 1;
    insertError = 0;
    *rank = sum + 1;
    return true;
}

// sub_24820: predecessor search on one list family; returns an exact 3-key match, *rank = position.
SkipListExNode* SkipListExNode::SearchNode(int type, SkipListExNode* head, const RankingKey& key,
                                           u32* rank) const {
    if (!head || !rank) { if (rank) *rank = 0; return NULL; }
    *rank = 0;
    SkipListExNode* tail = head->listTailFor(type);
    if (tail && KeyGreater(tail->key, key)) return NULL;  // key sorts before the last (smallest) entry
    u32 skipped = 0;
    SkipListExNode* next = head->GetFwd(type, 0);
    for (; next && KeyGreater(next->key, key); next = next->GetFwd(type, 0)) ++skipped;
    if (next && KeyEqual(next->key, key)) {
        *rank = skipped + 1;
        return next;
    }
    return NULL;
}

// sub_24A90: rank walk using span[] from `from` (normally the head node).
SkipListExNode* SkipListExNode::FindRankerBySpan(int type, SkipListExNode* from, u32 rank) {
    if (!from || rank == 0) return NULL;
    u32 skipped = 0;
    SkipListExNode* cur = from;
    for (int t = from->level; t >= 0; --t) {
        for (;;) {
            SkipListExNode* next = cur->GetFwd(type, t);
            if (!next) break;
            u32 span = cur->GetSpan(type, t);
            if (rank <= skipped + span) break;
            skipped += span;
            cur = next;
        }
    }
    if (rank != skipped + 1) return NULL;
    return cur->GetFwd(type, 0);
}

} // namespace ranking
