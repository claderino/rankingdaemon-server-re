// Diagnostic probe for the exact config reader call used by RankingDaemon::initLog.
#include "../../RankingDaemon/src/BloodLib/BloodLib.h"
#include "../../RankingDaemon/src/BloodLib/XmlReader.h"
#include "../../RankingDaemon/src/BloodLib/Daemon.h"
#include <stdio.h>
#include <stdlib.h>

static void* Alloc(size_t n) { return malloc(n); }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { printf("usage: probe_config.exe <config.xml>\n"); return 2; }
    blood::XmlReaderApi api;
    if (!blood::XmlReader_Open(&api, L"C:\\serverside_re\\ranking\\XmlReader_sv64\\build\\XmlReader_sv64.dll")) {
        printf("XmlReader_Open failed error=%lu\n", GetLastError()); return 1;
    }
    blood::IXmlReader* reader = api.CreateXmlReader();
    blood::IXmlConfigReader* cfg = reader ? api.CreateXmlConfigReader(reader) : NULL;
    if (!reader || !cfg || !reader->Init(NULL, NULL, 0)) { printf("reader setup failed\n"); return 1; }
    const wchar_t* version = NULL;
    printf("version_ok=%d version=%ls\n", blood::XmlReader_CheckVersion(api, &version), version ? version : L"");
    printf("setdefs=%d\n", cfg->SetDefinitions(blood::kDaemonConfigDefs, blood::kDaemonConfigDefCount,
                                              Alloc, blood::kDaemonConfigSize));
    void* packed = cfg->LoadConfig(argv[1], L"rankingd", 0);
    const wchar_t* error = cfg->GetError();
    printf("packed=%p error=%ls\n", packed, error ? error : L"<none>");
    if (packed) {
        const blood::DaemonConfigData* d = static_cast<const blood::DaemonConfigData*>(packed);
        printf("root=%p data=%p log=%p config=%p cert=%p ports=%d/%d/%d period=%d/%d\n",
            (void*)d->rootPath, (void*)d->dataPath, (void*)d->logPath,
            (void*)d->configPath, (void*)d->certFile, d->worldListenPort,
            d->infogateListenPort, d->manageListenPort, d->rankingListUpdatePeriod,
            d->accumulateSeasonInterimScorePeriod);
        printf("root-text=%ls\n", d->rootPath ? d->rootPath : L"<null>");
        printf("cert-text=%ls\n", d->certFile ? d->certFile : L"<null>");
        if (d->certFile) {
            const unsigned char* bytes = reinterpret_cast<const unsigned char*>(d->certFile);
            printf("cert-bytes=");
            for (int i = 0; i < 32; ++i) printf("%02X", bytes[i]);
            printf("\n");
        }
    }
    free(packed);
    api.DestroyXmlConfigReader(cfg);
    api.DestroyXmlReader(reader);
    blood::XmlReader_Close(&api);
    return packed ? 0 : 1;
}
