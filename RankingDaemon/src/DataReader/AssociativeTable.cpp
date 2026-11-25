// datareader - keyed table of reward-group records (original: AssociativeTable.cpp, sub_57EB0 /
// sub_57F70 / sub_03280 fix-up).
#include "AssociativeTable.h"

SOURCE_FILE("AssociativeTable.cpp");

namespace ranking {
namespace datareader {

RewardGroupRecord::RewardGroupRecord() : dataCount(0) {
    memset(&group, 0, sizeof(group));
    memset(data, 0, sizeof(data));
}

RewardGroupRecord::~RewardGroupRecord() {
    for (int i = 0; i < 20; ++i) delete[] data[i];
}

AssociativeTable::AssociativeTable() {}
AssociativeTable::~AssociativeTable() {
    for (size_t i = 0; i < order_.size(); ++i) delete order_[i];
}

bool AssociativeTable::Insert(RewardGroupRecord* record) {
    if (!record) return false;
    std::map<u16, RewardGroupRecord*>::iterator it = index_.find(record->group.rewardGroupId);
    if (it != index_.end()) {
        it->second = record;   // later file wins (UNVERIFIED: merge order in the original DLL)
    } else {
        index_[record->group.rewardGroupId] = record;
    }
    order_.push_back(record);
    return true;
}

const RewardGroupRecord* AssociativeTable::FindByKey(u16 key) const {
    std::map<u16, RewardGroupRecord*>::const_iterator it = index_.find(key);
    return (it == index_.end()) ? NULL : it->second;
}

void AssociativeTable::FixupRewardGroups() {
    for (size_t i = 0; i < order_.size(); ++i) {
        RewardGroupRecord* record = order_[i];
        if (!record) continue;
        record->group.count = 0;
        for (int tier = 0; tier < 20; ++tier) {
            if (record->group.top[tier] > 0 && record->group.top[tier] <= record->group.bottom[tier])
                ++record->group.count;
        }
    }
}

} // namespace datareader
} // namespace ranking
