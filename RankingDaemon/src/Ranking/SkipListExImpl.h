// Private implementation details shared by the four SkipListEx*.cpp files.
// The original links the node and the list into one class; the frozen header splits them, so the
// list state that the original stored on "this" (head node) is kept in SkipListEx instead.
#pragma once
#include "SkipListEx.h"

namespace ranking {

// The compiled predicate is A0 < B0 || (A0 == B0 && (A1 < B1 || (A1 == B1 && A2 <= B2))),
// i.e. ascending lexicographic order with an inclusive last component (A <= B).
inline bool KeyLE(const RankingKey& a, const RankingKey& b) {
    return a.v[0] < b.v[0] || (a.v[0] == b.v[0] &&
           (a.v[1] < b.v[1] || (a.v[1] == b.v[1] && a.v[2] <= b.v[2])));
}
inline bool KeyGreater(const RankingKey& a, const RankingKey& b) {
    return a.v[0] > b.v[0] || (a.v[0] == b.v[0] &&
           (a.v[1] > b.v[1] || (a.v[1] == b.v[1] && a.v[2] > b.v[2])));
}
inline bool KeyLess(const RankingKey& a, const RankingKey& b) {
    return a.v[0] < b.v[0] || (a.v[0] == b.v[0] &&
           (a.v[1] < b.v[1] || (a.v[1] == b.v[1] && a.v[2] < b.v[2])));
}
inline bool KeyEqual(const RankingKey& a, const RankingKey& b) {
    return a.v[0] == b.v[0] && a.v[1] == b.v[1] && a.v[2] == b.v[2];
}

struct SkipListExNode::Impl {
    std::vector<u32> span;              // 2 * (level + 1) entries
    std::vector<SkipListExNode*> fwd;
    std::vector<SkipListExNode*> bwd;
    int levelCount;
    Impl() : levelCount(1) {}
    explicit Impl(int lvl) : levelCount(1) { resize(lvl); }
    void resize(int lvl) {
        levelCount = lvl + 1;
        size_t n = static_cast<size_t>(2) * static_cast<size_t>(levelCount);
        span.assign(n, 0);
        fwd.assign(n, NULL);
        bwd.assign(n, NULL);
    }
    size_t slot(int type, int level_) const {
        // Each family owns a disjoint [0, levelCount) range. The former
        // (level + 1) * type + level layout aliased type 0 / level 1 with
        // type 1 / level 0 on every node above level 0.
        return static_cast<size_t>(type) * static_cast<size_t>(levelCount) +
               static_cast<size_t>(level_);
    }
};

struct SkipListExNodePool::Impl {
    std::vector<int> levelCounts;                 // pre-allocated nodes per level
    std::vector<int> allocated;
    std::vector<int> freeCount;
    std::vector<SkipListExNode*> freeLists;       // 16 lists, one per level
    Impl() : levelCounts(16, 0), allocated(16, 0), freeCount(16, 0), freeLists(16, NULL) {}
};

} // namespace ranking
