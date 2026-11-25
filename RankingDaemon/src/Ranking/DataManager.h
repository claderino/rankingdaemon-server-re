// Ranking - static data of the ranking service (original: DataManager.cpp + the "datareader"
// library Program\library\datareader: IDataReader / ElReaderImpl / AssociativeTable).
//
// The daemon loads data-path\RankingRewardGroupData.xml:
//
//     <rankingrewardgroup version='0.6' ...>
//       <rankingreward count='...' rankingrewardgroup-bottom-1='..' rankingrewardgroup-top-1='..' .../>
//       ...
//     </rankingrewardgroup>
//
// through XmlReader_sv64.dll. A reward group says which rank range gets which reward
// ("rankingrewardgroup-bottom-N" / "rankingrewardgroup-top-N", N = 1..count).
#pragma once
#include "../BloodLib/BloodLib.h"
#include "RankingTypes.h"   // u8/u16/... aliases used by RankingRewardGroup

namespace ranking {

// One record of the "rankingrewardgroup" table (original 0x158 bytes).
struct RankingRewardGroup {
    u16 rewardGroupId;          // key
    int count;                  // +0x150 number of reward tiers
    int bottom[20];             // +0x60 rankingrewardgroup-bottom-N
    int top[20];                // +0x10 rankingrewardgroup-top-N
};

class DataManager : public blood::RefCntObject {
public:
    DataManager();
    virtual ~DataManager();

    static DataManager* Create();                            // sub_02CC0 InitInstance
    // sub_030B0: loads <dataPath>\RankingRewardGroupData.xml with XmlReader_sv64.dll and fixes
    // up the reward groups (sub_03280). False when a required table/attribute is missing.
    bool LoadData(const wchar_t* dataPath);
    // FindByKey of the reward group table; NULL if unknown.
    const RankingRewardGroup* FindRewardGroup(u16 rewardGroupId) const;
    // Interface version the datareader requires of its data ("data %s %d.%d" check).
    const wchar_t* DataVersion() const;

private:
    DataManager(const DataManager&);
    DataManager& operator=(const DataManager&);
    struct Impl;
    Impl* impl_;
};

} // namespace ranking
