// Datareader - schema-driven element reader (original: ElReaderImpl.cpp).
// Only the "rankingrewardgroup" descriptor is relevant to this daemon; its columns are
// reward-group-id (u16 key), reward-group-top-1..20 / -bottom-1..20 (i32, 0..100000) and
// reward-data-1..20 (wide strings). Attribute names are matched case-insensitively.
#pragma once
#include "../BloodLib/XmlReader.h"
#include "AssociativeTable.h"

namespace ranking {
namespace datareader {

// Library log callback (sub_02C40). Library level 0/1/2 maps to LogWrite level 2/1/0 and the
// formatted payload is emitted with the verbatim wrapper L"[datareader], %s".
void DataReaderLog(int libraryLevel, int line, const wchar_t* format, ...);

class ElReader {
public:
    ElReader();
    ~ElReader();

    bool Initialize(blood::IXmlReader* xml);

    // Reads one <record> element into `record`. Returns false on a missing key or an
    // out-of-range numeric value (the original's ConvertValue applies the column ranges).
    bool ReadRecord(blood::IXmlElement* element, RewardGroupRecord* record);

    // sub_4B490: "<major>.<minor>" -> two decimal shorts.
    static bool ParseVersion(const wchar_t* text, int* major, int* minor);

private:
    blood::IXmlReader* xml_;            // schema source, kept for the lifetime of the reader
};

} // namespace datareader
} // namespace ranking
