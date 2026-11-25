// datareader - schema-driven element reader (original: ElReaderImpl.cpp, sub_4F4D0 / sub_4EA00 /
// sub_4ED70) and the "[datareader], %s" log callback wrapper.
#include "ElReader.h"

SOURCE_FILE("ElReader.cpp");

namespace ranking {
namespace datareader {

namespace {
const wchar_t* Attribute(blood::IXmlElement* element, const wchar_t* name) {
    if (!element || !name) return NULL;
    return element->GetAttribute(name);
}

bool ParseInt(const wchar_t* text, int minValue, int maxValue, int* out) {
    if (!text || !out) return false;
    const wchar_t* p = text;
    while (*p == L' ') ++p;
    bool negative = false;
    if (*p == L'+' || *p == L'-') { negative = (*p == L'-'); ++p; }
    if (*p < L'0' || *p > L'9') return false;
    i64 value = 0;
    for (; *p >= L'0' && *p <= L'9'; ++p) value = value * 10 + (*p - L'0');
    if (negative) value = -value;
    if (value < minValue || value > maxValue) return false;
    *out = static_cast<int>(value);
    return true;
}
} // namespace

void DataReaderLog(int libraryLevel, int line, const wchar_t* format, ...) {
    // Level mapping of the daemon's log callback (sub_02C40): 0->2, 1->1, 2->0.
    const int level = (libraryLevel == 0) ? 2 : ((libraryLevel == 1) ? 1 : 0);
    wchar_t text[1024];
    va_list ap;
    va_start(ap, format);
    _vsnwprintf_s(text, 1024, format, ap);
    va_end(ap);
    blood::LogWrite(level, L"DataManager.cpp", line, L"[datareader], %s",
                    L"datareader", L"DataReaderLog", text);
}

ElReader::ElReader() : xml_(NULL) {}
ElReader::~ElReader() {}

bool ElReader::Initialize(blood::IXmlReader* xml) { xml_ = xml; return true; }

bool ElReader::ParseVersion(const wchar_t* text, int* major, int* minor) {
    if (!text || !major || !minor) return false;
    const wchar_t* dot = wcschr(text, L'.');
    if (!dot) return false;
    return ParseInt(text, -32768, 32767, major) && ParseInt(dot + 1, -32768, 32767, minor);
}

bool ElReader::ReadRecord(blood::IXmlElement* element, RewardGroupRecord* record) {
    if (!element || !record) return false;
    int id = 0;
    const wchar_t* text = Attribute(element, L"reward-group-id");
    if (!text) text = Attribute(element, L"rankingrewardgroup-id");
    if (!text || !ParseInt(text, -32768, 32767, &id)) return false;
    record->group.rewardGroupId = static_cast<u16>(id);
    int dataCount = 0;
    for (int tier = 1; tier <= 20; ++tier) {
        wchar_t name[64];
        swprintf_s(name, 64, L"reward-group-top-%d", tier);
        text = Attribute(element, name);
        if (!text) { swprintf_s(name, 64, L"rankingrewardgroup-top-%d", tier); text = Attribute(element, name); }
        if (text) ParseInt(text, 0, 100000, &record->group.top[tier - 1]);
        swprintf_s(name, 64, L"reward-group-bottom-%d", tier);
        text = Attribute(element, name);
        if (!text) { swprintf_s(name, 64, L"rankingrewardgroup-bottom-%d", tier); text = Attribute(element, name); }
        if (text) ParseInt(text, 0, 100000, &record->group.bottom[tier - 1]);
        swprintf_s(name, 64, L"reward-data-%d", tier);
        text = Attribute(element, name);
        if (!text) { swprintf_s(name, 64, L"rankingreward-data-%d", tier); text = Attribute(element, name); }
        if (text && *text) {
            const size_t len = wcslen(text) + 1;
            record->data[tier - 1] = new wchar_t[len];
            wcscpy_s(record->data[tier - 1], len, text);
            ++dataCount;
        }
    }
    record->dataCount = dataCount;
    record->group.count = 0;   // fixed up after the whole table is loaded
    return true;
}

} // namespace datareader
} // namespace ranking
