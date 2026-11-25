// Private probe: real ODBC round-trip through the reconstructed BloodLib\Db.cpp.
// Reads cert-test.cfg (RankingDB_RE only), calls dbo.usp_LoadActivatedSeason and prints the
// seeded RE-TEST season. Kept as documentation of the working connection.
#include "../../RankingDaemon/src/BloodLib/Db.h"

#include <stdio.h>

namespace Db = blood::Db;
using blood::DbTransaction;

int wmain() {
    char raw[1024];
    FILE* f = NULL;
    if (fopen_s(&f, "C:/serverside_re/ranking/tests/e2e/cert-test.cfg", "rb") != 0 || !f) {
        printf("fopen(cert-test.cfg) failed\n");
        return 2;
    }
    size_t n = fread(raw, 1, sizeof(raw) - 1, f);
    fclose(f);
    raw[n] = 0;
    wchar_t conn[1024];
    size_t i = 0;
    for (; i < n; ++i) conn[i] = (wchar_t)(unsigned char)raw[i];
    conn[i] = 0;

    if (!Db::Init(conn)) {
        printf("Db::Init failed\n");
        return 3;
    }
    wprintf(L"connection: %s\n", Db::ConnectionString());

    DbTransaction* tx = Db::AcquireTransaction(1);
    if (!tx) {
        printf("AcquireTransaction(1) failed\n");
        Db::CloseAll(0);
        return 4;
    }
    if (!tx->Prepare(L"{?=CALL dbo.usp_LoadActivatedSeason}")) {
        printf("Prepare failed\n");
        Db::ReleaseTransaction(tx);
        Db::CloseAll(0);
        return 5;
    }

    SQLINTEGER ret = -99;
    SQLLEN indRet = 0;
    if (!tx->BindParam(1, SQL_PARAM_OUTPUT, &ret, 0, 0, SQL_INTEGER, SQL_C_SLONG, &indRet)) {
        printf("BindParam(1) failed\n");
        Db::ReleaseTransaction(tx);
        Db::CloseAll(0);
        return 6;
    }

    SQLINTEGER seasonNumber = 0;
    SQLWCHAR seasonName[129];
    SQLLEN ind[12];
    SQLSMALLINT contentsType = 0, playerType = 0, seasonState = 0;
    SQLINTEGER scheduleNumber = 0;
    SQLBIGINT minScore = 0;
    SQL_TIMESTAMP_STRUCT startTime, endTime, expiration, stateTime, registration;
    memset(seasonName, 0, sizeof(seasonName));
    memset(ind, 0, sizeof(ind));

    bool bound =
        tx->BindCol(1, SQL_C_SLONG, &seasonNumber, sizeof(seasonNumber), &ind[0]) &&
        tx->BindCol(2, SQL_C_WCHAR, seasonName, sizeof(seasonName), &ind[1]) &&
        tx->BindCol(3, SQL_C_SSHORT, &contentsType, sizeof(contentsType), &ind[2]) &&
        tx->BindCol(4, SQL_C_SLONG, &scheduleNumber, sizeof(scheduleNumber), &ind[3]) &&
        tx->BindCol(5, SQL_C_SSHORT, &playerType, sizeof(playerType), &ind[4]) &&
        tx->BindCol(6, SQL_C_SBIGINT, &minScore, sizeof(minScore), &ind[5]) &&
        tx->BindCol(7, SQL_C_TYPE_TIMESTAMP, &startTime, sizeof(startTime), &ind[6]) &&
        tx->BindCol(8, SQL_C_TYPE_TIMESTAMP, &endTime, sizeof(endTime), &ind[7]) &&
        tx->BindCol(9, SQL_C_TYPE_TIMESTAMP, &expiration, sizeof(expiration), &ind[8]) &&
        tx->BindCol(10, SQL_C_SSHORT, &seasonState, sizeof(seasonState), &ind[9]) &&
        tx->BindCol(11, SQL_C_TYPE_TIMESTAMP, &stateTime, sizeof(stateTime), &ind[10]) &&
        tx->BindCol(12, SQL_C_TYPE_TIMESTAMP, &registration, sizeof(registration), &ind[11]);
    if (!bound) {
        printf("BindCol failed\n");
        Db::ReleaseTransaction(tx);
        Db::CloseAll(0);
        return 7;
    }
    if (!tx->Execute()) {
        printf("Execute failed\n");
        Db::ReleaseTransaction(tx);
        Db::CloseAll(0);
        return 8;
    }

    int rows = 0;
    int fetchResult = 0;
    while ((fetchResult = tx->Fetch()) == 1) {
        ++rows;
        wprintf(L"season: number=%d name=%s contents=%d schedule=%d playerType=%d min=%I64d state=%d\n",
                seasonNumber, seasonName, (int)contentsType, scheduleNumber,
                (int)playerType, (blood::i64)minScore, (int)seasonState);
        wprintf(L"        start=%04d-%02d-%02d end=%04d-%02d-%02d expire=%04d-%02d-%02d\n",
                (int)startTime.year, (int)startTime.month, (int)startTime.day,
                (int)endTime.year, (int)endTime.month, (int)endTime.day,
                (int)expiration.year, (int)expiration.month, (int)expiration.day);
        wprintf(L"        stateTime=%04d-%02d-%02d registration=%04d-%02d-%02d\n",
                (int)stateTime.year, (int)stateTime.month, (int)stateTime.day,
                (int)registration.year, (int)registration.month, (int)registration.day);
    }
    wprintf(L"fetchResult=%d rows=%d ret=%d indicator=%I64d\n",
            fetchResult, rows, (int)ret, (blood::i64)indRet);

    Db::ReleaseTransaction(tx);
    Db::CloseAll(0);
    return (rows > 0 && ret == 0 && fetchResult == 0) ? 0 : 9;
}
