// BloodLib - load and print rankingd.config.xml (original: sub_31E50 / DaemonConfig.cpp).
#include "BloodLib.h"
#include "Daemon.h"
#include <stdio.h>
#include <stddef.h>

SOURCE_FILE("DaemonConfig.cpp");

namespace blood {

// The packed config prefix is 0x78 bytes; the def-table field-order change must not move it.
static_assert(sizeof(DaemonConfigData) == 0x78, "packed config size");
static_assert(offsetof(DaemonConfigData, rootPath) == 0x00, "packed config offset");
static_assert(offsetof(DaemonConfigData, certFile) == 0x10, "packed config offset");
static_assert(offsetof(DaemonConfigData, logPath) == 0x18, "packed config offset");
static_assert(offsetof(DaemonConfigData, dumpType) == 0x38, "packed config offset");
static_assert(offsetof(DaemonConfigData, timerInterval) == 0x3C, "packed config offset");
static_assert(offsetof(DaemonConfigData, serviceWorldId) == 0x50, "packed config offset");
static_assert(offsetof(DaemonConfigData, accumulateSeasonInterimScorePeriod) == 0x74,
              "packed config offset");

namespace {
// The allocator handed to the XML DLL must be malloc-compatible: the original's config object
// frees the packed buffer with free() (REPORT_XmlReader.md 2.3).
void* ConfigAlloc(size_t bytes) { return malloc(bytes); }

bool IsXmlFile(const wchar_t* path) {
    if (!path) return false;
    size_t n = wcslen(path);
    return n >= 4 && _wcsicmp(path + n - 4, L".xml") == 0;
}
}

DaemonConfig::DaemonConfig() : buffer_(NULL), data_(NULL) {}
DaemonConfig::~DaemonConfig() {
    free(buffer_);
    buffer_ = NULL;
    data_ = NULL;
}

bool DaemonConfig::Load(const wchar_t* configPathOrFile, XmlReaderApi* xml) {
    wchar_t file[MAX_PATH];
    if (!configPathOrFile || !configPathOrFile[0]) {
        wcscpy_s(file, MAX_PATH, L"rankingd.config.xml");
    } else if (IsXmlFile(configPathOrFile)) {
        wcscpy_s(file, MAX_PATH, configPathOrFile);
    } else {
        swprintf_s(file, MAX_PATH, L"%s\\%s", configPathOrFile, L"rankingd.config.xml");
    }

    XmlReaderApi local;
    memset(&local, 0, sizeof(local));
    if (!xml || !xml->IsOpen()) {
        if (!XmlReader_Open(&local)) {
            LOG0(0, 0x26, L"[config], cannot load xml reader library, file: %s",
                 L"config", L"DaemonConfig::Load", (DWORD)ERROR_MOD_NOT_FOUND, file);
            Sleep(5000);
            return false;
        }
        xml = &local;
    }
    const wchar_t* loaded = L"";
    if (!XmlReader_CheckVersion(*xml, &loaded)) {
        LOG(0, 0x2a, L"[config], xml reader check version failed, file: %s, required: %s, loaded: %s, platform binary:%d",
            L"config", L"DaemonConfig::Load", L"XmlReader_sv64.dll", kXmlReaderRequiredVersion,
            loaded, 0);
        Sleep(5000);
        if (local.IsOpen()) XmlReader_Close(&local);
        return false;
    }
    IXmlReader* reader = xml->CreateXmlReader();
    if (!reader) {
        LOG0(0, 0x30, L"[config], cannot load xml reader library, file: %s",
             L"config", L"DaemonConfig::Load", (DWORD)ERROR_NOT_ENOUGH_MEMORY, file);
        if (local.IsOpen()) XmlReader_Close(&local);
        return false;
    }
    if (!reader->Init(NULL, NULL, 0)) {
        LOG0(0, 0x33, L"[config], xml reader library initialize failed.",
             L"config", L"DaemonConfig::Load", (DWORD)ERROR_INVALID_PARAMETER);
        xml->DestroyXmlReader(reader);
        if (local.IsOpen()) XmlReader_Close(&local);
        return false;
    }
    IXmlConfigReader* cfg = xml->CreateXmlConfigReader(reader);
    if (!cfg) {
        LOG0(0, 0x3a, L"[config], cannot create xml config, file: %s",
             L"config", L"DaemonConfig::Load", (DWORD)ERROR_NOT_ENOUGH_MEMORY, file);
        xml->DestroyXmlReader(reader);
        if (local.IsOpen()) XmlReader_Close(&local);
        return false;
    }
    if (!cfg->SetDefinitions(kDaemonConfigDefs, kDaemonConfigDefCount, ConfigAlloc, kDaemonConfigSize)) {
        const wchar_t* err = cfg->GetError();
        LOG(0, 0x40, L"[config], xml config library initialize failed, file: %s, error: %s",
            L"config", L"DaemonConfig::Load", file, err ? err : L"");
        xml->DestroyXmlConfigReader(cfg);   // also calls Destruct()
        xml->DestroyXmlReader(reader);
        if (local.IsOpen()) XmlReader_Close(&local);
        Sleep(5000);
        return false;
    }
    void* packed = cfg->LoadConfig(file, L"rankingd", 0);
    if (!packed) {
        const wchar_t* err = cfg->GetError();
        LOG(0, 0x49, L"[config], cannot load config, file: %s, error: %s",
            L"config", L"DaemonConfig::Load", file, err ? err : L"");
        xml->DestroyXmlConfigReader(cfg);   // also calls Destruct()
        xml->DestroyXmlReader(reader);
        if (local.IsOpen()) XmlReader_Close(&local);
        Sleep(5000);
        return false;
    }

    free(buffer_);
    buffer_ = packed;
    data_ = (DaemonConfigData*)packed;
    PrintAll();
    CrashHandler_Init(LogPath() ? LogPath() : L".\\log\\", DumpType());

    xml->DestroyXmlConfigReader(cfg);       // also calls Destruct()
    xml->DestroyXmlReader(reader);
    if (local.IsOpen()) XmlReader_Close(&local);
    return true;
}

void DaemonConfig::PrintAll() {
    if (!data_) return;
    const char* base = (const char*)data_;
    for (int i = 0; i < kDaemonConfigDefCount; ++i) {
        const XmlConfigDef& def = kDaemonConfigDefs[i];
        if (def.offset < 0) {
            LOG(1, 132, L"[%s], ==== %s ====", L"config",
                def.description ? def.description : L"");
            continue;
        }
        const void* value = base + def.offset;
        // def.type (+0x10) is the conversion id: 1/3 = int32, 4 = byte, 2/5 = u64, 6/7/8 = string.
        if (def.type >= 1 && def.type <= 5) {
            if (def.type == 2 || def.type == 5)
                LOG(1, 141, L"[%s], %s : %I64d", L"config", def.name, *(const unsigned long long*)value);
            else
                LOG(1, 141, L"[%s], %s : %d", L"config", def.name, *(const int*)value);
        } else {
            const wchar_t* text = *(const wchar_t* const*)value;
            // The original prints cert-file from line 0xa4 (164), other strings from 0x9c (156).
            const int line = (def.name && _wcsicmp(def.name, L"cert-file") == 0) ? 164 : 156;
            LOG(1, line, L"[%s], %s : %s", L"config",
                def.name, text ? text : L"");
        }
    }
}

const wchar_t* DaemonConfig::RootPath() const { return data_ ? data_->rootPath : NULL; }
const wchar_t* DaemonConfig::DataPath() const { return data_ ? data_->dataPath : NULL; }
const wchar_t* DaemonConfig::CertFile() const { return data_ ? data_->certFile : NULL; }
const wchar_t* DaemonConfig::LogPath() const { return data_ ? data_->logPath : NULL; }
const wchar_t* DaemonConfig::ConfigPath() const { return data_ ? data_->configPath : NULL; }
const wchar_t* DaemonConfig::TransactionLogPath() const { return data_ ? data_->transactionLogPath : NULL; }
int DaemonConfig::WorkerThread() const { return data_ ? data_->workerThread : 0; }
int DaemonConfig::MaxWorld() const { return data_ ? data_->maxWorld : 0; }
int DaemonConfig::DumpType() const { return data_ ? data_->dumpType : 0; }
int DaemonConfig::TimerInterval() const { return data_ ? data_->timerInterval : 0; }
int DaemonConfig::TimerMaxTime() const { return data_ ? data_->timerMaxTime : 0; }
int DaemonConfig::WorldListenPort() const { return data_ ? data_->worldListenPort : 0; }
int DaemonConfig::InfogateListenPort() const { return data_ ? data_->infogateListenPort : 0; }
int DaemonConfig::ManageListenPort() const { return data_ ? data_->manageListenPort : 0; }
int DaemonConfig::ServiceWorldId() const { return data_ ? data_->serviceWorldId : 0; }
int DaemonConfig::MaxRankingListCountPerContents() const {
    return data_ ? data_->maxRankingListCountPerContents : 0;
}
int DaemonConfig::MaxRankingCount() const { return data_ ? data_->maxRankingCount : 0; }
int DaemonConfig::MaxSearchCountOneTime() const { return data_ ? data_->maxSearchCountOneTime : 0; }
int DaemonConfig::SkipListExMaxLevel() const { return data_ ? data_->skipListExMaxLevel : 0; }
int DaemonConfig::SkipListExProb() const { return data_ ? data_->skipListExProb : 0; }
int DaemonConfig::SkipListExMaxNodeCount() const { return data_ ? data_->skipListExMaxNodeCount : 0; }
int DaemonConfig::PcListHashCount() const { return data_ ? data_->pcListHashCount : 0; }
int DaemonConfig::RankingListUpdatePeriod() const { return data_ ? data_->rankingListUpdatePeriod : 0; }
int DaemonConfig::AccumulateSeasonInterimScorePeriod() const {
    return data_ ? data_->accumulateSeasonInterimScorePeriod : 0;
}

} // namespace blood
