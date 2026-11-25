// Ranking - periodic accumulate-season-score timer (original: AccumulateSeasonInterimScoreJobTimer.cpp,
// sub_2910). The timer base time is unix seconds; the delay passed to AddTimer is milliseconds.
#include "RankingList.h"
#include "RankingDB.h"

SOURCE_FILE("AccumulateSeasonInterimScoreJobTimer.cpp");

namespace ranking {

AccumulateSeasonInterimScoreJobTimer::AccumulateSeasonInterimScoreJobTimer()
    : currentTaskBaseTime(0), intervalSeconds(600), timers_(NULL) {
}

AccumulateSeasonInterimScoreJobTimer::~AccumulateSeasonInterimScoreJobTimer() {
}

void AccumulateSeasonInterimScoreJobTimer::Arm(blood::TimerQueue* timers, u32 delayMs) {
    timers_ = timers;
    if (timers_) timers_->Add(delayMs, this);
}

void AccumulateSeasonInterimScoreJobTimer::HandleEvent() {
    static const wchar_t* func = L"AccumulateSeasonInterimScoreJobTimer::HandleEvent";
    static const wchar_t* tag = L"accumulate season interim score job timer";
    const i64 base = currentTaskBaseTime;
    int dbRet = 0;
    if (!RankingDB_AccumulateSeasonInterimScore(&dbRet, base)) {
        LOG(0, 0x15, L"[%s], %s; failed to accumulate season interim score, dbRetValue:%d, taskBastTime:0x%I64X",
            tag, func, dbRet, (u64)base);
        return;
    }
    const time_t now = _time64(NULL);
    const int interval = intervalSeconds;
    // The original subtracts the two 32-bit truncations of the time values (sub_2910).
    const int duration = static_cast<int>(static_cast<u32>(now)) -
                         static_cast<int>(static_cast<u32>(base));
    const int remainder = duration % interval;
    const int aligned = interval - remainder;
    struct tm oldTm, newTm;
    time_t oldTime = static_cast<time_t>(base);
    _localtime64_s(&oldTm, &oldTime);
    currentTaskBaseTime = static_cast<i64>(aligned) + static_cast<i64>(now);
    time_t newTime = static_cast<time_t>(currentTaskBaseTime);
    _localtime64_s(&newTm, &newTime);
    LOG(1, 0x28, L"[%s], %s; currentTaskBaseTime:%04d-%02d-%02d %02d:%02d:%02d, duration:%d, interval:%d, ncextTaskBaseTime:%04d-%02d-%02d %02d:%02d:%02d",
        tag, func,
        oldTm.tm_year + 1900, oldTm.tm_mon + 1, oldTm.tm_mday,
        oldTm.tm_hour, oldTm.tm_min, oldTm.tm_sec,
        duration, interval,
        newTm.tm_year + 1900, newTm.tm_mon + 1, newTm.tm_mday,
        newTm.tm_hour, newTm.tm_min, newTm.tm_sec);
    blood::TimerQueue* timers = timers_ ? timers_ : blood::DaemonTimers();
    if (timers) timers->Add(static_cast<u32>(aligned * 1000), this);
}

} // namespace ranking
