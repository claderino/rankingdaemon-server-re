// Ranking - static data of the ranking service (original: DataManager.cpp, sub_02CC0 / sub_02F40 /
// sub_030B0 / sub_03280). The only loaded table is <data-path>\RankingRewardGroupData*.xml.
#include "../DataReader/AssociativeTable.h"
#include "../DataReader/DataReader.h"

#include "DataManager.h"

SOURCE_FILE("DataManager.cpp");

namespace ranking {

namespace {
DataManager* g_dataManager = NULL;
const wchar_t* const kTableName = L"rankingrewardgroup";
}

struct DataManager::Impl {
    blood::XmlReaderApi xmlApi;
    blood::IXmlReader* xml;
    datareader::XmlDataTableReader::DataReaderXml loader;
    datareader::AssociativeTable table;

    Impl() : xml(NULL) { memset(&xmlApi, 0, sizeof(xmlApi)); }
};

DataManager::DataManager() : impl_(new Impl()) {}
DataManager::~DataManager() { delete impl_; impl_ = NULL; }

DataManager* DataManager::Create() {
    if (g_dataManager) return g_dataManager;
    g_dataManager = new DataManager();
    return g_dataManager;
}

const wchar_t* DataManager::DataVersion() const {
    // The binary's descriptor word pair prints 0.5; the live XML declares 0.6 and still loads.
    return L"rankingrewardgroup 0.5";
}

bool DataManager::LoadData(const wchar_t* dataPath) {
    static const wchar_t* func = L"DataManager::LoadData";
    if (!dataPath) return false;

    // sub_030B0: load XmlReader_sv64.dll, check its interface version, init the reader.
    if (!blood::XmlReader_Open(&impl_->xmlApi)) {
        LOG(0, 0x106, L"failed to load xml reader library., module:%s",
            L"datamanager", func, blood::kXmlReaderDllName);
        return false;
    }
    const wchar_t* loadedVersion = NULL;
    if (!blood::XmlReader_CheckVersion(impl_->xmlApi, &loadedVersion)) {
        datareader::DataReaderLog(2, 0x10f,
            L"xml reader version invalid, loaded:%s, required:%s",
            loadedVersion ? loadedVersion : L"", blood::kXmlReaderRequiredVersion);
        blood::XmlReader_Close(&impl_->xmlApi);
        return false;
    }
    impl_->xml = impl_->xmlApi.CreateXmlReader();
    if (!impl_->xml || !impl_->xml->Init(NULL, NULL, 0)) {
        LOG(0, 0x10f, L"failed to initialize xml reader., module:%s",
            L"datamanager", func, blood::kXmlReaderDllName);
        if (impl_->xml) impl_->xmlApi.DestroyXmlReader(impl_->xml);
        impl_->xml = NULL;
        blood::XmlReader_Close(&impl_->xmlApi);
        return false;
    }

    // The DLL enumerates the wildcard itself; this reconstruction walks the data directory with
    // FindFirstFileW and feeds each file to IXmlReader::ReadFile (same resulting table).
    wchar_t wildcard[MAX_PATH];
    const size_t length = wcslen(dataPath);
    if (length + 32 >= MAX_PATH) { blood::XmlReader_Close(&impl_->xmlApi); return false; }
    wcscpy_s(wildcard, MAX_PATH, dataPath);
    if (length > 0 && dataPath[length - 1] != L'\\' && dataPath[length - 1] != L'/') {
        wcscat_s(wildcard, MAX_PATH, L"\\");
    }
    wcscat_s(wildcard, MAX_PATH, L"RankingRewardGroupData*.xml");

    bool loaded = false;
    WIN32_FIND_DATAW findData;
    HANDLE find = FindFirstFileW(wildcard, &findData);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            wchar_t path[MAX_PATH];
            wcscpy_s(path, MAX_PATH, dataPath);
            const size_t n = wcslen(dataPath);
            if (n > 0 && dataPath[n - 1] != L'\\' && dataPath[n - 1] != L'/') {
                wcscat_s(path, MAX_PATH, L"\\");
            }
            wcscat_s(path, MAX_PATH, findData.cFileName);
            blood::IXmlDoc* doc = impl_->xml->ReadFile(path);
            if (!doc || !doc->IsValid()) {
                datareader::DataReaderLog(2, 0x30b0, L"failed to load data file, file:%s", path);
                if (doc) impl_->xml->DestroyDoc(doc);
                continue;
            }
            if (impl_->loader.LoadTable(doc, &impl_->table)) {
                loaded = true;
                // "data %s %d.%d" (the table library checks the XML version attribute). The live
                // file's 0.6 is newer than the compiled descriptor's 0.5, which the original
                // accepts, so older versions are the only failures here.
                int fileMajor = 0, fileMinor = 0;
                int wantMajor = 0, wantMinor = 0;
                if (datareader::ElReader::ParseVersion(impl_->loader.Version(), &fileMajor, &fileMinor) &&
                    datareader::ElReader::ParseVersion(
                        datareader::XmlDataTableReader::kDataVersion, &wantMajor, &wantMinor) &&
                    (fileMajor < wantMajor ||
                     (fileMajor == wantMajor && fileMinor < wantMinor))) {
                    datareader::DataReaderLog(1, 0x498b0,
                        L"data version mismatch, table:%s, loaded:%d.%d, required:%d.%d",
                        kTableName, fileMajor, fileMinor, wantMajor, wantMinor);
                    loaded = false;
                }
            }
            impl_->xml->DestroyDoc(doc);
        } while (FindNextFileW(find, &findData));
        FindClose(find);
    }

    if (!loaded) {
        datareader::DataReaderLog(2, 0x03280, L"no ranking reward group table loaded, path:%s", dataPath);
    }
    impl_->table.FixupRewardGroups();   // sub_03280
    impl_->xmlApi.DestroyXmlReader(impl_->xml);
    impl_->xml = NULL;
    blood::XmlReader_Close(&impl_->xmlApi);
    return true;
}

const RankingRewardGroup* DataManager::FindRewardGroup(u16 rewardGroupId) const {
    const datareader::RewardGroupRecord* record = impl_->table.FindByKey(rewardGroupId);
    return record ? &record->group : NULL;
}

} // namespace ranking
