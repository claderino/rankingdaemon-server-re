// Fake ODBC layer for end-to-end tests of the reconstructed RankingDaemon.
//
// The test build links this file INSTEAD of RankingDaemon\src\BloodLib\Db.cpp: it implements the
// same blood::Db API without SQL Server. Every stored-procedure call is recorded (SQL text, input
// parameter values) and answers with scripted rows / return values, so the daemon's behaviour can
// be driven and asserted without touching any database.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "../../RankingDaemon/src/BloodLib/Db.h"

namespace faketest {

// One value of a scripted result row / output parameter.
struct Value {
    enum Kind { Null, Int, Short, Big, Str, Time, Bit } kind;
    long long num;          // Int / Short / Big / Bit (0/1) / Time (epoch seconds)
    std::wstring str;
    Value() : kind(Null), num(0) {}
    static Value Int_(long long v) { Value x; x.kind = Int; x.num = v; return x; }
    static Value Short_(long long v) { Value x; x.kind = Short; x.num = v; return x; }
    static Value Big_(long long v) { Value x; x.kind = Big; x.num = v; return x; }
    static Value Str_(const wchar_t* v) { Value x; x.kind = Str; x.str = v; return x; }
    static Value Time_(long long epoch) { Value x; x.kind = Time; x.num = epoch; return x; }
    static Value Bit_(long long v) { Value x; x.kind = Bit; x.num = v ? 1 : 0; return x; }
};
typedef std::vector<Value> Row;

// Script of one stored procedure: return value (parameter ?=1), rows, extra output parameters.
struct ProcScript {
    int returnValue;            // written to the ?=1 OUTPUT int (default 0)
    std::vector<Row> rows;      // returned by successive Fetch() calls
    std::map<int, Value> outputs;   // other OUTPUT parameters by parameter index (2..n)
    ProcScript() : returnValue(0) {}
};

// One recorded call: SQL text and the INPUT parameter values by index (2..n).
struct Call {
    std::wstring sql;
    std::map<int, Value> inputs;
};

void Reset();                                      // clears scripts (installs defaults), calls
ProcScript& Script(const wchar_t* procName);       // e.g. L"usp_LoadActivatedSeason"
const std::vector<Call>& Calls();
std::string DumpCalls();                           // one line per call, for test output

} // namespace faketest
