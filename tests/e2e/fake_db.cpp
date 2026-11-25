// Fake ODBC layer - see fake_db.h.
#include "fake_db.h"

#include <map>
#include <stdio.h>

namespace faketest {

static std::map<std::wstring, ProcScript> g_scripts;
static std::vector<Call> g_calls;
static std::vector<blood::DbTransaction*> g_pool;

// State the fake keeps for a transaction (the class itself is the frozen Db.h declaration).
struct State {
    std::wstring sql;
    struct Param { int index; int ioType; void* value; int bufferLen; int cType; SQLLEN* indicator; };
    struct Col { int column; int cType; void* buffer; int bufferLen; SQLLEN* indicator; };
    std::vector<Param> params;
    std::vector<Col> cols;
    int fetchIndex;
    bool executed;
    State() : fetchIndex(0), executed(false) {}
};
static std::map<blood::DbTransaction*, State> g_state;

static State& S(blood::DbTransaction* tx) { return g_state[tx]; }

static void DefaultScripts() {
    g_scripts.clear();
    // usp_LoadLastAccumulateSeasonScoreTaskTime: (timestamp, description)
    ProcScript& last = g_scripts[L"usp_LoadLastAccumulateSeasonScoreTaskTime"];
    last.rows.push_back(Row());
    // Everything else: success, no rows - tests add rows they need.
}

void Reset() {
    g_calls.clear();
    DefaultScripts();
}

ProcScript& Script(const wchar_t* procName) { return g_scripts[procName]; }
const std::vector<Call>& Calls() { return g_calls; }

std::string DumpCalls() {
    std::string out;
    for (size_t i = 0; i < g_calls.size(); ++i) {
        char line[2048];
        std::string sql(g_calls[i].sql.begin(), g_calls[i].sql.end());
        sprintf_s(line, "%u: %s", (unsigned)i, sql.c_str());
        out += line;
        for (std::map<int, Value>::const_iterator it = g_calls[i].inputs.begin(); it != g_calls[i].inputs.end(); ++it) {
            char item[256];
            if (it->second.kind == Value::Str) {
                std::string s(it->second.str.begin(), it->second.str.end());
                sprintf_s(item, "  p%d=\"%s\"", it->first, s.c_str());
            } else {
                sprintf_s(item, "  p%d=%lld", it->first, it->second.num);
            }
            out += item;
        }
        out += "\n";
    }
    return out;
}

// Writes a scripted value into a bound buffer according to its C type.
static void StoreValue(const Value& v, void* buffer, int bufferLen, int cType, SQLLEN* indicator) {
    if (!buffer) return;
    switch (cType) {
        case SQL_C_SLONG: if (v.kind != Value::Null) *static_cast<SQLINTEGER*>(buffer) = (SQLINTEGER)v.num; break;
        case SQL_C_SSHORT: if (v.kind != Value::Null) *static_cast<SQLSMALLINT*>(buffer) = (SQLSMALLINT)v.num; break;
        case SQL_C_SBIGINT: if (v.kind != Value::Null) *static_cast<SQLBIGINT*>(buffer) = (SQLBIGINT)v.num; break;
        case SQL_C_BIT: if (v.kind != Value::Null) *static_cast< unsigned char*>(buffer) = (unsigned char)(v.num ? 1 : 0); break;
        case SQL_C_WCHAR: {
            if (v.kind == Value::Null) { if (bufferLen >= 2) *static_cast<wchar_t*>(buffer) = 0; break; }
            int cap = bufferLen / sizeof(wchar_t) - 1;
            if (cap < 0) break;
            wcsncpy_s(static_cast<wchar_t*>(buffer), cap + 1, v.str.c_str(), _TRUNCATE);
            break;
        }
        case SQL_C_TYPE_TIMESTAMP: {
            SQL_TIMESTAMP_STRUCT ts;
            memset(&ts, 0, sizeof(ts));
            if (v.kind == Value::Time) {
                struct tm t;
                __time64_t tt = (__time64_t)v.num;
                _localtime64_s(&t, &tt);
                ts.year = (SQLSMALLINT)(t.tm_year + 1900); ts.month = (SQLUSMALLINT)(t.tm_mon + 1); ts.day = (SQLUSMALLINT)t.tm_mday;
                ts.hour = (SQLUSMALLINT)t.tm_hour; ts.minute = (SQLUSMALLINT)t.tm_min; ts.second = (SQLUSMALLINT)t.tm_sec;
            }
            memcpy(buffer, &ts, sizeof(ts) <= (size_t)bufferLen ? sizeof(ts) : (size_t)bufferLen);
            break;
        }
        default: break;
    }
    if (indicator) *indicator = (v.kind == Value::Null) ? SQL_NULL_DATA : 0;
}

// Reads an input parameter value for the call log.
static Value LoadValue(const void* buffer, int cType, SQLLEN indicator) {
    Value v;
    if (!buffer || indicator == SQL_NULL_DATA) return v;
    switch (cType) {
        case SQL_C_SLONG: return Value::Int_(*static_cast<const SQLINTEGER*>(buffer));
        case SQL_C_SSHORT: return Value::Short_(*static_cast<const SQLSMALLINT*>(buffer));
        case SQL_C_SBIGINT: return Value::Big_(*static_cast<const SQLBIGINT*>(buffer));
        case SQL_C_BIT: return Value::Bit_(*static_cast<const unsigned char*>(buffer));
        case SQL_C_WCHAR: return Value::Str_(static_cast<const wchar_t*>(buffer));
        case SQL_C_TYPE_TIMESTAMP: {
            SQL_TIMESTAMP_STRUCT ts;
            memcpy(&ts, buffer, sizeof(ts));
            struct tm t;
            memset(&t, 0, sizeof(t));
            t.tm_year = ts.year - 1900; t.tm_mon = ts.month - 1; t.tm_mday = ts.day;
            t.tm_hour = ts.hour; t.tm_min = ts.minute; t.tm_sec = ts.second;
            v.kind = Value::Time; v.num = (long long)_mktime64(&t);
            return v;
        }
        default: return v;
    }
}

static ProcScript* FindScript(const std::wstring& sql) {
    for (std::map<std::wstring, ProcScript>::iterator it = g_scripts.begin(); it != g_scripts.end(); ++it) {
        if (sql.find(it->first) != std::wstring::npos) return &it->second;
    }
    return NULL;
}

} // namespace faketest

// ---------------------------------------------------------------------------------------------
// blood::Db API
// ---------------------------------------------------------------------------------------------
namespace blood {

bool DbTransaction::Prepare(const wchar_t* sql) {
    faketest::State& st = faketest::S(this);
    if (!stmt) return false;
    if (prepared) return false;
    st.sql = sql ? sql : L"";
    st.params.clear(); st.cols.clear(); st.fetchIndex = 0; st.executed = false;
    prepared = true;
    return true;
}

bool DbTransaction::BindParam(int index, int ioType, void* value, int bufferLen, int columnSize, int sqlType, int cType,
                              SQLLEN* indicator) {
    faketest::State& st = faketest::S(this);
    if (!prepared) return false;
    faketest::State::Param p;
    p.index = index; p.ioType = ioType; p.value = value; p.bufferLen = bufferLen; p.cType = cType; p.indicator = indicator;
    st.params.push_back(p);
    paramReset = true;
    return true;
}

bool DbTransaction::BindCol(int column, int cType, void* buffer, int bufferLen, SQLLEN* indicator) {
    faketest::State& st = faketest::S(this);
    if (!prepared) return false;
    faketest::State::Col c;
    c.column = column; c.cType = cType; c.buffer = buffer; c.bufferLen = bufferLen; c.indicator = indicator;
    st.cols.push_back(c);
    colsBound = true;
    return true;
}

bool DbTransaction::Execute() {
    faketest::State& st = faketest::S(this);
    if (!prepared) return false;
    faketest::ProcScript* script = faketest::FindScript(st.sql);
    st.executed = true;
    st.fetchIndex = 0;

    // Log the call with its input parameters.
    faketest::Call call;
    call.sql = st.sql;
    for (size_t i = 0; i < st.params.size(); ++i) {
        const faketest::State::Param& p = st.params[i];
        if (p.index < 2) continue;                        // ?=1 is the return value
        if (p.ioType == SQL_PARAM_INPUT || p.ioType == SQL_PARAM_INPUT_OUTPUT)
            call.inputs[p.index] = faketest::LoadValue(p.value, p.cType, p.indicator ? *p.indicator : 0);
    }
    faketest::g_calls.push_back(call);

    // Return value (?=1) and scripted output parameters.
    if (script) {
        for (size_t i = 0; i < st.params.size(); ++i) {
            const faketest::State::Param& p = st.params[i];
            if (p.index == 1 && p.ioType != SQL_PARAM_INPUT) {
                faketest::StoreValue(faketest::Value::Int_(script->returnValue), p.value, p.bufferLen, p.cType, p.indicator);
            } else if (p.ioType == SQL_PARAM_OUTPUT || p.ioType == SQL_PARAM_INPUT_OUTPUT) {
                std::map<int, faketest::Value>::const_iterator o = script->outputs.find(p.index);
                if (o != script->outputs.end()) faketest::StoreValue(o->second, p.value, p.bufferLen, p.cType, p.indicator);
            }
        }
    }
    return true;
}

int DbTransaction::Fetch() {
    faketest::State& st = faketest::S(this);
    if (!st.executed) return -1;
    faketest::ProcScript* script = faketest::FindScript(st.sql);
    if (!script || st.fetchIndex >= (int)script->rows.size()) return 0;
    const faketest::Row& row = script->rows[st.fetchIndex++];
    for (size_t i = 0; i < st.cols.size(); ++i) {
        const faketest::State::Col& c = st.cols[i];
        faketest::Value none;
        const faketest::Value& v = (c.column >= 1 && c.column <= (int)row.size()) ? row[c.column - 1] : none;
        faketest::StoreValue(v, c.buffer, c.bufferLen, c.cType, c.indicator);
    }
    return 1;
}

namespace Db {

static std::wstring g_connectionString;

bool Init(const wchar_t* connectionString) {
    g_connectionString = connectionString ? connectionString : L"";
    return true;
}

void CloseAll(unsigned dbId) {
    for (size_t i = 0; i < faketest::g_pool.size(); ++i) delete faketest::g_pool[i];
    faketest::g_pool.clear();
}

DbTransaction* AcquireTransaction(int dbId) {
    if (dbId < 1) return NULL;
    DbTransaction* tx;
    if (!faketest::g_pool.empty()) {
        tx = faketest::g_pool.back();
        faketest::g_pool.pop_back();
    } else {
        tx = new DbTransaction();
        tx->stmt = (SQLHSTMT)1;                       // non-NULL: "connected"
    }
    tx->prepared = tx->colsBound = tx->paramReset = false;
    faketest::S(tx) = faketest::State();
    return tx;
}

void ReleaseTransaction(DbTransaction* tx) {
    if (!tx) return;
    tx->prepared = tx->colsBound = tx->paramReset = false;
    faketest::g_state.erase(tx);
    faketest::g_pool.push_back(tx);
}

time_t TimestampToTime(const SQL_TIMESTAMP_STRUCT& ts) {
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = ts.year - 1900; t.tm_mon = ts.month - 1; t.tm_mday = ts.day;
    t.tm_hour = ts.hour; t.tm_min = ts.minute; t.tm_sec = ts.second;
    return (time_t)_mktime64(&t);
}

void TimeToTimestamp(time_t t, SQL_TIMESTAMP_STRUCT* ts) {
    struct tm lt;
    __time64_t tt = (__time64_t)t;
    memset(&lt, 0, sizeof(lt));
    _localtime64_s(&lt, &tt);
    memset(ts, 0, sizeof(*ts));
    ts->year = (SQLSMALLINT)(lt.tm_year + 1900); ts->month = (SQLUSMALLINT)(lt.tm_mon + 1); ts->day = (SQLUSMALLINT)lt.tm_mday;
    ts->hour = (SQLUSMALLINT)lt.tm_hour; ts->minute = (SQLUSMALLINT)lt.tm_min; ts->second = (SQLUSMALLINT)lt.tm_sec;
}

const wchar_t* ConnectionString() { return g_connectionString.c_str(); }

} // namespace Db

} // namespace blood
