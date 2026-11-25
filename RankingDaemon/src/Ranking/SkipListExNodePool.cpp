// Ranking - skip list node pool (original: SkipListExNodePool.cpp, sub_26EE0 / sub_27DA0 / sub_282C0).
#include "SkipListExImpl.h"

SOURCE_FILE("SkipListExNodePool.cpp");

namespace ranking {

SkipListExNodePool::SkipListExNodePool() : impl_(NULL) {
    config_.maxLevel = 0;
    config_.prob = 0;
    config_.maxNodeCount = 0;
    config_.maxIndex = 0;
    impl_ = new Impl();
}

SkipListExNodePool::~SkipListExNodePool() {
    if (impl_) {
        for (int lvl = 0; lvl <= 15; ++lvl) {
            SkipListExNode* n = impl_->freeLists[lvl];
            while (n) {
                SkipListExNode* next = n->GetFwd(0, 0);
                delete n;               // pool nodes are never handed to RefCntObject
                n = next;
            }
        }
        delete impl_;
        impl_ = NULL;
    }
}

bool SkipListExNodePool::Init(const SkipListConfig& config) {
    config_ = config;
    if (config_.maxLevel > 15 || config_.prob < 0 || config_.prob > 100 ||
        config_.maxNodeCount < 1 || config_.maxIndex < 1 || config_.maxIndex > 10) {
        LOG(0, 0x35, L"[%s], Init; constructor input parameters are not valid, max-level:%d, prob:%d, max-node-count:%d, max-index:%d",
            L"skiplist", L"SkipListExNodePool::Handle", (int)config_.maxLevel, config_.prob, config_.maxNodeCount, config_.maxIndex);
        return false;
    }
    // Geometric level distribution, multiplied by the number of boards the node belongs to.
    int count = static_cast<int>((static_cast<i64>(config_.maxNodeCount) * (100 - config_.prob)) / 100);
    for (int lvl = 0; lvl <= 15; ++lvl) {
        if (lvl > 0) count = static_cast<int>((static_cast<i64>(count) * config_.prob) / 100);
        impl_->levelCounts[lvl] = count * (config_.maxIndex + 1);
        impl_->allocated[lvl] = 0;
        impl_->freeCount[lvl] = 0;
        impl_->freeLists[lvl] = NULL;
    }
    for (int lvl = 0; lvl <= 15; ++lvl) {
        for (int i = 0; i < impl_->levelCounts[lvl]; ++i) {
            SkipListExNode* node = new SkipListExNode();
            if (!node) {
                LOG(0, 0x66 + lvl, L"[%s], Init; memory allocation failed, level:%d", L"skiplist", L"SkipListExNodePool::Handle", lvl);
                return false;
            }
            node->level = static_cast<u8>(lvl);
            node->links[0] = node->links[1] = lvl + 1;
            node->impl_->resize(lvl);
            node->SetFwd(0, 0, impl_->freeLists[lvl]);
            impl_->freeLists[lvl] = node;
            ++impl_->allocated[lvl];
            ++impl_->freeCount[lvl];
        }
    }
    return true;
}

SkipListExNode* SkipListExNodePool::AllocNode(u8 level) {
    if (level > 15) {
        LOG(0, 0x87, L"[%s], AllocNode; invalid level, level:%d, max-level:%d",
            L"skiplist", L"SkipListExNodePool::Handle", (int)level, (int)config_.maxLevel);
        return NULL;
    }
    SkipListExNode* node = impl_->freeLists[level];
    if (node) {
        impl_->freeLists[level] = node->GetFwd(0, 0);
        --impl_->freeCount[level];
        node->SetFwd(0, 0, NULL);
        return node;
    }
    node = new SkipListExNode();
    if (!node) return NULL;
    node->level = level;
    node->links[0] = node->links[1] = level + 1;
    node->impl_->resize(level);
    ++impl_->allocated[level];
    return node;
}

bool SkipListExNodePool::Deallocate(SkipListExNode* node) {
    if (!node) {
        LOG(0, 0xf2, L"[%s], Deallocate; deallocatingNode is NULL", L"skiplist", L"SkipListExNodePool::Handle");
        return false;
    }
    if (node->level > 15) {
        LOG(0, 0x104, L"[%s], Deallocate; invalid level, level:%d", L"skiplist", L"SkipListExNodePool::Handle", (int)node->level);
        return false;
    }
    node->key = RankingKey();
    node->value = NULL;
    node->currentListLevel = 0;
    node->listSize_[0] = node->listSize_[1] = 0;
    node->listTail_[0] = node->listTail_[1] = NULL;
    for (int type = 0; type < 2; ++type) {
        for (int t = 0; t <= node->level; ++t) {
            node->SetSpan(type, t, 0);
            node->SetFwd(type, t, NULL);
            node->SetBwd(type, t, NULL);
        }
    }
    node->SetFwd(0, 0, impl_->freeLists[node->level]);
    impl_->freeLists[node->level] = node;
    ++impl_->freeCount[node->level];
    return true;
}

} // namespace ranking
