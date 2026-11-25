// tests/test_rankingcore.cpp - deterministic model-based tests for the ranking skip list.
#include "../RankingDaemon/src/Ranking/SkipListEx.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <random>
#include <vector>

using namespace ranking;

namespace {

typedef std::array<u64, 3> Key;

struct Entry {
    int value;
    int index;
};

// sub_23820 walks past A > B and stops at A <= B, so rank 1 is the largest key.
struct KeyDesc {
    bool operator()(const Key& a, const Key& b) const {
        return a[0] > b[0] || (a[0] == b[0] &&
               (a[1] > b[1] || (a[1] == b[1] && a[2] > b[2])));
    }
};

typedef std::map<Key, Entry, KeyDesc> KeyMap;

int g_failures = 0;

void Check(bool condition, const char* what, int step = -1) {
    if (condition) return;
    ++g_failures;
    if (step >= 0) printf("FAIL step %d: %s\n", step, what);
    else printf("FAIL: %s\n", what);
}

void CheckRank(bool ok, u32 got, u32 expected, const char* what, int step = -1) {
    if (ok && got == expected) return;
    ++g_failures;
    if (step >= 0) {
        printf("FAIL step %d: %s (ok=%d got=%u expected=%u)\n",
               step, what, ok ? 1 : 0, got, expected);
    } else {
        printf("FAIL: %s (ok=%d got=%u expected=%u)\n",
               what, ok ? 1 : 0, got, expected);
    }
}

Key MakeKey(const RankingKey& key) {
    return Key{{key.v[0], key.v[1], key.v[2]}};
}

RankingKey MakeRankingKey(const Key& key) {
    RankingKey result;
    result.v[0] = key[0];
    result.v[1] = key[1];
    result.v[2] = key[2];
    return result;
}

void* ValuePtr(int value) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(value));
}

u32 RankOf(const KeyMap& model, const Key& key) {
    u32 rank = 1;
    for (KeyMap::const_iterator it = model.begin(); it != model.end(); ++it, ++rank) {
        if (it->first == key) return rank;
    }
    return 0;
}

Key FreshKey(std::mt19937_64& rng, const KeyMap& global) {
    Key key;
    do {
        key = Key{{rng(), rng(), rng()}};
    } while (global.find(key) != global.end());
    return key;
}

Key ExistingKey(std::mt19937_64& rng, const KeyMap& model, const KeyMap& global) {
    if (model.empty()) return FreshKey(rng, global);
    const size_t offset = static_cast<size_t>(rng() % model.size());
    KeyMap::const_iterator it = model.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(offset));
    return it->first;
}

void VerifyList(SkipListExManager& manager, int index, const KeyMap& model, int step) {
    Check(manager.LookUpSize(index) == static_cast<int>(model.size()),
          "list size matches std::map", step);
    const int count = static_cast<int>(model.size());
    std::vector<RankingNodeInfo> out(count > 0 ? count : 1);
    int written = -1;
    const bool ok = manager.LookUp(index, 1, count > 0 ? count : 1, &out[0], &written);
    Check(ok, "LookUp succeeds", step);
    Check(written == count, "LookUp count matches std::map", step);
    if (written != count) return;
    int position = 0;
    for (KeyMap::const_iterator it = model.begin(); it != model.end(); ++it, ++position) {
        Check(MakeKey(out[position].key) == it->first, "LookUp key order matches std::map", step);
        Check(reinterpret_cast<uintptr_t>(out[position].value) ==
              static_cast<uintptr_t>(it->second.value), "LookUp value matches std::map", step);
        if (g_failures > 20) return;
    }
}

void TestSkipListModel() {
    SkipListConfig config;
    config.maxLevel = 15;
    config.prob = 36;
    config.maxNodeCount = 10000;
    config.maxIndex = 2;

    SkipListExManager manager;
    Check(manager.Init(config), "SkipListExManager::Init");

    KeyMap reference[3];
    std::mt19937_64 rng(0x52414E4B494E47ULL);
    srand(12345);

    for (int step = 0; step < 20000; ++step) {
        const int op = static_cast<int>(rng() % 12);
        const int index = static_cast<int>(rng() % 3);
        Key key = FreshKey(rng, reference[0]);
        u32 ranks[2] = {999, 999};

        if (op <= 2) {
            const Entry entry = {step + 1, index};
            const bool ok = manager.Insert(MakeRankingKey(key), ValuePtr(entry.value), index, ranks);
            Check(ok, "fresh Insert succeeds", step);
            reference[0][key] = entry;
            if (index != 0) reference[index][key] = entry;
            CheckRank(ok, ranks[0], RankOf(reference[0], key), "Insert global rank", step);
            if (index != 0) {
                CheckRank(ok, ranks[1], RankOf(reference[index], key), "Insert job rank", step);
            }
        } else if (op == 3) {
            const Key duplicate = ExistingKey(rng, reference[0], reference[0]);
            const bool existed = reference[0].find(duplicate) != reference[0].end();
            const bool ok = manager.Insert(MakeRankingKey(duplicate), ValuePtr(step + 1), index, ranks);
            Check(ok == !existed, "duplicate Insert result matches model", step);
            if (existed) Check(manager.error() == 4, "duplicate Insert error is 4", step);
            if (!existed) {
                const Entry entry = {step + 1, index};
                reference[0][duplicate] = entry;
                if (index != 0) reference[index][duplicate] = entry;
                CheckRank(ok, ranks[0], RankOf(reference[0], duplicate), "Insert global rank", step);
                if (index != 0) {
                    CheckRank(ok, ranks[1], RankOf(reference[index], duplicate),
                              "Insert job rank", step);
                }
            }
        } else if (op <= 6) {
            key = ExistingKey(rng, reference[0], reference[0]);
            const KeyMap::const_iterator found = reference[0].find(key);
            const bool existed = found != reference[0].end();
            const bool ok = manager.Search(MakeRankingKey(key), ranks);
            Check(ok == existed, "Search result matches model", step);
            if (existed) {
                const Entry& entry = found->second;
                CheckRank(ok, ranks[0], RankOf(reference[0], key), "Search global rank", step);
                const u32 jobRank = entry.index == 0 ? RankOf(reference[0], key)
                                                     : RankOf(reference[entry.index], key);
                CheckRank(ok, ranks[1], jobRank, "Search job rank", step);
            }
        } else if (op <= 8) {
            key = ExistingKey(rng, reference[0], reference[0]);
            const KeyMap::const_iterator found = reference[0].find(key);
            const bool existed = found != reference[0].end();
            const bool ok = manager.Remove(MakeRankingKey(key));
            Check(ok == existed, "Remove result matches model", step);
            if (existed) {
                const Entry entry = found->second;
                reference[0].erase(found);
                if (entry.index != 0) reference[entry.index].erase(key);
            }
        } else if (op == 9) {
            const Key oldKey = ExistingKey(rng, reference[0], reference[0]);
            KeyMap::const_iterator found = reference[0].find(oldKey);
            if (found != reference[0].end()) {
                key = FreshKey(rng, reference[0]);
                const Entry entry = found->second;
                const bool ok = manager.Update(MakeRankingKey(oldKey), MakeRankingKey(key), ranks);
                Check(ok, "Update succeeds", step);
                reference[0].erase(found);
                reference[0][key] = entry;
                if (entry.index != 0) {
                    reference[entry.index].erase(oldKey);
                    reference[entry.index][key] = entry;
                }
                CheckRank(ok, ranks[0], RankOf(reference[0], key), "Update global rank", step);
                if (entry.index != 0) {
                    CheckRank(ok, ranks[1], RankOf(reference[entry.index], key),
                              "Update job rank", step);
                }
            }
        } else {
            const int listIndex = static_cast<int>(rng() % 3);
            const int size = static_cast<int>(reference[listIndex].size());
            const u32 start = 1 + static_cast<u32>(rng() % 10);
            const int count = 1 + static_cast<int>(rng() % 8);
            std::vector<RankingNodeInfo> out(count);
            int written = -1;
            const bool ok = manager.LookUp(listIndex, start, count, &out[0], &written);
            Check(ok, "random LookUp succeeds", step);
            int expectedWritten = 0;
            u32 expectedRank = 1;
            for (KeyMap::const_iterator it = reference[listIndex].begin();
                 it != reference[listIndex].end(); ++it, ++expectedRank) {
                if (expectedRank < start) continue;
                if (expectedWritten >= count) break;
                Check(MakeKey(out[expectedWritten].key) == it->first,
                      "random LookUp key matches model", step);
                Check(reinterpret_cast<uintptr_t>(out[expectedWritten].value) ==
                      static_cast<uintptr_t>(it->second.value),
                      "random LookUp value matches model", step);
                ++expectedWritten;
            }
            Check(written == expectedWritten, "random LookUp count matches model", step);
        }

        for (int listIndex = 0; listIndex < 3; ++listIndex) {
            Check(manager.LookUpSize(listIndex) == static_cast<int>(reference[listIndex].size()),
                  "size matches model after operation", step);
        }
        if ((step + 1) % 500 == 0) {
            for (int listIndex = 0; listIndex < 3; ++listIndex) {
                VerifyList(manager, listIndex, reference[listIndex], step);
            }
        }
        if (g_failures > 20) return;
    }

    for (int listIndex = 0; listIndex < 3; ++listIndex) {
        VerifyList(manager, listIndex, reference[listIndex], 20000);
    }
}

void TestFullBoardEviction() {
    SkipListConfig config;
    config.maxLevel = 0;
    config.prob = 0;
    config.maxNodeCount = 100;
    config.maxIndex = 1;

    SkipListExManager manager;
    Check(manager.Init(config), "full-board Init");
    KeyMap model;
    for (int i = 0; i < 100; ++i) {
        const Key key = Key{{static_cast<u64>(1000 + i), 7, static_cast<u64>(10 + i)}};
        const Entry entry = {i + 1, 0};
        u32 ranks[2] = {999, 999};
        Check(manager.Insert(MakeRankingKey(key), ValuePtr(entry.value), 0, ranks),
              "full-board fill Insert");
        model[key] = entry;
    }

    const Key worse[3] = {
        Key{{5, 0, 0}},
        Key{{1000, 6, ~u64(0)}},
        Key{{1000, 7, 9}}
    };
    for (int i = 0; i < 3; ++i) {
        u32 ranks[2] = {999, 999};
        Check(manager.Insert(MakeRankingKey(worse[i]), ValuePtr(9000 + i), 0, ranks),
              "full-board worse key succeeds without insertion");
        Check(ranks[0] == 0, "full-board worse key rank is 0");
        Check(manager.LookUpSize(0) == 100, "full-board worse key keeps size");
    }

    // Only new > tail evicts. An equal tail key follows the normal duplicate-key path.
    const Key oldTail = model.rbegin()->first;
    const Entry oldEntry = model[oldTail];
    u32 ranks[2] = {999, 999};
    Check(!manager.Insert(MakeRankingKey(oldTail), ValuePtr(8001), 0, ranks),
          "full-board equal tail is duplicate");
    Check(manager.error() == 4, "full-board equal tail duplicate error is 4");
    Check(ranks[0] == 0, "full-board equal tail rank is 0");
    Check(manager.LookUpSize(0) == 100, "full-board equal tail keeps size");
    RankingNodeInfo out[1];
    int written = 0;
    Check(manager.LookUp(0, 100, 1, out, &written) && written == 1,
          "full-board equal tail LookUp");
    Check(reinterpret_cast<uintptr_t>(out[0].value) == static_cast<uintptr_t>(oldEntry.value),
          "full-board equal tail value unchanged");

    const Key bigger[3] = {
        Key{{1000, 8, 0}},
        Key{{1000, 8, 1}},
        Key{{1001, 0, 0}}
    };
    for (int i = 0; i < 3; ++i) {
        const Key evicted = model.rbegin()->first;
        const Entry entry = {8100 + i, 0};
        u32 result[2] = {999, 999};
        Check(manager.Insert(MakeRankingKey(bigger[i]), ValuePtr(entry.value), 0, result),
              "full-board better/equal-tail component evicts");
        CheckRank(true, result[0], 100, "full-board eviction rank");
        model.erase(evicted);
        model[bigger[i]] = entry;
        u32 ignored = 0;
        Check(!manager.Search(MakeRankingKey(evicted), &ignored),
              "full-board evicted tail is absent");
        Check(manager.LookUpSize(0) == 100, "full-board eviction keeps size");
    }

    VerifyList(manager, 0, model, -1);
}

} // namespace

int main() {
    TestSkipListModel();
    if (g_failures == 0) TestFullBoardEviction();
    if (g_failures == 0) printf("PASS\n");
    else printf("%d FAILURES\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
