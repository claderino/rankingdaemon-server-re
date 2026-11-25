// Blade&Soul Ranking Daemon - application entry point and life cycle.
// Original: RankingDaemon.cpp (RVA 0x15310..0x17BF0). The original main() lives in Memory.cpp;
// it is placed here so the daemon is a single self-contained translation unit.
#include <map>
#include <string>
#include <vector>

#include "../BloodLib/Daemon.h"
#include "../BloodLib/Db.h"
#include "../BloodLib/Log.h"
#include "../BloodLib/Network.h"
#include "../BloodLib/XmlReader.h"

// The channel managers publish their declaration block by including their own .cpp with the
// *_IMPL_SKIP guard, so the daemon sees the same class layouts as the packet handlers.
#define RANKING_GAMECHANNEL_IMPL_SKIP
#include "GameChannel.cpp"
#undef RANKING_GAMECHANNEL_IMPL_SKIP
#define RANKING_INFOGATECHANNEL_IMPL_SKIP
#include "InfoGateChannel.cpp"
#undef RANKING_INFOGATECHANNEL_IMPL_SKIP
#define RANKING_MANAGECHANNEL_IMPL_SKIP
#include "ManageChannel.cpp"
#undef RANKING_MANAGECHANNEL_IMPL_SKIP

#include "DataManager.h"
#include "JobContext.h"
#include "PlayerManager.h"
#include "RankingBoardManager.h"
#include "RankingDB.h"
#include "RankingList.h"
#include "RankingSeason.h"

SOURCE_FILE("RankingDaemon.cpp");

namespace ranking {

class RankingDaemon;
class CooldownJob;
class HousekeepingTimer;
bool FailedEventObjectHandler(blood::EventObject* object, OVERLAPPED* ov);

namespace {
RankingDaemon* g_daemon = NULL;                 // original: DAT_7ff6bfa40b68

const wchar_t* const kTag = L"rankingd";
const wchar_t* const kFunc = L"RankingDaemon";
const wchar_t* const kCooldownTag = L"cooldown";
const int kCooldownPeriodMs = 5000;
const int kCooldownDurationMs = 5000;
const int kCertMaxBytes = 1000;

bool MakeListPath(const blood::DaemonConfig* config, const wchar_t* name, wchar_t* out, size_t cap) {
    const wchar_t* path = config ? config->ConfigPath() : NULL;
    if (!path || !path[0]) return false;
    const size_t n = wcslen(path);
    if (n + 1 + wcslen(name) + 1 > cap) return false;
    wcscpy_s(out, cap, path);
    if (n > 0 && path[n - 1] != L'\\' && path[n - 1] != L'/') wcscat_s(out, cap, L"\\");
    wcscat_s(out, cap, name);
    return true;
}

// RankingListStore broadcast callback (sub_1E720 -> sub_07CE0).
void BroadcastRankingList(void* context, u8 seasonContentsType, u64 /*changedTime*/) {
    InfoGateChannelMgr* manager = static_cast<InfoGateChannelMgr*>(context);
    if (manager) manager->BroadcastChangedRankingList(seasonContentsType);
}
} // namespace

// The cooldown watchdog of the original (sub_15310 / sub_15490); bodies follow the daemon class.
class CooldownJob : public blood::Timer {
public:
    CooldownJob();
    void HandleEvent() override;
    bool Start(int periodMs);
    bool running;
    int period;
    int duration;
    u64 deadline;
};

// The one-second housekeeping event of the original (vtable 0xA1ED90).
class HousekeepingTimer : public blood::Timer {
public:
    void HandleEvent() override;
};

class RankingDaemon : public blood::Daemon {
public:
    RankingDaemon();
    ~RankingDaemon() override;

    const wchar_t* GetServiceName() override { return L"BnS ranking"; }
    const wchar_t* GetLogTag() override { return L"rankingd"; }
    const wchar_t* GetName() override { return L"RankingDaemon"; }
    const wchar_t* GetDescription() override { return L"Blade&Soul Ranking Daemon"; }
    int GetTimerInterval() override { return 1000; }
    int GetTimerMaxTime() override { return 30; }
    int GetWorkerThreadCount() override { return 0; }

    bool initLog() override;
    bool initialize() override;
    bool initNetwork() override;
    bool onStart() override;
    void shutdown() override;
    bool reload(const wchar_t* what, int kind) override;
    bool cooldown() override;
    void setStatus(int status) override;

    // The original's --version banner (sub_157F0); the framework's generic banner is bypassed.
    void ShowVersion();

    // Accessors used by JobContext.cpp / RankingDB.cpp (defined at the bottom of this file).
    RankingSeasonManager* Seasons() const { return seasons_; }
    PlayerManager* Players() const { return players_; }
    RankingBoardManager* Boards() const { return boards_; }
    bool Available() const { return serviceAvailable_; }
    u16 WorldId() const { return serviceWorldId_; }
    RankingListStore* Store() { return &listStore_; }

private:
    bool loadAllDataFromDB();
    bool openListenPort();
    bool startTimer();
    bool LoadList(bool game, bool reloadList);

    blood::XmlReaderApi xmlApi_;
    blood::LogFile* logFile_;
    RankingSeasonManager* seasons_;
    PlayerManager* players_;
    RankingBoardManager* boards_;
    RankingListStore listStore_;
    RankingListMaker* listMaker_;
    AccumulateSeasonInterimScoreJobTimer* accumulateTimer_;
    CooldownJob* cooldownJob_;
    HousekeepingTimer* housekeeping_;
    ManageChannelMgr* manageManager_;
    GameChannelMgr* gameManager_;
    InfoGateChannelMgr* infoGateManager_;
    DataManager* dataManager_;
    bool serviceAvailable_;
    u16 serviceWorldId_;
};

RankingDaemon::RankingDaemon()
    : logFile_(NULL), seasons_(NULL), players_(NULL), boards_(NULL), listMaker_(NULL),
      accumulateTimer_(NULL), cooldownJob_(NULL), housekeeping_(NULL),
      manageManager_(NULL), gameManager_(NULL), infoGateManager_(NULL), dataManager_(NULL),
      serviceAvailable_(false), serviceWorldId_(0) {
    memset(&xmlApi_, 0, sizeof(xmlApi_));
    g_daemon = this;                              // initialize the daemon-wide singleton
}

RankingDaemon::~RankingDaemon() {
    shutdown();
    if (g_daemon == this) g_daemon = NULL;
}

void RankingDaemon::setStatus(int status) {
    blood::Console* console = GetConsole();
    if (console) console->SetState(status);
}

void RankingDaemon::ShowVersion() {
    wprintf(L"packet ranking-game %d.0\n", 6);
    wprintf(L"packet ranking-infogate %d.0\n", 4);
    wprintf(L"data %s %d.%d\n", L"rankingrewardgroup", 0, 5);
    wprintf(L"lib xmlreader %s.0\n", L"13");
    wprintf(L"security cert %d.0\n", 6);
}

bool RankingDaemon::initLog() {
    // Config and log media (original: sub_31E50 / Daemon.cpp initLog).
    if (!blood::XmlReader_Open(&xmlApi_)) {
        LOG(0, 300, L"[%s], %s; failed to load config, config:0x%p",
            kTag, kFunc, (void*)NULL);
        return false;
    }
    blood::DaemonConfig* config = new blood::DaemonConfig();
    if (!config->Load(ConfigPath(), &xmlApi_)) {
        LOG(0, 300, L"[%s], %s; failed to load config, config:0x%p",
            kTag, kFunc, (void*)config);
        delete config;
        blood::XmlReader_Close(&xmlApi_);
        return false;
    }
    SetConfig(config);

    const wchar_t* logPath = config->LogPath();
    if (!logPath || !logPath[0]) {
        LOG(0, 300, L"[%s], %s; failed to load config, config:0x%p", kTag, kFunc, (void*)config);
        return false;
    }
    logFile_ = new blood::LogFile(GetLogTag(), logPath, StartTime(), GetCurrentProcessId());
    blood::Log* log = GetLog();
    // The original's initLog (sub_31E50) registers the console as a log media first
    // (error 0x157 "failed to initialize console media"), then the log file (0x15c).
    blood::LogMedia* consoleMedia = dynamic_cast<blood::LogMedia*>(GetConsole());
    if (log && consoleMedia && !log->AddMedia(consoleMedia)) {
        LOG(0, 0x157, L"[%s], %s; failed to initialize console media", kTag, kFunc);
        return false;
    }
    if (log && !log->AddMedia(logFile_)) {
        LOG(0, 300, L"[%s], %s; failed to load config, config:0x%p", kTag, kFunc, (void*)config);
        delete logFile_;
        logFile_ = NULL;
        return false;
    }
    // PrintAll must run AFTER the media are registered, otherwise the config dump is lost.
    config->PrintAll();

    serviceWorldId_ = static_cast<u16>(config->ServiceWorldId());
    return true;
}

bool RankingDaemon::initialize() {
    static const wchar_t* func = L"RankingDaemon::initialize";
    blood::DaemonConfig* config = GetConfig();
    if (!config) {
        LOG(0, 0x17c, L"[%s], %s; cannot execute, error:%d", kTag, func, 2);
        return false;
    }

    // The "cert-file" is a raw ODBC connection string, not an encrypted certificate.
    const wchar_t* certPath = config->CertFile();
    if (!certPath || !certPath[0]) {
        LOG(0, 0x17c, L"[%s], %s; cannot execute, error:%d", kTag, func, 2);
        return false;
    }
    FILE* file = NULL;
    if (_wfopen_s(&file, certPath, L"rb") != 0 || !file) {
        LOG(0, 0x17c, L"[%s], %s; cannot execute, error:%d", kTag, func, 2);
        return false;
    }
    char raw[kCertMaxBytes + 1];
    const size_t read = fread(raw, 1, kCertMaxBytes, file);
    fclose(file);
    raw[read] = 0;
    wchar_t connectionString[kCertMaxBytes + 1];
    const int converted = MultiByteToWideChar(CP_ACP, 0, raw, static_cast<int>(read),
                                              connectionString, kCertMaxBytes);
    connectionString[converted < 0 ? 0 : converted] = 0;
    if (!blood::Db::Init(connectionString)) {
        LOG(0, 0x1b2, L"[%s], %s; failed to initialize db, dbId:%d", kTag, func, kRankingDbId);
        return false;
    }
    blood::StartPerfCounters(this);

    dataManager_ = DataManager::Create();
    if (!dataManager_) {
        LOG(0, 0x1b8, L"[%s], %s; failed to initialize data manager.", kTag, func);
        return false;
    }
    if (!dataManager_->LoadData(config->DataPath())) {
        LOG(0, 0x1be, L"[%s], %s; failed to load matching-ruledata.", kTag, func);
        return false;
    }
    if (config->ServiceWorldId() == 0) {
        LOG(0, 0x1c6, L"[%s], %s; invalid config world id, configWorldId:%d",
            kTag, func, config->ServiceWorldId());
        return false;
    }
    LOG(1, 0x1c9, L"[%s], %s; succeeded to check database world id, worldId:%d",
        kTag, func, config->ServiceWorldId());
    serviceWorldId_ = static_cast<u16>(config->ServiceWorldId());

    seasons_ = new RankingSeasonManager();
    players_ = new PlayerManager();
    if (!players_) {
        LOG(0, 0x1cf, L"[%s], %s; failed to alloc player manager", kTag, func);
        return false;
    }
    if (!players_->Initialize(config->PcListHashCount())) {
        LOG(0, 0x1d5, L"[%s], %s; failed to alloc player manager initialize, pcListHashCount:%d",
            kTag, func, config->PcListHashCount());
        return false;
    }
    boards_ = new RankingBoardManager();
    if (!boards_) {
        LOG(0, 0x1dd, L"[%s], %s; failed to alloc ranking board manger", kTag, func);
        return false;
    }
    boards_->dataManager = dataManager_;
    boards_->listStore = &listStore_;
    boards_->playerManager = players_;
    boards_->seasonManager = seasons_;
    boards_->boardConfig.maxLevel = static_cast<u8>(config->SkipListExMaxLevel());
    boards_->boardConfig.prob = config->SkipListExProb();
    boards_->boardConfig.maxNodeCount = config->MaxRankingCount();
    boards_->boardConfig.maxIndex = kMaxBoardIndex;

    listMaker_ = new RankingListMaker();
    if (!listMaker_) {
        LOG(0, 0x1e4, L"[%s], %s; failed to alloc ranking list manager", kTag, func);
        return false;
    }
    listMaker_->periodMs = config->RankingListUpdatePeriod();
    listMaker_->SetBoardManager(boards_);
    listMaker_->SetStore(&listStore_);
    accumulateTimer_ = new AccumulateSeasonInterimScoreJobTimer();
    accumulateTimer_->intervalSeconds = config->AccumulateSeasonInterimScorePeriod();
    cooldownJob_ = new CooldownJob();
    listStore_.SetBroadcast(&BroadcastRankingList, infoGateManager_);
    return true;
}

bool RankingDaemon::LoadList(bool game, bool reloadList) {
    blood::DaemonConfig* config = GetConfig();
    wchar_t path[MAX_PATH];
    const wchar_t* name = game ? L"game-list.config.xml" : L"infogate-list.config.xml";
    if (!MakeListPath(config, name, path, MAX_PATH)) {
        LOG(0, game ? 0x24f : 0x224,
            L"failed to make %s config file path, configPath:%s, configFileName:%s",
            kTag, kFunc, game ? L"world" : L"infogate",
            config ? config->ConfigPath() : L"", name);
        return false;
    }
    const bool ok = game
        ? (reloadList ? gameManager_->updateGameList(path) : gameManager_->loadGameList(path))
        : (reloadList ? infoGateManager_->reloadInfoGateList(path)
                      : infoGateManager_->loadInfoGateList(path));
    if (!ok) {
        LOG(0, game ? 0x255 : 0x22a,
            L"[%s], %s; setup %s list fail, %sConfigFileName:%s",
            kTag, kFunc, game ? L"game" : L"infogate",
            game ? L"game" : L"infoGate", path);
        return false;
    }
    return true;
}

bool RankingDaemon::initNetwork() {
    static const wchar_t* func = L"RankingDaemon::initNetwork";
    blood::DaemonConfig* config = GetConfig();
    blood::Network* network = blood::Network::Instance();
    if (!network || !network->Initialize(static_cast<u32>(config->WorkerThread()))) {
        LOG(0, 0x1ef, L"[%s], %s; failed to initialize network", kTag, func);
        return false;
    }
    network->SetFailedEventHandler(&FailedEventObjectHandler);

    manageManager_ = TheManageChannelMgr();
    if (!network->OpenPort(1, static_cast<u16>(config->ManageListenPort()), 3, manageManager_,
                           static_cast<u32>(config->MaxWorld()))) {
        LOG(0, 0x20d, L"[%s], %s; setup manage port fail.", kTag, func);
        return false;
    }
    LOG(3, 0x211, L"[%s], %s; setup manage port ok, port:%d", kTag, func, config->ManageListenPort());

    infoGateManager_ = TheInfoGateChannelMgr();
    if (!LoadList(false, false)) return false;
    if (!network->OpenPort(3, static_cast<u16>(config->InfogateListenPort()), 2, infoGateManager_,
                           static_cast<u32>(config->MaxWorld()))) {
        LOG(0, 0x238, L"[%s], %s; failed to open infogate listen port, portId:%u, portNumber:%u",
            kTag, func, 3u, static_cast<u32>(config->InfogateListenPort()));
        return false;
    }
    LOG(3, 0x23c, L"[%s], %s; open infogate port ok, port:%d", kTag, func, config->InfogateListenPort());

    gameManager_ = TheGameChannelMgr();
    if (!LoadList(true, false)) return false;
    if (!network->OpenPort(2, static_cast<u16>(config->WorldListenPort()), 2, gameManager_,
                           static_cast<u32>(config->MaxWorld() + 1))) {
        LOG(0, 0x263, L"[%s], %s; failed to open world listen port, portId:%u, portNumber:%u",
            kTag, func, 2u, static_cast<u32>(config->WorldListenPort()));
        return false;
    }
    LOG(3, 0x267, L"[%s], %s; open world port ok, port:%d", kTag, func, config->WorldListenPort());
    LOG(1, 0x26a, L"[%s], %s; success", kTag, func);
    return true;
}

bool RankingDaemon::loadAllDataFromDB() {
    static const wchar_t* func = L"RankingDaemon::loadAllDataFromDB";
    blood::DaemonConfig* config = GetConfig();
    const time_t started = _time64(NULL);
    int dbRet = 0;
    if (!RankingDB_LoadResultSeason(&dbRet, seasons_)) {
        LOG(0, 0x28a, L"[%s], %s; load result season fail, dbRetValue:%d", kTag, func, dbRet);
        return false;
    }
    if (!RankingDB_LoadActivatedSeason(&dbRet, seasons_)) {
        LOG(0, 0x290, L"[%s], %s; load activated season fail, dbRetValue:%d", kTag, func, dbRet);
        return false;
    }
    if (!seasons_->ResumeAccumulateSeasonScore()) {
        LOG(0, 0x296, L"[%s], %s; resume accumulate season score fail", kTag, func);
        return false;
    }

    const time_t now = _time64(NULL);
    const int period = config->AccumulateSeasonInterimScorePeriod();
    const int remaining = static_cast<int>(period - (now % period));
    accumulateTimer_->currentTaskBaseTime = static_cast<i64>(remaining + now);
    if (!Timers() || !Timers()->Add(static_cast<u32>(remaining * 1000), accumulateTimer_)) {
        LOG(0, 0x2a0, L"[%s], %s; failed to add accumulate season interim score job timer", kTag, func);
        return false;
    }
    LOG(1, 0x2a3,
        L"[%s], %s; accumulate season interim score job timer started, currentTime:0x%I64X, interval:%d, remainTime:%d",
        kTag, func, (u64)now, period, remaining);

    u8 count = 0;
    u8 contents[10 * 0xc];
    memset(contents, 0, sizeof(contents));
    if (!seasons_->GetActivatedSeasonContentsList(&count, contents)) {
        LOG(0, 0x2aa, L"[%s], %s; failed to get activated season contents type list", kTag, func);
        return false;
    }
    if (count == 0) {
        LOG(1, 0x2af, L"[%s], %s; activate season count is zero", kTag, func);
        return true;                       // the original returns early here
    }
    if (!boards_->Initialize(count)) return false;
    LOG(1, 0x2c0, L"[%s], %s; ranking board manager initialize ok, activateSeasonCount:%d",
        kTag, func, (int)count);

    for (int i = 0; i < count; ++i) {
        const int seasonNumber = *reinterpret_cast<const int*>(contents + i * 0xc + 4);
        const int contentsType = contents[i * 0xc + 8];
        if (contentsType != 1 && contentsType != 2) continue;
        const int jobs = (contentsType == 1) ? 10 : 2;
        for (int job = 1; job <= jobs; ++job) {
            if (!RankingDB_LoadSeasonScorePerJob(&dbRet, contentsType, static_cast<short>(seasonNumber),
                                                 static_cast<short>(job), players_, boards_)) {
                LOG(0, contentsType == 1 ? 0x2ce : 0x2d9,
                    L"[%s], %s; failed to laod season score in ranking board", kTag, func);
                return false;
            }
        }
    }
    listMaker_->Arm(Timers());
    if (!Timers()) {
        LOG(0, 0x2e5, L"[%s], %s; failed to add ranking list maker timer", kTag, func);
        return false;
    }
    LOG(1, 0x2e8, L"[%s], %s; ranking list maker timer started", kTag, func);
    LOG(1, 0x2ea, L"[%s], %s; db data loading and ranking board making time : %I64d sec",
        kTag, func, (i64)(_time64(NULL) - started));
    return true;
}

bool RankingDaemon::openListenPort() {
    static const wchar_t* func = L"RankingDaemon::openListenPort";
    blood::Network* network = blood::Network::Instance();
    const int ids[3] = { 1, 3, 2 };
    const int okLines[3] = { 0x2f6, 0x2fd, 0x304 };
    const int failLines[3] = { 0x2f3, 0x2fa, 0x301 };
    for (int i = 0; i < 3; ++i) {
        if (!network || !network->StartPort(static_cast<u32>(ids[i]))) {
            LOG(0, failLines[i], L"[%s], %s; open %s port fail", kTag, func,
                ids[i] == 1 ? L"manage" : (ids[i] == 3 ? L"infogate" : L"game"));
            return false;
        }
        LOG(3, okLines[i],
            L"[%s], %s; opened %s port successfully, portId:%u, portNumber:%u",
            kTag, func, ids[i] == 1 ? L"manage" : (ids[i] == 3 ? L"infogate" : L"game"),
            (u32)ids[i], (u32)(ids[i] == 1 ? GetConfig()->ManageListenPort()
                              : (ids[i] == 3 ? GetConfig()->InfogateListenPort()
                                             : GetConfig()->WorldListenPort())));
    }
    return true;
}

bool RankingDaemon::startTimer() {
    housekeeping_ = new HousekeepingTimer();
    if (!Timers() || !Timers()->Add(1000, housekeeping_)) return false;
    LOG(1, 0x30d, L"[%s], %s; start timer successfully, ", kTag, L"RankingDaemon::startTimer");
    return true;
}

bool RankingDaemon::onStart() {
    static const wchar_t* func = L"RankingDaemon::onStart";
    if (!loadAllDataFromDB()) return false;
    if (!openListenPort()) return false;
    if (!startTimer()) return false;
    serviceAvailable_ = true;
    LOG(1, 0x280, L"[%s], %s; Ready", kTag, func);
    return true;
}

bool RankingDaemon::reload(const wchar_t* what, int kind) {
    static const wchar_t* func = L"RankingDaemon::reload";
    if (!what) {
        LOG(0, 0x363, L"[%s], %s; reload fail; invalid argument, argv:%p, argc:%d",
            kTag, func, (void*)what, kind);
        return false;
    }
    LOG(1, 0x367, L"[%s], %s; reload start", kTag, func);
    if (kind == 1) {
        if (!LoadList(true, true)) return false;
        if (!LoadList(false, true)) return false;
    }
    LOG(1, 0x387, L"[%s], %s; reload(%s) success", kTag, func, what);
    return true;
}

bool RankingDaemon::cooldown() {
    LOG(3, 0x38d, L"[%s], %s; cooldown start", kTag, L"RankingDaemon::cooldown");
    serviceAvailable_ = false;
    if (!cooldownJob_->Start(kCooldownPeriodMs)) {
        LOG(0, 0x396, L"[%s], %s; start cooldown fail", kTag, L"RankingDaemon::cooldown");
        return false;
    }
    return true;
}

void RankingDaemon::shutdown() {
    static const wchar_t* func = L"RankingDaemon::shutdown";
    LOG(1, 0x314, L"[%s], %s; Shutdown", kTag, func);
    serviceAvailable_ = false;
    blood::Network* network = blood::Network::Instance();
    if (network) {
        network->StopPort(2);
        network->StopPort(3);
        network->StopPort(1);
        network->Finalize();
    }
    delete housekeeping_; housekeeping_ = NULL;
    delete listMaker_; listMaker_ = NULL;
    delete accumulateTimer_; accumulateTimer_ = NULL;
    delete cooldownJob_; cooldownJob_ = NULL;
    listStore_.Clear();
    delete boards_; boards_ = NULL;
    delete players_; players_ = NULL;
    delete seasons_; seasons_ = NULL;
    dataManager_ = NULL;                   // singleton: released at process exit
    manageManager_ = NULL;           // function-local singleton of ManageChannel.cpp
    if (gameManager_) gameManager_->finalize();
    gameManager_ = NULL;             // function-local singleton of GameChannel.cpp
    if (infoGateManager_) infoGateManager_->finalize();
    infoGateManager_ = NULL;         // function-local singleton of InfoGateChannel.cpp
    blood::StopPerfCounters();
    blood::Db::CloseAll();
    blood::XmlReader_Close(&xmlApi_);
    SetConfig(NULL);
}

// --- Cooldown / housekeeping -------------------------------------------------------------------
CooldownJob::CooldownJob()
    : running(false), period(kCooldownPeriodMs), duration(kCooldownDurationMs), deadline(0) {}

void CooldownJob::HandleEvent() {
    static const wchar_t* func = L"CooldownJob::HandleEvent";
    if (!running) {
        LOG(0, 0x48, L"[cooldown], not started", kCooldownTag, func);
        return;
    }
    const u64 elapsed = GetTickCount64() - g_daemon->baseTick_;
    const u64 remain = (elapsed < deadline) ? (deadline - elapsed) / 1000 : 0;
    LOG(3, 0x55, L"[cooldown], report status, remain-job-count:%d, remain-time:%d(sec)",
        kCooldownTag, func, 0, (int)remain);
    if (elapsed < deadline) {
        if (g_daemon->Timers() && g_daemon->Timers()->Add(period, this)) return;
        LOG(0, 0x6d, L"[cooldown], fail; add timer fail; u may try SHUTDOWN UNSAFELY or retry COOLDOWN",
            kCooldownTag, func);
    } else {
        LOG(0, 99, L"[cooldown], fail; some jobs remains; u may try SHUTDOWN UNSAFELY or retry COOLDOWN",
            kCooldownTag, func);
        g_daemon->SetState(8);
        g_daemon->RequestStop();
    }
    running = false;
}

bool CooldownJob::Start(int periodMs) {
    static const wchar_t* func = L"RankingDaemon::startCooldown";
    if (running) {
        LOG(0, 0x7f, L"[cooldown], start fail; already running", kCooldownTag, func);
        return false;
    }
    period = periodMs;
    duration = kCooldownDurationMs;
    running = true;
    const u64 elapsed = GetTickCount64() - g_daemon->baseTick_;
    deadline = GetTickCount64() + (duration - elapsed);
    if (!g_daemon->Timers() || !g_daemon->Timers()->Add(period, this)) {
        LOG(0, 0x8a, L"[cooldown], start fail; add timer fail", kCooldownTag, func);
        running = false;
        return false;
    }
    LOG(3, 0x8f, L"[cooldown], start, period:%d(msec), duration:%d(msec)",
        kCooldownTag, func, period, duration);
    return true;
}

void HousekeepingTimer::HandleEvent() {
    blood::Log* log = blood::TheLog();
    if (log) log->Flush();
    if (g_daemon->Timers()) g_daemon->Timers()->Add(1000, this);
}

// Runtime bridge: failed IOCP event objects (sub_15920).
bool FailedEventObjectHandler(blood::EventObject* object, OVERLAPPED* /*ov*/) {
    static const wchar_t* func = L"RankingDaemon::FailedEventObjectHandler";
    if (!object) {
        CRASH(0x106, L"== CRASH == [%s], %s; invalid parameter, eventObject:0x%p",
              L"[rankingd]", func, (void*)object);
        return false;
    }
    const u32 id = object->EventClass();
    if (id != 3 && id != 5) {
        LOG(1, 0x112, L"[%s], %s; unknown event object id, id: %d, object: %p",
            kTag, func, (int)id, (void*)object);
    }
    return false;
}

// Accessors declared by JobContext.h (and used by RankingDB.cpp).
// Declared locally by InfoGatePacketHandler.cpp (the ranking-list store lives in the daemon).
RankingListStore* TheRankingListStore() { return g_daemon ? g_daemon->Store() : NULL; }

RankingSeasonManager* TheSeasonManager() { return g_daemon ? g_daemon->Seasons() : NULL; }
PlayerManager* ThePlayerManager() { return g_daemon ? g_daemon->Players() : NULL; }
RankingBoardManager* TheBoardManager() { return g_daemon ? g_daemon->Boards() : NULL; }
bool IsServiceAvailable() { return g_daemon && g_daemon->Available(); }
u16 GetServiceWorldId() { return g_daemon ? g_daemon->WorldId() : 0; }
int GetMaxSearchCountOneTime() {
    blood::DaemonConfig* config = g_daemon ? g_daemon->GetConfig() : NULL;
    return config ? config->MaxSearchCountOneTime() : 1000;
}
int GetMaxRankingCount() {
    blood::DaemonConfig* config = g_daemon ? g_daemon->GetConfig() : NULL;
    return config ? config->MaxRankingCount() : 100000;
}
int GetWorldId() {
    blood::DaemonConfig* config = g_daemon ? g_daemon->GetConfig() : NULL;
    return config ? config->ServiceWorldId() : 0;
}

} // namespace ranking

int wmain(int argc, wchar_t** argv) {
    ranking::RankingDaemon* daemon = new ranking::RankingDaemon();
    // The framework's DaemonMain handles --version with its own generic two-line banner. Handle it
    // here so the original application banner (sub_157F0) is the one users see.
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && _wcsicmp(argv[i], L"--version") == 0) {
            daemon->ShowVersion();
            return 0;
        }
    }
    return blood::DaemonMain(daemon, argc, argv);
}
