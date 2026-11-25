// BloodLib - interface of XmlReader_sv64.dll (NCSoft "XmlReader", statically linked libxml2 + Expat).
//
// The daemon does not link the DLL: it LoadLibrary()s "XmlReader_sv64.dll", resolves seven exports
// and calls the returned objects through the C++ vtables below. The declaration order of the
// virtual functions IS the slot order of the original DLL's vtables (binary interface):
//
//   IXmlReader        vtable (12 slots)          IXmlDoc        vtable (8 slots)
//   IXmlElement       element API   (at +0x00)   IXmlNode       node interface (at +0x08)
//   IXmlConfigReader  vtable (8 slots)           IXmlFileIO      vtable (7 slots)
//
// None of these interfaces has a C++ virtual destructor (that would occupy slot 0): objects are
// destroyed through DestroyXmlReader / IXmlReader::DestroyDoc / DestroyXmlConfigReader.
#pragma once
#include "BloodLib.h"

namespace blood {

class IXmlReader;
class IXmlDoc;
class IXmlElement;
class IXmlNode;
class IXmlFileIO;
class IXmlConfigReader;
class IXmlSaxBuilder;

// vtable 0x1B9E58 of the original DLL.
class IXmlReader {
public:
    virtual bool Init(IXmlFileIO* io, void* reserved, char backend) = 0;       // +0x00 (0,0,0) = libxml2
    virtual void* SetErrorSink(void* sink) = 0;                                 // +0x08
    virtual void* GetErrorSink() = 0;                                           // +0x10
    virtual void Close(bool destroyHeap) = 0;                                   // +0x18
    virtual IXmlFileIO* GetFileIO() = 0;                                        // +0x20
    virtual bool ParseWithBuilder(const wchar_t* path, IXmlSaxBuilder* sink) = 0; // +0x28 (unused)
    virtual IXmlDoc* ReadFile(const wchar_t* path) = 0;                         // +0x30
    virtual IXmlDoc* ReadMemory(const void* buf, size_t len, const wchar_t* name) = 0;   // +0x38
    virtual void DestroyDoc(IXmlDoc* doc) = 0;                                  // +0x40
    virtual IXmlDoc* NewDoc() = 0;                                              // +0x48
    virtual bool CheckHeader(void* header) = 0;                                 // +0x50 ("LMXBOSLB" v3 header)
    virtual bool CheckHeaderSized(void* header, size_t size) = 0;               // +0x58
};

// vtable 0x1B9738.
class IXmlDoc {
public:
    virtual bool IsValid() = 0;                                                 // +0x00
    virtual void* GetInternal() = 0;                                            // +0x08
    virtual IXmlElement* GetRootElement() = 0;                                  // +0x10
    virtual size_t GetSerializedSize() = 0;                                     // +0x18
    virtual bool Serialize(void* buffer, size_t size) = 0;                      // +0x20
    virtual bool Deserialize(const void* buffer, size_t size) = 0;              // +0x28
    virtual void Destroy() = 0;                                                 // +0x30 destructor
    virtual void Delete() = 0;                                                  // +0x38 deleting destructor
};

// Node interface of an element (vtable 0x1B9658, object at element + 8).
class IXmlNode {
public:
    virtual int GetType() = 0;                                                  // +0x00 node type (1 = element)
    virtual bool IsValid() = 0;                                                 // +0x08 "valid element" flag (+0x10)
};

// Element API (vtable 0x1B95E8, object at element + 0). Names are matched case-insensitively.
class IXmlElement {
public:
    virtual int GetChildCount() = 0;                                            // +0x00
    virtual IXmlElement* GetFirstChildElement() = 0;                            // +0x08 skips text/comments
    virtual IXmlElement* GetNextSiblingElement() = 0;                           // +0x10 skips text/comments
    virtual const wchar_t* GetName() = 0;                                       // +0x18
    virtual int GetLine() = 0;                                                  // +0x20 source line number
    virtual int GetAttributeCount() = 0;                                        // +0x28
    virtual const wchar_t* GetAttributeName(int index) = 0;                     // +0x30
    virtual IXmlElement* GetChildAt(int index) = 0;                             // +0x38
    virtual const wchar_t* GetAttribute(const wchar_t* name) = 0;               // +0x40 NULL if absent
    virtual int GetAttributeIndex(const wchar_t* name) = 0;                     // +0x48 -1 if absent
    virtual const wchar_t* GetAttributeValue(int index) = 0;                    // +0x50
    virtual IXmlNode* GetNode() = 0;                                            // +0x58 returns element + 8
    virtual IXmlNode* GetNode2() = 0;                                           // +0x60 same
    virtual int GetReserved70() = 0;                                            // +0x70 unused
};

// vtable 0x1B99C8 (default file enumerator of a reader).
class IXmlFileIO {
public:
    virtual int Init(const wchar_t* directory, const wchar_t* wildcard, int flags) = 0;   // +0x00 0 ok
    virtual int Read(void* buffer, int* capacity) = 0;                          // +0x08
    virtual int GetFileSize() = 0;                                              // +0x10
    virtual const wchar_t* GetCurrentFileName() = 0;                            // +0x18
    virtual int OpenNext() = 0;                                                 // +0x20
    virtual void Close() = 0;                                                   // +0x28
    virtual void Destroy() = 0;                                                 // +0x30
};

class IXmlSaxBuilder {
public:
    virtual void Begin() = 0;                                                   // +0x00
    virtual void Unused08() = 0;                                                // +0x08
    virtual void Element(IXmlElement* element) = 0;                             // +0x10
};

// One option definition of the daemon configuration (0x28 bytes in the original DLL; field order
// is the binary layout: the daemon passes a table of these to IXmlConfigReader::SetDefinitions).
struct XmlConfigDef {
    int64_t offset;                 // +0x00 byte offset of the value in the packed config (-1 = group header)
    const wchar_t* name;            // +0x08 option name (matched case-insensitively)
    int32_t type;                   // +0x10 conversion id: 1/3 = int32, 2 = derived, 4 = byte, 5 = u64, 6/7/8 = string/path
    int32_t flags;                  // +0x14 flags: 1 = required, 6/7/8 = path handling
    const wchar_t* defaultValue;    // +0x18 default value as text (NULL = none)
    const wchar_t* description;     // +0x20 description (written into generated config files)
};

// vtable 0x0E48F8.
class IXmlConfigReader {
public:
    virtual bool SetGroupedDefinitions(const void* defs, int count, void* (*alloc)(size_t), size_t structSize) = 0;   // +0x00 unused
    virtual bool SetDefinitions(const XmlConfigDef* defs, int count, void* (*alloc)(size_t), size_t structSize) = 0;  // +0x08
    virtual void* GetReserved10() = 0;                                           // +0x10 unused
    virtual void* LoadFromMemory(size_t* outSize, const void* mem, size_t len, const wchar_t* fileName,
                                 const wchar_t* module, unsigned major, unsigned minor, bool createDefault, bool flags) = 0; // +0x18 unused
    virtual void* Load(size_t* outSize, const wchar_t* fileName, const wchar_t* module, char flag, unsigned major,
                       unsigned minor, char createDefault, char flags) = 0;      // +0x20
    // +0x28: parses <config module='...'> and returns the packed config ([0x78 fixed bytes][strings]),
    //        allocated with the allocator given to SetDefinitions, or NULL (see GetError()).
    virtual void* LoadConfig(const wchar_t* fileName, const wchar_t* module, char flags) = 0;
    virtual const wchar_t* GetError() = 0;                                       // +0x30
    virtual void Destruct(bool freeObject) = 0;                                  // +0x38
};

// Interface version every loader of the daemon requires (_wcsicmp against GetInterfaceVersion()).
const wchar_t* const kXmlReaderDllName = L"XmlReader_sv64.dll";
const wchar_t* const kXmlReaderRequiredVersion = L"13";

// The seven exports of the DLL, resolved by XmlReader_Open().
struct XmlReaderApi {
    HMODULE module;
    const wchar_t* (*GetInterfaceVersion)();
    IXmlReader* (*CreateXmlReader)();
    void (*DestroyXmlReader)(IXmlReader* reader);
    IXmlConfigReader* (*CreateXmlConfigReader)(IXmlReader* reader);
    void (*DestroyXmlConfigReader)(IXmlConfigReader* reader);
    void* (*EncodeToConfigPacket)(size_t* outSize, const void* base, int fieldCount, const void* fields,
                                  size_t fixedSize, const int* fieldOffsets, void* (*alloc)(size_t));
    void* (*DecodeFromConfigPacket)(size_t* outSize, const void* packet, size_t stringEnd, size_t stringBase,
                                    const int* fieldOffsets, size_t structSize, int fieldCount, const void* fields,
                                    void* (*alloc)(size_t));

    bool IsOpen() const { return module != NULL; }
};

// LoadLibrary(dllName) + GetProcAddress of all exports. Returns false (api zeroed) if any is missing.
bool XmlReader_Open(XmlReaderApi* api, const wchar_t* dllName = kXmlReaderDllName);
// True when the library's GetInterfaceVersion() equals the required version (case-insensitive).
bool XmlReader_CheckVersion(const XmlReaderApi& api, const wchar_t** loadedVersion);
// Frees the library if still loaded.
void XmlReader_Close(XmlReaderApi* api);

// Packed configuration of the daemon (the 0x78-byte fixed area returned by LoadConfig()).
// String fields point into the string area that follows the fixed area.
#pragma pack(push, 4)
struct DaemonConfigData {
    const wchar_t* rootPath;                    // +0x00 root-path
    const wchar_t* dataPath;                    // +0x08 data-path
    const wchar_t* certFile;                    // +0x10 cert-file (ODBC connection string file)
    const wchar_t* logPath;                     // +0x18 log-path
    const wchar_t* configPath;                  // +0x20 config-path
    const wchar_t* transactionLogPath;          // +0x28 transaction-log-path
    int32_t workerThread;                       // +0x30 worker-thread (0 = 2 x processors)
    int32_t maxWorld;                           // +0x34 max-world (0 = default session count)
    int32_t dumpType;                           // +0x38 dump-type 0 none / 1 minimal / 2 full
    int32_t timerInterval;                      // +0x3C timer-interval (msec)
    int32_t timerMaxTime;                       // +0x40 timer-max-time (sec)
    int32_t worldListenPort;                    // +0x44 world-listen-port
    int32_t infogateListenPort;                 // +0x48 infogate-listen-port
    int32_t manageListenPort;                   // +0x4C manage-listen-port
    int32_t serviceWorldId;                     // +0x50 service-world-id
    int32_t maxRankingListCountPerContents;     // +0x54 max-ranking-list-count-per-contents
    int32_t maxRankingCount;                    // +0x58 max-ranking-count
    int32_t maxSearchCountOneTime;              // +0x5C max-search-count-one-time
    int32_t skipListExMaxLevel;                 // +0x60 skip-list-ex-max-level
    int32_t skipListExProb;                     // +0x64 skip-list-ex-prob
    int32_t skipListExMaxNodeCount;             // +0x68 skip-list-ex-max-node-count
    int32_t pcListHashCount;                    // +0x6C pc-list-hash-count
    int32_t rankingListUpdatePeriod;            // +0x70 ranking-list-update-period
    int32_t accumulateSeasonInterimScorePeriod; // +0x74 accumulate-season-interim-score-period
};
#pragma pack(pop)

} // namespace blood
