// Standalone Winsock client for the RankingDaemon end-to-end wire test.
// Packet fields use BloodLib's ComposeFormat/DecomposeFormat engine.
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "../../RankingDaemon/src/BloodLib/BloodLib.h"
#include "../../RankingDaemon/src/BloodLib/PacketFormat.h"

#include <sql.h>
#include <sqlext.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "odbc32.lib")
#pragma comment(lib, "odbccp32.lib")

SOURCE_FILE("e2e_client.cpp");

namespace {

using blood::u8;
using blood::u16;
using blood::u32;
using blood::u64;
using blood::i32;

const u16 kSelftestPort = 22699;
const int kMaxWirePacket = blood::kMaxPacketSize;
const u32 kMaxAssembledPacket = 16u * 1024u * 1024u;
const char* const kTestCert = "C:/serverside_re/ranking/tests/e2e/cert-test.cfg";

u16 g_gamePort = 0;
u16 g_infoGatePort = 0;
u16 g_managePort = 0;
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* name, const char* detail) {
    ++g_checks;
    if (!ok) ++g_failures;
    printf("CHECK %s: %s", name, ok ? "PASS" : "FAIL");
    if (detail && detail[0]) printf(" %s", detail);
    printf("\n");
}

void Checkf(bool ok, const char* name, const char* format, ...) {
    char detail[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(detail, sizeof(detail), format, args);
    va_end(args);
    Check(ok, name, detail);
}

void Summary() {
    if (g_failures == 0) printf("PASS %d/%d\n", g_checks, g_checks);
    else printf("FAIL\n");
}

u16 Load16(const u8* data) {
    u16 value;
    memcpy(&value, data, sizeof(value));
    return value;
}

u32 Load32(const u8* data) {
    u32 value;
    memcpy(&value, data, sizeof(value));
    return value;
}

void Store16(u8* data, u16 value) {
    memcpy(data, &value, sizeof(value));
}

class Socket {
public:
    Socket() : value_(INVALID_SOCKET) {}
    explicit Socket(SOCKET value) : value_(value) {}
    ~Socket() { Close(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    SOCKET get() const { return value_; }
    bool IsOpen() const { return value_ != INVALID_SOCKET; }
    void Set(SOCKET value) {
        Close();
        value_ = value;
    }
    void Close() {
        if (value_ != INVALID_SOCKET) {
            closesocket(value_);
            value_ = INVALID_SOCKET;
        }
    }
private:
    SOCKET value_;
};

Socket g_gameSocket;

enum class IoResult { Ok, Timeout, Closed, Error, Protocol };

const char* IoText(IoResult result) {
    switch (result) {
    case IoResult::Ok: return "ok";
    case IoResult::Timeout: return "timeout";
    case IoResult::Closed: return "closed";
    case IoResult::Error: return "socket error";
    case IoResult::Protocol: return "protocol error";
    }
    return "unknown";
}

u64 RemainingMillis(u64 deadline) {
    const u64 now = GetTickCount64();
    return now >= deadline ? 0 : deadline - now;
}

IoResult WaitFor(SOCKET socket, bool read, u64 deadline, int& socketError) {
    for (;;) {
        const u64 remaining = RemainingMillis(deadline);
        if (remaining == 0) return IoResult::Timeout;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket, &set);
        timeval timeout;
        timeout.tv_sec = static_cast<long>(remaining / 1000u);
        timeout.tv_usec = static_cast<long>((remaining % 1000u) * 1000u);
        const int selected = select(0, read ? &set : NULL, read ? NULL : &set, NULL, &timeout);
        if (selected > 0) return IoResult::Ok;
        if (selected == 0) return IoResult::Timeout;
        socketError = WSAGetLastError();
        if (socketError == WSAEINTR) continue;
        return IoResult::Error;
    }
}

IoResult ReadExact(SOCKET socket, u8* data, int size, u64 deadline, int& socketError) {
    int done = 0;
    while (done < size) {
        socketError = 0;
        const IoResult ready = WaitFor(socket, true, deadline, socketError);
        if (ready != IoResult::Ok) return ready;
        const int received = recv(socket, reinterpret_cast<char*>(data + done), size - done, 0);
        if (received == 0) return IoResult::Closed;
        if (received == SOCKET_ERROR) {
            socketError = WSAGetLastError();
            if (socketError == WSAEINTR || socketError == WSAEWOULDBLOCK) continue;
            return IoResult::Error;
        }
        done += received;
    }
    return IoResult::Ok;
}

IoResult SendAll(SOCKET socket, const u8* data, int size, u64 deadline, int& socketError) {
    int done = 0;
    while (done < size) {
        socketError = 0;
        const IoResult ready = WaitFor(socket, false, deadline, socketError);
        if (ready != IoResult::Ok) return ready;
        const int sent = send(socket, reinterpret_cast<const char*>(data + done), size - done, 0);
        if (sent == SOCKET_ERROR) {
            socketError = WSAGetLastError();
            if (socketError == WSAEINTR || socketError == WSAEWOULDBLOCK) continue;
            return IoResult::Error;
        }
        if (sent == 0) return IoResult::Closed;
        done += sent;
    }
    return IoResult::Ok;
}

bool ConnectTcp(u16 port, Socket& socket, char* error, int errorSize) {
    SOCKET raw = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (raw == INVALID_SOCKET) {
        snprintf(error, static_cast<size_t>(errorSize), "socket failed wsae=%d", WSAGetLastError());
        return false;
    }
    sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (InetPtonA(AF_INET, "127.0.0.1", &address.sin_addr) != 1 ||
        ::connect(raw, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
        snprintf(error, static_cast<size_t>(errorSize), "connect 127.0.0.1:%u failed wsae=%d",
                 static_cast<unsigned>(port), WSAGetLastError());
        closesocket(raw);
        return false;
    }
    socket.Set(raw);
    return true;
}

bool SendFormat(SOCKET socket, const char* format, ...) {
    u8 packet[kMaxWirePacket];
    va_list args;
    va_start(args, format);
    const u16 fields = blood::ComposeFormatV(packet + 2, kMaxWirePacket - 2, format, 0, args);
    va_end(args);
    if (fields == 0 || fields + 2 > kMaxWirePacket) return false;
    Store16(packet, static_cast<u16>(fields + 2));
    int socketError = 0;
    return SendAll(socket, packet, fields + 2, GetTickCount64() + 5000u, socketError) == IoResult::Ok;
}

IoResult ReceiveRaw(SOCKET socket, std::vector<u8>& raw, DWORD timeoutMs, int& socketError) {
    raw.clear();
    u8 header[2];
    const u64 deadline = GetTickCount64() + timeoutMs;
    IoResult result = ReadExact(socket, header, 2, deadline, socketError);
    if (result != IoResult::Ok) return result;
    const u16 length = Load16(header);
    if (length < 4 || length > kMaxWirePacket) return IoResult::Protocol;
    raw.resize(length);
    memcpy(&raw[0], header, 2);
    return ReadExact(socket, &raw[2], length - 2, deadline, socketError);
}

bool IsFragmentCommand(u16 command, const u16* commands, int commandCount) {
    for (int i = 0; i < commandCount; ++i) {
        if (commands[i] == command) return true;
    }
    return false;
}

IoResult ExpandFirstFragment(SOCKET socket, const std::vector<u8>& first,
                            std::vector<u8>& message, u64 deadline, int& socketError) {
    const u32 total = Load32(&first[4]);
    const u32 firstPayload = static_cast<u32>(first.size() - 8);
    if (total < firstPayload || total > kMaxAssembledPacket) return IoResult::Protocol;

    message.assign(static_cast<size_t>(total) + 2, 0);
    memcpy(&message[2], &first[2], 2);
    if (firstPayload != 0) memcpy(&message[4], &first[8], firstPayload);
    if (total == firstPayload) return IoResult::Ok;

    const u16 command = Load16(&first[2]);
    u32 accumulated = firstPayload;
    while (accumulated < total) {
        const u64 remaining = RemainingMillis(deadline);
        if (remaining == 0) return IoResult::Timeout;
        std::vector<u8> fragment;
        const IoResult result = ReceiveRaw(socket, fragment, static_cast<DWORD>(remaining), socketError);
        if (result != IoResult::Ok) return result;
        if (fragment.size() < 8 || Load16(&fragment[2]) != command) return IoResult::Protocol;
        const u32 flag = Load32(&fragment[4]);
        if (flag != 0u && flag != 0xFFFFFFFFu) return IoResult::Protocol;
        const u32 payload = static_cast<u32>(fragment.size() - 8);
        if (payload > total - accumulated) return IoResult::Protocol;
        if (payload != 0) memcpy(&message[4 + accumulated], &fragment[8], payload);
        accumulated += payload;
        if (flag == 0u) return accumulated == total ? IoResult::Ok : IoResult::Protocol;
    }
    return IoResult::Protocol;
}

IoResult ReceiveMessage(SOCKET socket, std::vector<u8>& message, DWORD timeoutMs,
                        const u16* fragmentCommands, int fragmentCommandCount, int& socketError) {
    std::vector<u8> raw;
    const u64 deadline = GetTickCount64() + timeoutMs;
    IoResult result = ReceiveRaw(socket, raw, timeoutMs, socketError);
    if (result != IoResult::Ok) return result;
    const u16 command = Load16(&raw[2]);
    if (!IsFragmentCommand(command, fragmentCommands, fragmentCommandCount) ||
        raw.size() < 8 || raw.size() != kMaxWirePacket) {
        message = raw;
        return IoResult::Ok;
    }
    const u32 total = Load32(&raw[4]);
    const u32 payload = static_cast<u32>(raw.size() - 8);
    if (total < payload || total > kMaxAssembledPacket) {
        // A plain packet that happens to be full-sized is not a fragment chain.
        message = raw;
        return IoResult::Ok;
    }
    return ExpandFirstFragment(socket, raw, message, deadline, socketError);
}

bool ParseAt(const std::vector<u8>& message, size_t& offset, const char* format, ...) {
    if (message.size() < 4 || offset > message.size() - 2) return false;
    const size_t available = message.size() - 2 - offset;
    if (available > 0x7FFFFFFFu) return false;
    va_list args;
    va_start(args, format);
    const u16 used = blood::DecomposeFormatV(&message[2 + offset], static_cast<int>(available), format, args);
    va_end(args);
    if (used == 0) return false;
    offset += used;
    return true;
}

bool ParseExact(const std::vector<u8>& message, const char* format, ...) {
    if (message.size() < 4) return false;
    va_list args;
    va_start(args, format);
    const u16 used = blood::DecomposeFormatV(&message[2], static_cast<int>(message.size() - 2), format, args);
    va_end(args);
    return used != 0 && static_cast<size_t>(used) == message.size() - 2;
}

bool ParseCode(const std::vector<u8>& message, u16 expectedCommand, u16 expectedCode) {
    u16 command = 0;
    u16 code = 0;
    return ParseExact(message, "hh", &command, &code) &&
           command == expectedCommand && code == expectedCode;
}

bool FirstSnapshotSeason(const std::vector<u8>& message, i32& season) {
    size_t offset = 0;
    u16 command = 0;
    u16 count = 0;
    if (!ParseAt(message, offset, "hC", &command, &count)) {
        offset = 0;
        u32 header = 0;
        if (!ParseAt(message, offset, "hiC", &command, &header, &count)) return false;
    }
    if (command != 2 || count == 0) return false;
    u32 number = 0;
    u16 schedule = 0;
    u32 contents = 0;
    u16 playerType = 0;
    u16 schedules = 0;
    u64 start = 0;
    u64 end = 0;
    u64 expiration = 0;
    if (!ParseAt(message, offset, "ihihqqqC", &number, &schedule, &contents,
                 &playerType, &start, &end, &expiration, &schedules)) return false;
    season = static_cast<i32>(number);
    return true;
}

bool GameHelloAccepted(const std::vector<u8>& message, u16* failureCode) {
    if (message.size() < 4) return false;
    const u16 command = Load16(&message[2]);
    if (command == 2) return true;
    if (command == 3 && failureCode != NULL) return ParseCode(message, 3, 5);
    return false;
}

bool SendGameHello(SOCKET socket, u16 version, u16 clusterId) {
    return SendFormat(socket, "hhh", 1, static_cast<int>(version), static_cast<int>(clusterId));
}

IoResult ReceiveGameHello(SOCKET socket, std::vector<u8>& message, int& socketError) {
    const u16 commands[] = { 2 };
    return ReceiveMessage(socket, message, 5000, commands, 1, socketError);
}

struct RetrieveReply {
    u16 command = 0;
    u16 failReason = 0;
    u64 tid = 0;
    u8 playerType = 0;
    u64 playerId = 0;
    u8 season = 0;
    u32 ranking = 0;
    u32 rankingPerJob = 0;
    u64 primaryScore = 0;
    u64 lastAccumulationTime = 0;
    u32 topRankerRanking = 0;
    wchar_t topRankerName[256] = { 0 };
    u64 topRankerScore = 0;
};

bool ParseRetrieveReply(const std::vector<u8>& message, RetrieveReply& reply) {
    reply = RetrieveReply();
    if (message.size() < 4) return false;
    reply.command = Load16(&message[2]);
    if (reply.command == 7) {
        return ParseExact(message, "hqQqciiqqisq", &reply.command, &reply.tid,
            &reply.playerType, &reply.playerId, &reply.season, &reply.ranking,
            &reply.rankingPerJob, &reply.primaryScore, &reply.lastAccumulationTime,
            &reply.topRankerRanking, reply.topRankerName, 256, &reply.topRankerScore);
    }
    if (reply.command == 8) {
        return ParseExact(message, "hqQqcE", &reply.command, &reply.tid, &reply.playerType,
            &reply.playerId, &reply.season, &reply.failReason);
    }
    return false;
}

bool SendRetrieve(SOCKET socket, u64 tid, u8 playerType, u64 playerId, u8 season) {
    return SendFormat(socket, "hqQqc", 5, tid, static_cast<int>(playerType), playerId,
                      static_cast<int>(season));
}

IoResult ReceiveRetrieve(SOCKET socket, std::vector<u8>& message, int& socketError) {
    return ReceiveMessage(socket, message, 10000, NULL, 0, socketError);
}

u64 UniqueRequestId() {
    return static_cast<u64>(time(NULL)) * 1000000ULL + (GetTickCount64() % 1000000ULL);
}

bool SendInsertScore(SOCKET socket, i32 seasonNumber, u64 requestId) {
    // Exact field order used by the original InsertRankingScoreJob::Initialize call.
    return SendFormat(socket, "hiqqhQqqqchscqss",
        16, seasonNumber, requestId, static_cast<u64>(2001), 7801, 1,
        static_cast<u64>(0), static_cast<u64>(500), static_cast<u64>(3),
        1, 1, L"e2e-player", 5, static_cast<u64>(0), L"", L"e2e");
}

bool ContainsIgnoreCase(const char* text, const char* needle) {
    const size_t needleLength = strlen(needle);
    if (needleLength == 0) return true;
    for (const char* start = text; *start != '\0'; ++start) {
        size_t i = 0;
        while (i < needleLength && start[i] != '\0') {
            char a = start[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == needleLength) return true;
    }
    return false;
}

void OdbcDiagnostic(SQLHANDLE handle, SQLSMALLINT type, char* output, size_t outputSize) {
    SQLCHAR state[SQL_SQLSTATE_SIZE + 1] = { 0 };
    SQLCHAR message[512] = { 0 };
    SQLINTEGER native = 0;
    SQLSMALLINT textLength = 0;
    if (SQLGetDiagRecA(type, handle, 1, state, &native, message, sizeof(message), &textLength) == SQL_SUCCESS) {
        snprintf(output, outputSize, "%s: %s", reinterpret_cast<const char*>(state),
                 reinterpret_cast<const char*>(message));
    } else {
        snprintf(output, outputSize, "ODBC diagnostic unavailable");
    }
}

class OdbcConnection {
public:
    OdbcConnection() : environment_(SQL_NULL_HENV), connection_(SQL_NULL_HDBC) {}
    ~OdbcConnection() {
        if (connection_ != SQL_NULL_HDBC) SQLDisconnect(connection_);
        if (connection_ != SQL_NULL_HDBC) SQLFreeHandle(SQL_HANDLE_DBC, connection_);
        if (environment_ != SQL_NULL_HENV) SQLFreeHandle(SQL_HANDLE_ENV, environment_);
    }
    OdbcConnection(const OdbcConnection&) = delete;
    OdbcConnection& operator=(const OdbcConnection&) = delete;

    bool Open(char* error, size_t errorSize) {
        char raw[1024] = { 0 };
        FILE* file = NULL;
        if (fopen_s(&file, kTestCert, "rb") != 0 || file == NULL) {
            snprintf(error, errorSize, "cannot open %s", kTestCert);
            return false;
        }
        const size_t count = fread(raw, 1, sizeof(raw) - 1, file);
        fclose(file);
        raw[count] = '\0';
        if (!ContainsIgnoreCase(raw, "DATABASE=RankingDB_RE") ||
            ContainsIgnoreCase(raw, "DATABASE=RankingDB;")) {
            snprintf(error, errorSize, "refusing cert without DATABASE=RankingDB_RE");
            return false;
        }
        if (SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HENV, &environment_) != SQL_SUCCESS) {
            snprintf(error, errorSize, "SQLAllocHandle(ENV) failed");
            return false;
        }
        if (SQLSetEnvAttr(environment_, SQL_ATTR_ODBC_VERSION,
                          reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3), 0) != SQL_SUCCESS ||
            SQLAllocHandle(SQL_HANDLE_DBC, environment_, &connection_) != SQL_SUCCESS) {
            OdbcDiagnostic(environment_, SQL_HANDLE_ENV, error, errorSize);
            return false;
        }
        SQLCHAR completed[1024] = { 0 };
        SQLSMALLINT completedLength = 0;
        const SQLRETURN connected = SQLDriverConnectA(connection_, NULL,
            reinterpret_cast<SQLCHAR*>(raw), SQL_NTS, completed, sizeof(completed),
            &completedLength, SQL_DRIVER_NOPROMPT);
        if (connected != SQL_SUCCESS && connected != SQL_SUCCESS_WITH_INFO) {
            OdbcDiagnostic(connection_, SQL_HANDLE_DBC, error, errorSize);
            return false;
        }
        return true;
    }

    int LoadSeasonNumber(char* error, size_t errorSize) {
        SQLHSTMT statement = SQL_NULL_HSTMT;
        if (SQLAllocHandle(SQL_HANDLE_STMT, connection_, &statement) != SQL_SUCCESS) {
            OdbcDiagnostic(connection_, SQL_HANDLE_DBC, error, errorSize);
            return -1;
        }
        const char* query = "SELECT TOP 1 RankingSeasonNumber FROM dbo.RankingSeason "
                            "ORDER BY RankingSeasonNumber DESC";
        if (SQLExecDirectA(statement, reinterpret_cast<SQLCHAR*>(const_cast<char*>(query)), SQL_NTS) != SQL_SUCCESS) {
            OdbcDiagnostic(statement, SQL_HANDLE_STMT, error, errorSize);
            SQLFreeHandle(SQL_HANDLE_STMT, statement);
            return -1;
        }
        SQLINTEGER season = 0;
        SQLLEN indicator = 0;
        if (SQLBindCol(statement, 1, SQL_C_SLONG, &season, sizeof(season), &indicator) != SQL_SUCCESS ||
            SQLFetch(statement) != SQL_SUCCESS) {
            OdbcDiagnostic(statement, SQL_HANDLE_STMT, error, errorSize);
            SQLFreeHandle(SQL_HANDLE_STMT, statement);
            return -1;
        }
        SQLFreeHandle(SQL_HANDLE_STMT, statement);
        return indicator == SQL_NULL_DATA ? 0 : static_cast<int>(season);
    }

    int CountRequestRow(u64 requestId, char* error, size_t errorSize) {
        SQLHSTMT statement = SQL_NULL_HSTMT;
        if (SQLAllocHandle(SQL_HANDLE_STMT, connection_, &statement) != SQL_SUCCESS) {
            OdbcDiagnostic(connection_, SQL_HANDLE_DBC, error, errorSize);
            return -1;
        }
        char query[512];
        snprintf(query, sizeof(query),
            "SELECT COUNT(*) FROM dbo.PlayerSeasonScoreLog WHERE RequestID=%llu AND PlayerID=2001",
            static_cast<unsigned long long>(requestId));
        if (SQLExecDirectA(statement, reinterpret_cast<SQLCHAR*>(query), SQL_NTS) != SQL_SUCCESS) {
            OdbcDiagnostic(statement, SQL_HANDLE_STMT, error, errorSize);
            SQLFreeHandle(SQL_HANDLE_STMT, statement);
            return -1;
        }
        SQLINTEGER count = 0;
        SQLLEN indicator = 0;
        if (SQLBindCol(statement, 1, SQL_C_SLONG, &count, sizeof(count), &indicator) != SQL_SUCCESS ||
            SQLFetch(statement) != SQL_SUCCESS) {
            OdbcDiagnostic(statement, SQL_HANDLE_STMT, error, errorSize);
            SQLFreeHandle(SQL_HANDLE_STMT, statement);
            return -1;
        }
        SQLFreeHandle(SQL_HANDLE_STMT, statement);
        return indicator == SQL_NULL_DATA ? 0 : static_cast<int>(count);
    }
private:
    SQLHENV environment_;
    SQLHDBC connection_;
};

void GameTests(bool expectDb) {
    char error[256] = { 0 };
    Socket& game = g_gameSocket;
    if (!ConnectTcp(g_gamePort, game, error, sizeof(error))) {
        Check(false, "game hello", error);
        return;
    }

    std::vector<u8> hello;
    int socketError = 0;
    u16 failureCode = 0;
    const IoResult helloResult = SendGameHello(game.get(), 6, 7801)
        ? ReceiveGameHello(game.get(), hello, socketError) : IoResult::Error;
    const bool helloOk = helloResult == IoResult::Ok && GameHelloAccepted(hello, &failureCode);
    Checkf(helloOk, "game hello", "cmd=%u bytes=%zu fallback=%u io=%s wsae=%d",
        hello.size() >= 4 ? static_cast<unsigned>(Load16(&hello[2])) : 0u, hello.size(),
        static_cast<unsigned>(failureCode), IoText(helloResult), socketError);
    if (!helloOk) return;

    i32 seasonNumber = 10;
    (void)FirstSnapshotSeason(hello, seasonNumber);
    OdbcConnection db;
    bool dbOpen = false;
    if (expectDb) {
        char dbError[512] = { 0 };
        dbOpen = db.Open(dbError, sizeof(dbError));
        if (dbOpen) {
            const int dbSeason = db.LoadSeasonNumber(dbError, sizeof(dbError));
            if (dbSeason > 0) seasonNumber = dbSeason;
            else Checkf(false, "db season lookup", "error=%s", dbError);
        } else {
            Checkf(false, "db connection", "error=%s", dbError);
        }
    }

    seasonNumber = 10; // The required wire scenario inserts season 10.
    {
        Socket socket;
        if (!ConnectTcp(g_gamePort, socket, error, sizeof(error)) ||
            !SendGameHello(socket.get(), 5, 7801)) {
            Check(false, "game hello wrong version", error);
        } else {
            std::vector<u8> reply;
            socketError = 0;
            const IoResult result = ReceiveGameHello(socket.get(), reply, socketError);
            Checkf(result == IoResult::Ok && ParseCode(reply, 3, 7),
                "game hello wrong version", "cmd=%u io=%s wsae=%d",
                reply.size() >= 4 ? static_cast<unsigned>(Load16(&reply[2])) : 0u,
                IoText(result), socketError);
        }
    }

    {
        Socket socket;
        if (!ConnectTcp(g_gamePort, socket, error, sizeof(error)) ||
            !SendGameHello(socket.get(), 6, 9999)) {
            Check(false, "game hello unknown cluster", error);
        } else {
            std::vector<u8> reply;
            socketError = 0;
            const IoResult result = ReceiveGameHello(socket.get(), reply, socketError);
            Checkf(result == IoResult::Ok && ParseCode(reply, 3, 2),
                "game hello unknown cluster", "cmd=%u io=%s wsae=%d",
                reply.size() >= 4 ? static_cast<unsigned>(Load16(&reply[2])) : 0u,
                IoText(result), socketError);
        }
    }

    {
        Socket socket;
        if (!ConnectTcp(g_gamePort, socket, error, sizeof(error))) {
            Check(false, "game pre-auth drop", error);
        } else {
            std::vector<u8> reply;
            socketError = 0;
            const IoResult result = SendRetrieve(socket.get(), 0x1234, 1, 1005, 1)
                ? ReceiveRaw(socket.get(), reply, 500, socketError) : IoResult::Error;
            Checkf(result == IoResult::Timeout || result == IoResult::Closed,
                "game pre-auth drop", "io=%s bytes=%zu wsae=%d",
                IoText(result), reply.size(), socketError);
        }
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendFormat(game.get(), "hqh", 3, static_cast<u64>(42), 7801)
            ? ReceiveMessage(game.get(), reply, 5000, NULL, 0, socketError) : IoResult::Error;
        u16 command = 0;
        u64 count = 0;
        u16 cluster = 0;
        const bool ok = result == IoResult::Ok &&
            ParseExact(reply, "hqh", &command, &count, &cluster) &&
            command == 5 && count == 42 && cluster == 7801;
        Checkf(ok, "game ping", "cmd=%u count=%llu cluster=%u io=%s wsae=%d",
            command, static_cast<unsigned long long>(count), static_cast<unsigned>(cluster),
            IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendRetrieve(game.get(), 0x1234, 1, 1005, 1)
            ? ReceiveRetrieve(game.get(), reply, socketError) : IoResult::Error;
        RetrieveReply parsed;
        const bool decoded = result == IoResult::Ok && ParseRetrieveReply(reply, parsed);
        const bool ok = decoded && ((parsed.command == 7 && parsed.tid == 0x1234 &&
            parsed.playerType == 1 && parsed.playerId == 1005 && parsed.season == 1) ||
            (parsed.command == 8 && parsed.tid == 0x1234 && parsed.playerType == 1 &&
             parsed.playerId == 1005 && parsed.season == 1));
        Checkf(ok, "game retrieve ranking", "cmd=%u player=%llu primary=%llu fail=%u io=%s wsae=%d",
            parsed.command, static_cast<unsigned long long>(parsed.playerId),
            static_cast<unsigned long long>(parsed.primaryScore), static_cast<unsigned>(parsed.failReason),
            IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendRetrieve(game.get(), 0, 1, 1005, 1)
            ? ReceiveRetrieve(game.get(), reply, socketError) : IoResult::Error;
        RetrieveReply parsed;
        const bool ok = result == IoResult::Ok && ParseRetrieveReply(reply, parsed) &&
            parsed.command == 8 && parsed.failReason == 6 && parsed.tid == 0 &&
            parsed.playerType == 1 && parsed.playerId == 1005 && parsed.season == 1;
        Checkf(ok, "game retrieve invalid tid",
            "cmd=%u tid=%llu player=%llu fail=%u io=%s wsae=%d", parsed.command,
            static_cast<unsigned long long>(parsed.tid),
            static_cast<unsigned long long>(parsed.playerId),
            static_cast<unsigned>(parsed.failReason), IoText(result), socketError);
    }

    const u64 requestId = UniqueRequestId();
    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendInsertScore(game.get(), seasonNumber, requestId)
            ? ReceiveMessage(game.get(), reply, 10000, NULL, 0, socketError) : IoResult::Error;
        u16 command = 0;
        i32 echoedSeason = 0;
        u64 echoedRequest = 0;
        u64 value1 = 0;
        u16 value2 = 0;
        u8 value3 = 0;
        u64 value4 = 0;
        u8 value5 = 0;
        u32 ranking = 0;
        u32 rankingPerJob = 0;
        const bool ok = result == IoResult::Ok &&
            ParseExact(reply, "hiqqhQqcii", &command, &echoedSeason, &echoedRequest,
                &value1, &value2, &value3, &value4, &value5, &ranking, &rankingPerJob) &&
            command == 19 && echoedSeason == seasonNumber && echoedRequest == requestId;
        Checkf(ok, "game insert ranking", "cmd=%u request=%llu season=%d rank=%u io=%s wsae=%d",
            command, static_cast<unsigned long long>(echoedRequest), echoedSeason, ranking,
            IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendInsertScore(game.get(), seasonNumber, 0)
            ? ReceiveMessage(game.get(), reply, 10000, NULL, 0, socketError) : IoResult::Error;
        u16 command = 0;
        i32 echoedSeason = 0;
        u64 echoedRequest = 0;
        u64 value1 = 0;
        u16 value2 = 0;
        u8 value3 = 0;
        u8 value4 = 0;
        u16 reason = 0;
        const bool ok = result == IoResult::Ok &&
            ParseExact(reply, "hiqqhQcE", &command, &echoedSeason, &echoedRequest,
                &value1, &value2, &value3, &value4, &reason) &&
            command == 20 && echoedRequest == 0 && reason == 6;
        Checkf(ok, "game insert request zero", "cmd=%u request=%llu reason=%u io=%s wsae=%d",
            command, static_cast<unsigned long long>(echoedRequest), static_cast<unsigned>(reason),
            IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendRetrieve(game.get(), requestId + 1, 1, 2001, 1)
            ? ReceiveRetrieve(game.get(), reply, socketError) : IoResult::Error;
        RetrieveReply parsed;
        const bool decoded = result == IoResult::Ok && ParseRetrieveReply(reply, parsed);
        const bool ok = decoded && parsed.command == 7 && parsed.playerType == 1 &&
            parsed.playerId == 2001 && parsed.season == 1 && parsed.primaryScore != 0;
        Checkf(ok, "game retrieve inserted ranking", "cmd=%u player=%llu primary=%llu io=%s wsae=%d",
            parsed.command, static_cast<unsigned long long>(parsed.playerId),
            static_cast<unsigned long long>(parsed.primaryScore), IoText(result), socketError);
    }

    if (expectDb) {
        char dbError[512] = { 0 };
        const int rows = dbOpen ? db.CountRequestRow(requestId, dbError, sizeof(dbError)) : -1;
        Checkf(dbOpen && rows == 1, "game insert db row",
            "request=%llu rows=%d error=%s", static_cast<unsigned long long>(requestId), rows, dbError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const u16 commands[] = { 10 };
        const IoResult result = SendFormat(game.get(), "hhq", 9, 7801, static_cast<u64>(1005))
            ? ReceiveMessage(game.get(), reply, 10000, commands, 1, socketError) : IoResult::Error;
        u16 command = reply.size() >= 4 ? Load16(&reply[2]) : 0;
        bool ok = result == IoResult::Ok && (command == 10 || command == 11);
        if (ok && command == 11) {
            u16 parsedCommand = 0;
            u16 wid = 0;
            u64 player = 0;
            u16 reason = 0;
            ok = ParseExact(reply, "hhqE", &parsedCommand, &wid, &player, &reason) &&
                 parsedCommand == 11 && wid == 7801 && player == 1005;
        }
        Checkf(ok, "game pc list", "cmd=%u bytes=%zu io=%s wsae=%d",
            command, reply.size(), IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const u16 commands[] = { 2, 13 };
        const IoResult result = SendFormat(game.get(), "hhq", 12, 7801, static_cast<u64>(0))
            ? ReceiveMessage(game.get(), reply, 10000, commands, 2, socketError) : IoResult::Error;
        const u16 command = reply.size() >= 4 ? Load16(&reply[2]) : 0;
        const bool ok = result == IoResult::Ok &&
            (command == 2 || command == 13 || command == 14);
        Checkf(ok, "game guild list", "cmd=%u bytes=%zu io=%s wsae=%d",
            command, reply.size(), IoText(result), socketError);
    }

    {
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendFormat(game.get(), "hQq", 18, 1, static_cast<u64>(2001))
            ? ReceiveRaw(game.get(), reply, 500, socketError) : IoResult::Error;
        Checkf(result == IoResult::Timeout || result == IoResult::Closed,
            "game delete player silent", "io=%s bytes=%zu wsae=%d",
            IoText(result), reply.size(), socketError);
    }
}

bool ParseInfoHello(const std::vector<u8>& message) {
    size_t offset = 0;
    u16 command = 0;
    u16 count = 0;
    if (!ParseAt(message, offset, "hC", &command, &count) || command != 2 || count > 128) return false;
    for (u16 i = 0; i < count; ++i) {
        u8 contentsType = 0;
        u8 listIndex = 0;
        if (!ParseAt(message, offset, "cc", &contentsType, &listIndex)) return false;
    }
    return offset == message.size() - 2;
}

void InfoGateTests() {
    char error[256] = { 0 };
    Socket info;
    if (!ConnectTcp(g_infoGatePort, info, error, sizeof(error))) {
        Check(false, "infogate hello", error);
        return;
    }

    std::vector<u8> hello;
    int socketError = 0;
    const IoResult helloResult = SendFormat(info.get(), "hhhh", 1, 4, 10080, 22100)
        ? ReceiveMessage(info.get(), hello, 5000, NULL, 0, socketError) : IoResult::Error;
    const bool helloOk = helloResult == IoResult::Ok && ParseInfoHello(hello);
    Checkf(helloOk, "infogate hello", "cmd=%u bytes=%zu io=%s wsae=%d",
        hello.size() >= 4 ? static_cast<unsigned>(Load16(&hello[2])) : 0u, hello.size(),
        IoText(helloResult), socketError);
    if (!helloOk) return;

    {
        std::vector<u8> reply;
        socketError = 0;
        const u16 commands[] = { 6 };
        const IoResult result = SendFormat(info.get(), "hcc", 5, 1, 0)
            ? ReceiveMessage(info.get(), reply, 10000, commands, 1, socketError) : IoResult::Error;
        const u16 command = reply.size() >= 4 ? Load16(&reply[2]) : 0;
        bool ok = result == IoResult::Ok && (command == 6 || command == 7);
        if (ok && command == 7) {
            u16 parsedCommand = 0;
            u8 season = 0;
            u8 job = 0;
            u16 reason = 0;
            ok = ParseExact(reply, "hccE", &parsedCommand, &season, &job, &reason) &&
                 parsedCommand == 7 && season == 1 && job == 0 && reason == 2;
        }
        Checkf(ok, "infogate list", "cmd=%u bytes=%zu io=%s wsae=%d",
            command, reply.size(), IoText(result), socketError);
    }

    {
        u8 tid[16];
        for (int i = 0; i < 16; ++i) tid[i] = static_cast<u8>(i + 1);
        std::vector<u8> reply;
        socketError = 0;
        const IoResult result = SendFormat(info.get(), "hocciq", 8, tid, 6, 1, 1,
                                           static_cast<u64>(1005))
            ? ReceiveMessage(info.get(), reply, 10000, NULL, 0, socketError) : IoResult::Error;
        const u16 command = reply.size() >= 4 ? Load16(&reply[2]) : 0;
        bool ok = result == IoResult::Ok && (command == 9 || command == 10);
        u16 reason = 0;
        if (ok && command == 9) {
            u16 parsedCommand = 0;
            u8 echoedTid[16] = { 0 };
            u8 season = 0;
            u8 job = 0;
            u32 perJob = 0;
            u64 player = 0;
            wchar_t ranker[128] = { 0 };
            wchar_t record[512] = { 0 };
            ok = ParseExact(reply, "hocciqss", &parsedCommand, echoedTid, &season, &job,
                            &perJob, &player, ranker, 128, record, 512) &&
                 parsedCommand == 9 && memcmp(tid, echoedTid, sizeof(tid)) == 0 &&
                 season == 6 && job == 1 && perJob == 1 && player == 1005;
        } else if (ok && command == 10) {
            u16 parsedCommand = 0;
            u8 echoedTid[16] = { 0 };
            ok = ParseExact(reply, "hoE", &parsedCommand, echoedTid, &reason) &&
                 parsedCommand == 10 && memcmp(tid, echoedTid, sizeof(tid)) == 0;
        }
        Checkf(ok, "infogate best record", "cmd=%u reason=%u io=%s wsae=%d",
            command, static_cast<unsigned>(reason), IoText(result), socketError);
    }
}

void ManageTests() {
    char error[256] = { 0 };
    Socket manage;
    if (!ConnectTcp(g_managePort, manage, error, sizeof(error))) {
        Check(false, "manage hello", error);
        return;
    }

    std::vector<u8> hello;
    int socketError = 0;
    const IoResult helloResult = SendFormat(manage.get(), "hhh", 1, 10090, 1)
        ? ReceiveMessage(manage.get(), hello, 5000, NULL, 0, socketError) : IoResult::Error;
    u16 command = 0;
    const bool helloOk = helloResult == IoResult::Ok &&
        ParseExact(hello, "h", &command) && command == 2;
    Checkf(helloOk, "manage hello", "cmd=%u io=%s wsae=%d",
        command, IoText(helloResult), socketError);
    if (!helloOk) return;

    {
        Socket socket;
        if (!ConnectTcp(g_managePort, socket, error, sizeof(error)) ||
            !SendFormat(socket.get(), "hhh", 1, 10090, 2)) {
            Check(false, "manage hello wrong version", error);
        } else {
            std::vector<u8> reply;
            socketError = 0;
            const IoResult result = ReceiveMessage(socket.get(), reply, 5000, NULL, 0, socketError);
            Checkf(result == IoResult::Ok && ParseCode(reply, 3, 6),
                "manage hello wrong version", "cmd=%u io=%s wsae=%d",
                reply.size() >= 4 ? static_cast<unsigned>(Load16(&reply[2])) : 0u,
                IoText(result), socketError);
        }
    }

    for (int phase = 0; phase < 3; ++phase) {
        std::vector<u8> reply;
        socketError = 0;
        const bool insert = phase == 0;
        const IoResult result = SendFormat(manage.get(), "hqqQ", insert ? 7 : 4,
                                           static_cast<u64>(99), static_cast<u64>(3001), 1)
            ? ReceiveMessage(manage.get(), reply, 10000, NULL, 0, socketError) : IoResult::Error;
        u16 replyCommand = 0;
        u64 tid = 0;
        u16 reason = 0;
        bool ok = false;
        if (phase < 2) {
            ok = result == IoResult::Ok && ParseExact(reply, "hq", &replyCommand, &tid) &&
                 replyCommand == (insert ? 8 : 5) && tid == 99;
        } else {
            ok = result == IoResult::Ok && ParseExact(reply, "hqE", &replyCommand, &tid, &reason) &&
                 replyCommand == 6 && tid == 99 && (reason == 3 || reason == 7);
        }
        Checkf(ok, phase == 0 ? "manage blacklist insert" :
                   phase == 1 ? "manage blacklist delete" : "manage blacklist delete again",
            "cmd=%u tid=%llu reason=%u io=%s wsae=%d", replyCommand,
            static_cast<unsigned long long>(tid), static_cast<unsigned>(reason),
            IoText(result), socketError);
    }
}

struct FakeServerContext {
    SOCKET listener;
    HANDLE stop;
};

DWORD WINAPI FakeServerThread(LPVOID parameter) {
    FakeServerContext* context = static_cast<FakeServerContext*>(parameter);
    while (WaitForSingleObject(context->stop, 0) != WAIT_OBJECT_0) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(context->listener, &readable);
        timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        if (select(0, &readable, NULL, NULL, &timeout) <= 0) continue;
        SOCKET client = accept(context->listener, NULL, NULL);
        if (client == INVALID_SOCKET) continue;
        while (WaitForSingleObject(context->stop, 0) != WAIT_OBJECT_0) {
            std::vector<u8> request;
            int socketError = 0;
            const IoResult result = ReceiveRaw(client, request, 200, socketError);
            if (result == IoResult::Timeout) continue;
            if (result != IoResult::Ok) break;
            if (request.size() < 4) break;
            const u16 command = Load16(&request[2]);
            if (command == 1) {
                const u8 rawHello[] = { 0x06, 0x00, 0x03, 0x00, 0x05, 0x00 };
                socketError = 0;
                if (SendAll(client, rawHello, sizeof(rawHello), GetTickCount64() + 2000,
                            socketError) != IoResult::Ok) break;
            } else if (command == 3) {
                u16 parsedCommand = 0;
                u64 count = 0;
                u16 cluster = 0;
                if (!ParseExact(request, "hqh", &parsedCommand, &count, &cluster) ||
                    !SendFormat(client, "hqh", 5, count, cluster)) break;
            }
        }
        shutdown(client, SD_BOTH);
        closesocket(client);
    }
    return 0;
}

int RunSelftest() {
    char error[256] = { 0 };
    Socket listener(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!listener.IsOpen()) {
        Checkf(false, "selftest fake server", "socket failed wsae=%d", WSAGetLastError());
        return 1;
    }
    BOOL reuse = TRUE;
    setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(kSelftestPort);
    InetPtonA(AF_INET, "127.0.0.1", &address.sin_addr);
    if (bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
        listen(listener.get(), 4) == SOCKET_ERROR) {
        Checkf(false, "selftest fake server", "bind/listen 127.0.0.1:%u failed wsae=%d",
            static_cast<unsigned>(kSelftestPort), WSAGetLastError());
        return 1;
    }

    HANDLE stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    FakeServerContext context;
    context.listener = listener.get();
    context.stop = stop;
    HANDLE thread = CreateThread(NULL, 0, FakeServerThread, &context, 0, NULL);
    if (stop == NULL || thread == NULL) {
        if (stop != NULL) CloseHandle(stop);
        if (thread != NULL) CloseHandle(thread);
        Check(false, "selftest fake server", "CreateEvent/CreateThread failed");
        return 1;
    }
    Checkf(true, "selftest fake server", "listening on 127.0.0.1:%u",
        static_cast<unsigned>(kSelftestPort));

    Socket client;
    if (!ConnectTcp(kSelftestPort, client, error, sizeof(error))) {
        Check(false, "selftest raw hello decode", error);
        Check(false, "selftest ping echo decode", "no fake-server connection");
    } else {
        {
            std::vector<u8> reply;
            int socketError = 0;
            const IoResult result = SendGameHello(client.get(), 6, 7801)
                ? ReceiveMessage(client.get(), reply, 3000, NULL, 0, socketError) : IoResult::Error;
            const bool ok = result == IoResult::Ok && ParseCode(reply, 3, 5) && reply.size() == 6;
            Checkf(ok, "selftest raw hello decode", "cmd=%u bytes=%zu io=%s wsae=%d",
                reply.size() >= 4 ? static_cast<unsigned>(Load16(&reply[2])) : 0u,
                reply.size(), IoText(result), socketError);
        }
        {
            std::vector<u8> reply;
            int socketError = 0;
            const IoResult result = SendFormat(client.get(), "hqh", 3, static_cast<u64>(42), 7801)
                ? ReceiveMessage(client.get(), reply, 3000, NULL, 0, socketError) : IoResult::Error;
            u16 command = 0;
            u64 count = 0;
            u16 cluster = 0;
            const bool ok = result == IoResult::Ok &&
                ParseExact(reply, "hqh", &command, &count, &cluster) &&
                command == 5 && count == 42 && cluster == 7801;
            Checkf(ok, "selftest ping echo decode",
                "cmd=%u count=%llu cluster=%u bytes=%zu io=%s wsae=%d", command,
                static_cast<unsigned long long>(count), static_cast<unsigned>(cluster),
                reply.size(), IoText(result), socketError);
        }
    }

    client.Close();
    SetEvent(stop);
    WaitForSingleObject(thread, 3000);
    CloseHandle(thread);
    CloseHandle(stop);
    return g_failures == 0 ? 0 : 1;
}

bool ParsePort(const char* text, u16& port) {
    if (text == NULL || text[0] == '\0') return false;
    char* end = NULL;
    const unsigned long value = strtoul(text, &end, 10);
    if (end == text || *end != '\0' || value == 0 || value > 65535) return false;
    port = static_cast<u16>(value);
    return port != 22501 && port != 22502 && port != 32500;
}

void Usage() {
    printf("usage: e2e_client.exe <gamePort> <infogatePort> <managePort> [--expect-db]\n");
    printf("       e2e_client.exe --selftest\n");
}

} // namespace

// Minimal value-type implementations required by Log.cpp. The client never creates a Log.
namespace blood {

LogBuffer::LogBuffer()
    : vt(NULL), sizeTag(0), refCount(0), iface(NULL), level(0), reserved7C(0), tag(NULL), line(0),
      enabled(false), func(NULL), file(NULL), embedded_(NULL) {
    memset(reserved10, 0, sizeof(reserved10));
    memset(reserved20, 0, sizeof(reserved20));
    memset(enabledFlags, 0, sizeof(enabledFlags));
    memset(reserved8D, 0, sizeof(reserved8D));
    memset(&stamp, 0, sizeof(stamp));
    text[0] = L'\0';
}

LogBuffer::~LogBuffer() {}
void LogBuffer::AddRef() { ++refCount; }
void LogBuffer::Release() { if (--refCount <= 0) delete this; }
void LogBuffer::SetRecord(int level, const wchar_t* sourceFile, int sourceLine,
                          const wchar_t* recordTag, const wchar_t* function) {
    this->level = level;
    file = sourceFile;
    line = sourceLine;
    tag = recordTag;
    func = function;
    text[0] = L'\0';
}

LogMedia::LogMedia() : queueHead_(NULL), queueTail_(NULL) {
    InitializeCriticalSectionAndSpinCount(&queueLock_, 4000);
}
bool LogMedia::WriteRecord(LogBuffer*) { return true; }

} // namespace blood

int main(int argc, char** argv) {
    bool selftest = false;
    bool expectDb = false;
    u16 ports[3] = { 0, 0, 0 };
    int portCount = 0;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--selftest") == 0) {
            selftest = true;
        } else if (strcmp(argv[i], "--expect-db") == 0) {
            expectDb = true;
        } else {
            u16 port = 0;
            if (portCount >= 3 || !ParsePort(argv[i], port)) {
                Usage();
                return 2;
            }
            ports[portCount++] = port;
        }
    }
    if (selftest) {
        if (portCount != 0 || expectDb) {
            Usage();
            return 2;
        }
    } else if (portCount != 3) {
        Usage();
        return 2;
    }
    if (!selftest) {
        if (ports[0] == ports[1] || ports[0] == ports[2] || ports[1] == ports[2]) {
            printf("game, infogate and manage ports must be distinct\n");
            return 2;
        }
        g_gamePort = ports[0];
        g_infoGatePort = ports[1];
        g_managePort = ports[2];
    }

    WSADATA data;
    memset(&data, 0, sizeof(data));
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        Check(false, "winsock startup", "WSAStartup failed");
        Summary();
        return 1;
    }

    int result;
    if (selftest) {
        result = RunSelftest();
    } else {
        GameTests(expectDb);
        InfoGateTests();
        ManageTests();
        result = g_failures == 0 ? 0 : 1;
    }
    Summary();
    g_gameSocket.Close();
    WSACleanup();
    return result;
}
