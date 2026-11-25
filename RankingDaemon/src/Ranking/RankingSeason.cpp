// Ranking - seasons (original: RankingSeason.cpp, sub_1FBF0 .. sub_236D0).
#include <map>
#include <set>
#include <string>

#include "../BloodLib/Packet.h"
#include "../BloodLib/PacketUtil.h"
#include "RankingDB.h"
#include "RankingSeason.h"

SOURCE_FILE("RankingSeason.cpp");

namespace ranking {

namespace {

const wchar_t* const kTag = L"season-manager";

int MaxIndexForContents(u8 contents) {
    return (contents == 8) ? 2 : ((contents >= 1 && contents <= 9) ? 9 : 0);
}

void FormatTime(time_t t, wchar_t* out, size_t cap) {
    struct tm tmValue;
    _localtime64_s(&tmValue, &t);
    swprintf_s(out, cap, L"%04d-%02d-%02d %02d:%02d:%02d",
               tmValue.tm_year + 1900, tmValue.tm_mon + 1, tmValue.tm_mday,
               tmValue.tm_hour, tmValue.tm_min, tmValue.tm_sec);
}

void LogSeason(int level, int line, const wchar_t* func, const RankingSeasonInfo& s) {
    wchar_t start[64], end[64], expire[64], modified[64], registered[64];
    FormatTime(s.startTime, start, 64);
    FormatTime(s.endTime, end, 64);
    FormatTime(s.resultExpirationTime, expire, 64);
    FormatTime(s.seasonStateModificationTime, modified, 64);
    FormatTime(s.registrationTime, registered, 64);
    const wchar_t* text =
        L"[%s], %s; rankingSeasonNumber:%d, rankingSeasonName:%s, seasonContentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, rankingMinimumPrimaryScore:%I64d, seasonState:%d, startTime:%s, endTime:%s, resultExpirationTime:%s, seasonStateModificationTime:%s, registrationTime:%s";
    LOG(level, line, text, kTag, func, s.rankingSeasonNumber, s.rankingSeasonName,
        s.seasonContentsType, (int)s.seasonContentsScheduleNumber, s.playerType,
        s.rankingMinimumPrimaryScore, s.seasonState, start, end, expire, modified, registered);
}

} // namespace

struct RankingSeasonManager::Impl {
    std::map<int, RankingSeasonInfo*> activated;
    std::map<int, RankingSeasonInfo*> results;
    std::map<int, int> seasonIndex;             // original season+0x1c (set on insert order)
    int nextIndex;
    std::set<i64> taskTimes;
    Impl() : nextIndex(1) {}
    ~Impl() {
        for (std::map<int, RankingSeasonInfo*>::iterator it = activated.begin(); it != activated.end(); ++it) {
            for (size_t i = 0; i < it->second->schedules.size(); ++i) delete it->second->schedules[i];
            delete it->second;
        }
        for (std::map<int, RankingSeasonInfo*>::iterator it = results.begin(); it != results.end(); ++it) {
            for (size_t i = 0; i < it->second->schedules.size(); ++i) delete it->second->schedules[i];
            delete it->second;
        }
    }
};

RankingSeasonManager::RankingSeasonManager()
    : impl_(new Impl()), lastAccumulateTaskTime_(0), loadedTaskBoundary_(0) {
    InitializeCriticalSection(&lockActivated);
    InitializeCriticalSection(&lockResult);
}

RankingSeasonManager::~RankingSeasonManager() {
    delete impl_;
    impl_ = NULL;
    DeleteCriticalSection(&lockActivated);
    DeleteCriticalSection(&lockResult);
}

int RankingSeasonManager::AddActivatedSeason(const RankingSeasonInfo& info) {
    if (&info == NULL) return 2;
    static const wchar_t* func = L"RankingSeasonManager::AddActivatedSeason";
    RankingSeasonInfo* copy = new RankingSeasonInfo(info);
    if (!copy) {
        LOG(0, 0x5a, L"[%s], %s; failed to alloc RankingSeasonInfo", kTag, func);
        return 1;
    }
    copy->schedules.clear();
    EnterCriticalSection(&lockActivated);
    if (impl_->activated.find(info.rankingSeasonNumber) != impl_->activated.end()) {
        LOG(0, 0x82, L"[%s], %s; already exists", kTag, func);
        LogSeason(0, 0x82, func, *copy);
        LeaveCriticalSection(&lockActivated);
        delete copy;
        return 3;
    }
    impl_->activated[copy->rankingSeasonNumber] = copy;
    impl_->seasonIndex[copy->rankingSeasonNumber] = impl_->nextIndex++;
    LeaveCriticalSection(&lockActivated);
    LogSeason(1, 0x86, func, *copy);
    return 0;
}

int RankingSeasonManager::AddResultSeason(const RankingSeasonInfo& info) {
    if (&info == NULL) return 2;
    static const wchar_t* func = L"RankingSeasonManager::AddResultSeason";
    RankingSeasonInfo* copy = new RankingSeasonInfo(info);
    if (!copy) {
        LOG(0, 0xb6, L"[%s], %s; failed to alloc RankingSeasonInfo", kTag, func);
        return 1;
    }
    copy->schedules.clear();
    EnterCriticalSection(&lockResult);
    if (impl_->results.find(info.rankingSeasonNumber) != impl_->results.end()) {
        LOG(0, 0xb0, L"[%s], %s; already exists", kTag, func);
        LeaveCriticalSection(&lockResult);
        delete copy;
        return 3;
    }
    impl_->results[copy->rankingSeasonNumber] = copy;
    LeaveCriticalSection(&lockResult);
    return 0;
}

int RankingSeasonManager::AddResultSchedule(bool isActivated,
                                            const RankingSeasonResultScheduleInfo& schedule) {
    static const wchar_t* func = L"RankingSeasonManager::AddResultSchedule";
    RankingSeasonResultScheduleInfo* copy = new RankingSeasonResultScheduleInfo(schedule);
    if (!copy) {
        LOG(0, 0x109, L"[%s], %s; failed to alloc RankingSeasonResultScheduleInfo", kTag, func);
        return 1;
    }
    CRITICAL_SECTION& lock = isActivated ? lockActivated : lockResult;
    std::map<int, RankingSeasonInfo*>& table = isActivated ? impl_->activated : impl_->results;
    EnterCriticalSection(&lock);
    std::map<int, RankingSeasonInfo*>::iterator it = table.find(schedule.rankingSeasonNumber);
    if (it == table.end()) {
        LeaveCriticalSection(&lock);
        delete copy;
        return 1;
    }
    it->second->schedules.push_back(copy);
    wchar_t determine[64], expiration[64];
    FormatTime(copy->rankingResultDetermineTime, determine, 64);
    FormatTime(copy->rankingResultExpirationTime, expiration, 64);
    LOG(1, 0x137, L"[%s], %s; ok; isActivatedSeason:%d, rankingSeasonNumber:%d, rankingResultScheduleNumber:%d, scheduelName:%s, rankingResultRewardGroupId:%d, isFinalityResult:%s, rankingResultDetermineTime:%s, rankingResultExpirationTime:%s",
        kTag, func, isActivated ? 1 : 0, copy->rankingSeasonNumber,
        copy->rankingResultScheduleNumber, copy->scheduleName, copy->rankingResultRewardGroupId,
        copy->isFinalityResult ? L"true" : L"false", determine, expiration);
    LeaveCriticalSection(&lock);
    return 0;
}

bool RankingSeasonManager::FetchCurrentSeasonContentsList(blood::Packet* packet) {
    static const wchar_t* func = L"RankingSeasonManager::FetchCurrentSeasonContentsList";
    if (!packet) return false;
    blood::Packet_Init(packet);                 // the original clears the caller's packet
    blood::PacketBuffer* buffer = blood::PacketBuffer::Acquire();
    if (!buffer) return false;
    buffer->size = 2;
    buffer->next = NULL;
    packet->splitter = NULL;                    // plain packet
    packet->current = packet->first = packet->last = buffer;

    blood::PacketUtil util;
    util.SetFormat("hCcc;", 0);
    blood::Packet_ComposeAt(packet, &util, 1, 2);   // command 2
    util.BeginRepeat(packet);

    EnterCriticalSection(&lockActivated);
    for (std::map<int, RankingSeasonInfo*>::const_iterator it = impl_->activated.begin();
         it != impl_->activated.end(); ++it) {
        RankingSeasonInfo* season = it->second;
        if (!season) {
            CRASH(0x15c, L"== CRASH == [%s], %s; fail to fetch current season contents list; invalid activated season info, ",
                  kTag, func);
            continue;
        }
        const int contents = static_cast<int>(static_cast<u8>(season->seasonContentsScheduleNumber));
        const int listIndex = MaxIndexForContents(static_cast<u8>(contents));
        if (blood::Packet_GetFree(packet) < 2) {
            // Start a new plain buffer by hand, as the original does.
            blood::PacketBuffer* next = blood::PacketBuffer::Acquire();
            if (!next) { LeaveCriticalSection(&lockActivated); return false; }
            next->size = 2;
            next->next = NULL;
            packet->last->next = next;
            packet->last = next;
            packet->current = next;
        }
        if (blood::Packet_ComposeAt(packet, &util, 2, contents, listIndex) == 0) {
            LOG(0, 0x168, L"[%s], %s; packet compose fail, ", kTag, func);
            LeaveCriticalSection(&lockActivated);
            return false;
        }
        util.NextElement();
    }
    LeaveCriticalSection(&lockActivated);
    util.EndRepeat();
    return true;
}

bool RankingSeasonManager::ComposeSeasonsForHello(blood::Packet* packet) {
    static const wchar_t* func = L"RankingSeasonManager::ComposeSeasonsForHello";
    if (!packet) return false;
    const time_t now = _time64(NULL);
    blood::PacketComposer composer(2, "hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;");
    composer.NewBuffer();
    for (int pass = 0; pass < 2; ++pass) {
        std::map<int, RankingSeasonInfo*>& table =
            (pass == 0) ? impl_->activated : impl_->results;
        CRITICAL_SECTION& lock = (pass == 0) ? lockActivated : lockResult;
        composer.BeginRepeat();
        EnterCriticalSection(&lock);
        for (std::map<int, RankingSeasonInfo*>::const_iterator it = table.begin(); it != table.end(); ++it) {
            RankingSeasonInfo* season = it->second;
            if (!season) continue;
            // sub_21A30: pass 0 (activated) checks +0x120, pass 1 (result) checks +0x128.
            const time_t limit = (pass == 0) ? season->endTime : season->resultExpirationTime;
            if (now > limit) continue;
            composer.Compose(7, (i32)season->rankingSeasonNumber,
                (i32)(i16)season->seasonContentsScheduleNumber,
                (i32)season->seasonContentsType, (i32)(i16)season->playerType,
                (u64)season->startTime, (u64)season->endTime, (u64)season->resultExpirationTime);
            composer.BeginRepeat();
            for (size_t i = 0; i < season->schedules.size(); ++i) {
                RankingSeasonResultScheduleInfo* sched = season->schedules[i];
                if (!sched) continue;
                composer.Compose(6, (i32)sched->rankingSeasonNumber,
                    (i32)(i16)sched->rankingResultScheduleNumber,
                    (u64)sched->rankingResultDetermineTime,
                    (u64)sched->rankingResultExpirationTime,
                    (i32)(i16)sched->rankingResultRewardGroupId,
                    (u64)(u8)(sched->isFinalityResult ? 1 : 0));
                composer.util.NextElement();
            }
            composer.EndRepeat();
            composer.util.NextElement();
        }
        LeaveCriticalSection(&lock);
        composer.EndRepeat();
    }
    composer.Finalize();
    // Move the composed buffer chain into the caller's (plain) packet.
    blood::Packet_Release(packet);
    packet->splitter = NULL;
    packet->first = composer.packet.first;
    packet->last = composer.packet.last;
    packet->current = composer.packet.current;
    composer.packet.first = composer.packet.last = composer.packet.current = NULL;
    (void)func;
    return packet->first != NULL;
}

u16 RankingSeasonManager::GetRewardGroupId(u32 ranking) {
    u16 groupId = 0;
    const int idx = FindSeasonIndexByNumber(static_cast<short>(ranking));
    if (idx == 0) return 0;
    EnterCriticalSection(&lockActivated);
    RankingSeasonInfo* season = NULL;
    for (std::map<int, RankingSeasonInfo*>::const_iterator it = impl_->activated.begin();
         it != impl_->activated.end(); ++it) {
        std::map<int, int>::const_iterator ni = impl_->seasonIndex.find(it->first);
        if (ni != impl_->seasonIndex.end() && ni->second >= idx) { season = it->second; break; }
    }
    if (season) {
        const time_t now = _time64(NULL);
        for (size_t i = 0; i < season->schedules.size(); ++i) {
            RankingSeasonResultScheduleInfo* sched = season->schedules[i];
            // sub_21690: STRICT now < determineTime.
            if (sched && now < sched->rankingResultDetermineTime) {
                groupId = sched->rankingResultRewardGroupId;
                break;
            }
        }
    }
    LeaveCriticalSection(&lockActivated);
    return groupId;
}

bool RankingSeasonManager::GetActivatedSeasonContentsList(u8* count, void* records) {
    if (!count || !records) return false;
    EnterCriticalSection(&lockActivated);
    u8 written = 0;
    u8* out = static_cast<u8*>(records);
    for (std::map<int, RankingSeasonInfo*>::const_iterator it = impl_->activated.begin();
         it != impl_->activated.end() && written < 10; ++it) {
        RankingSeasonInfo* s = it->second;
        if (!s) continue;
        const u16 type = s->seasonContentsScheduleNumber;
        const int number = s->rankingSeasonNumber;
        const u8 contents = static_cast<u8>(s->seasonContentsType);
        memcpy(out + (size_t)written * 0xc + 0, &type, sizeof(type));
        memcpy(out + (size_t)written * 0xc + 4, &number, sizeof(number));
        out[(size_t)written * 0xc + 8] = contents;
        ++written;
    }
    *count = written;
    LeaveCriticalSection(&lockActivated);
    return true;
}

const RankingSeasonInfo* RankingSeasonManager::FindSeason(int seasonNumber) const {
    std::map<int, RankingSeasonInfo*>::const_iterator it = impl_->activated.find(seasonNumber);
    if (it != impl_->activated.end()) return it->second;
    it = impl_->results.find(seasonNumber);
    return (it == impl_->results.end()) ? NULL : it->second;
}

RankingSeasonInfo* RankingSeasonManager::FindActivatedSeason(int seasonNumber) {
    EnterCriticalSection(&lockActivated);
    std::map<int, RankingSeasonInfo*>::iterator it = impl_->activated.find(seasonNumber);
    RankingSeasonInfo* s = (it == impl_->activated.end()) ? NULL : it->second;
    LeaveCriticalSection(&lockActivated);
    return s;
}

RankingSeasonInfo* RankingSeasonManager::FindResultSeason(int seasonNumber) {
    EnterCriticalSection(&lockResult);
    std::map<int, RankingSeasonInfo*>::iterator it = impl_->results.find(seasonNumber);
    RankingSeasonInfo* s = (it == impl_->results.end()) ? NULL : it->second;
    LeaveCriticalSection(&lockResult);
    return s;
}

int RankingSeasonManager::FindSeasonIndexByNumber(short seasonNumber) const {
    std::map<int, int>::const_iterator it = impl_->seasonIndex.find(seasonNumber);
    return (it == impl_->seasonIndex.end()) ? -1 : it->second;
}

void RankingSeasonManager::PushTaskBaseTime(i64 taskTime) {
    EnterCriticalSection(&lockActivated);
    const bool inserted = impl_->taskTimes.insert(taskTime).second;
    LeaveCriticalSection(&lockActivated);
    if (!inserted) {
        LOG(0, 599, L"[%s], %s; failed to insert task base time list, taskBaseTime:0x%I64X",
            kTag, L"RankingSeasonManager::pushTaskBaseTime", (u64)taskTime);
    } else {
        LOG(1, 0x25b, L"[%s], %s; ok, taskBaseTime:0x%I64X",
            kTag, L"RankingSeasonManager::pushTaskBaseTime", (u64)taskTime);
    }
}

void RankingSeasonManager::SetLastAccumulateTaskTime(i64 taskTime, i64 loadedTime) {
    lastAccumulateTaskTime_ = taskTime;
    loadedTaskBoundary_ = loadedTime;
}

bool RankingSeasonManager::CheckLastAccumulateSeasonScoreTask() {
    static const wchar_t* func = L"RankingSeasonManager::checkLastAccumulateSeasonScoreTask";
    int dbRet = 0;
    if (!RankingDB_LoadLastAccumulateSeasonScoreTaskTime(&dbRet, this)) {
        LOG(0, 0x2a8, L"[%s], %s; failed to load last accumulate season score task time, dbRetValue:%d",
            kTag, func, dbRet);
        return false;
    }
    const i64 lo = lastAccumulateTaskTime_;
    const i64 hi = loadedTaskBoundary_;
    for (int pass = 0; pass < 2; ++pass) {
        CRITICAL_SECTION& lock = (pass == 0) ? lockActivated : lockResult;
        std::map<int, RankingSeasonInfo*>& table = (pass == 0) ? impl_->activated : impl_->results;
        EnterCriticalSection(&lock);
        for (std::map<int, RankingSeasonInfo*>::const_iterator it = table.begin(); it != table.end(); ++it) {
            RankingSeasonInfo* season = it->second;
            if (!season) continue;
            for (size_t i = 0; i < season->schedules.size(); ++i) {
                RankingSeasonResultScheduleInfo* sched = season->schedules[i];
                if (!sched) continue;
                const i64 t = static_cast<i64>(sched->rankingResultDetermineTime);
                if (lo < t && t <= hi) PushTaskBaseTime(t);
            }
        }
        LeaveCriticalSection(&lock);
    }
    EnterCriticalSection(&lockActivated);
    const size_t size = impl_->taskTimes.size();
    LeaveCriticalSection(&lockActivated);
    return size != 0;
}

bool RankingSeasonManager::ResumeAccumulateSeasonScore() {
    static const wchar_t* func = L"RankingSeasonManager::ResumeAccumulateSeasonScore";
    if (!CheckLastAccumulateSeasonScoreTask()) return true;
    for (;;) {
        EnterCriticalSection(&lockActivated);
        std::set<i64>::iterator it = impl_->taskTimes.begin();
        if (it == impl_->taskTimes.end()) {
            LeaveCriticalSection(&lockActivated);
            return true;
        }
        const i64 taskTime = *it;
        impl_->taskTimes.erase(it);
        LeaveCriticalSection(&lockActivated);
        int dbRet = 0;
        if (!RankingDB_AccumulateSeasonInterimScore(&dbRet, taskTime)) {
            LOG(0, 0x278, L"[%s], %s; accumulate season interim score, dbRetValue:%d, taskBaseTime:0x%I64X",
                kTag, func, dbRet, (u64)taskTime);
            return false;
        }
    }
}

bool RankingSeasonManager::IsSeasonExpiredForTime(int seasonNumber) {
    // sub_220E0 reads season+0x120; report §5.14 calls that field the result expiration time.
    const RankingSeasonInfo* season = FindSeason(seasonNumber);
    if (!season) return true;
    return _time64(NULL) > season->resultExpirationTime;
}

bool RankingSeasonManager::IsSeasonRankableAtRequestTime(int seasonNumber, i64 requestTime) {
    // sub_22200 / report §5.13: now <= season expiration AND season end time <= requestTime.
    // In the frozen header these are resultExpirationTime and endTime respectively.
    const RankingSeasonInfo* season = FindSeason(seasonNumber);
    if (!season) return false;
    const time_t now = _time64(NULL);
    return now <= season->resultExpirationTime &&
           static_cast<i64>(season->startTime) <= requestTime &&
           requestTime <= static_cast<i64>(season->endTime);
}

} // namespace ranking
