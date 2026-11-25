// Datareader - keyed table of reward-group records (original: AssociativeTable.cpp).
// The daemon only uses the reward-group table (slot 0x70 = FindByKey) and the iterator used once by
// the post-load fix-up (FixupRewardGroups, sub_03280).
#pragma once
#include <map>
#include <vector>

#include "../Ranking/DataManager.h"

namespace ranking {
namespace datareader {

// The in-memory record is the 0x158-byte RankingRewardGroup plus the 20 owned reward-data strings.
struct RewardGroupRecord {
    RankingRewardGroup group;              // key, top[20], bottom[20], count
    wchar_t* data[20];                     // +0xB0: owned wide strings, reward-data-1..20
    int dataCount;                         // +0x151

    RewardGroupRecord();
    ~RewardGroupRecord();
private:
    RewardGroupRecord(const RewardGroupRecord&);
    RewardGroupRecord& operator=(const RewardGroupRecord&);
};

class AssociativeTable {
public:
    AssociativeTable();
    ~AssociativeTable();

    // Takes ownership of `record`. Duplicate keys: the incoming record wins (the live file has no
    // duplicates; UNVERIFIED: the DLL's merge order for several matching files).
    bool Insert(RewardGroupRecord* record);
    const RewardGroupRecord* FindByKey(u16 key) const;   // vtable slot 0x70 of the original
    // sub_03280: count tiers with 0 < top[i] <= bottom[i] for i = 0..19.
    void FixupRewardGroups();
    size_t size() const { return order_.size(); }
    const RewardGroupRecord* At(size_t index) const {
        return index < order_.size() ? order_[index] : NULL;
    }

private:
    AssociativeTable(const AssociativeTable&);
    AssociativeTable& operator=(const AssociativeTable&);
    std::vector<RewardGroupRecord*> order_;
    std::map<u16, RewardGroupRecord*> index_;
};

} // namespace datareader
} // namespace ranking
