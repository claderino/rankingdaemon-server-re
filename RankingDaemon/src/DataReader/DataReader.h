// Private header of the reconstructed datareader library: the table/record loader
// (original: DataReaderImpl.cpp, sub_498B0 / sub_49F70). The table and element-reader classes
// are declared in AssociativeTable.h and ElReader.h.
#pragma once
#include "AssociativeTable.h"
#include "ElReader.h"

namespace ranking {
namespace datareader {
namespace XmlDataTableReader {

// Version declared by RankingRewardGroupData.xml (the compiled descriptor word pair is 0.5).
const wchar_t* const kDataVersion = L"0.6";

class DataReaderXml {
public:
    DataReaderXml();
    bool LoadTable(blood::IXmlDoc* doc, ranking::datareader::AssociativeTable* table);
    const wchar_t* Version() const { return version_; }
private:
    wchar_t version_[32];
    DataReaderXml(const DataReaderXml&);
    DataReaderXml& operator=(const DataReaderXml&);
};

} // namespace XmlDataTableReader
} // namespace datareader
} // namespace ranking
