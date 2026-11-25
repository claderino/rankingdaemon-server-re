// datareader - table loader (original: DataReaderImpl.cpp, sub_498B0 / sub_49F70).
#include "DataReader.h"

SOURCE_FILE("DataReader.cpp");

namespace ranking {
namespace datareader {
namespace XmlDataTableReader {

DataReaderXml::DataReaderXml() { version_[0] = 0; }

bool DataReaderXml::LoadTable(blood::IXmlDoc* doc, AssociativeTable* table) {
    if (!doc || !table) return false;
    blood::IXmlElement* root = doc->GetRootElement();
    if (!root) return false;
    const wchar_t* version = root->GetAttribute(L"version");
    wcscpy_s(version_, 32, version ? version : kDataVersion);
    const wchar_t* rootName = root->GetName();
    if (!rootName || (_wcsicmp(rootName, L"table") != 0 &&
                      _wcsicmp(rootName, L"rankingrewardgroup") != 0)) return false;
    ElReader reader;
    reader.Initialize(NULL);
    int records = 0;
    for (blood::IXmlElement* child = root->GetFirstChildElement(); child;
         child = child->GetNextSiblingElement()) {
        const wchar_t* name = child->GetName();
        if (!name || (_wcsicmp(name, L"record") != 0 &&
                      _wcsicmp(name, L"rankingreward") != 0)) continue;
        RewardGroupRecord* record = new RewardGroupRecord();
        if (!reader.ReadRecord(child, record)) {
            delete record;
            DataReaderLog(1, 0x1, L"failed to read reward group record");
            return false;
        }
        table->Insert(record);
        ++records;
    }
    table->FixupRewardGroups();
    DataReaderLog(1, 0x2, L"reward group records:%d", records);
    return true;
}

} // namespace XmlDataTableReader
} // namespace datareader
} // namespace ranking
