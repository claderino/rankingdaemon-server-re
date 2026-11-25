// Ranking - InfoGate channel manager (original: InfoGateChannel.cpp).
// Declarations are shared with InfoGatePacketHandler.cpp via RANKING_INFOGATECHANNEL_IMPL_SKIP.

#ifndef RANKING_INFOGATECHANNEL_DECL
#define RANKING_INFOGATECHANNEL_DECL

#include "../BloodLib/BloodLib.h"
#include "../BloodLib/Channel.h"
#include "../BloodLib/Network.h"
#include "../BloodLib/Packet.h"
#include "../BloodLib/Session.h"
#include "../BloodLib/ThreadFreePacketPump.h"
#include "../BloodLib/XmlReader.h"
#include "RankingTypes.h"
#include <map>
#include <vector>

namespace ranking {

class InfoGateChannel : public blood::Channel {
public:
    InfoGateChannel(u16 wid, u32 ip, u16 port);

    // vtable +0x38: the InfoGate's world id (the second value of every dispatcher log record).
    u64 GetChannelValue() override;
    // sub_06F00: compose and send through the bound session.
    bool send(const char* fmt, ...);

    u16 wid;    // +0x28
    u32 ip;     // +0x2c (network byte order)
    u16 port;   // +0x30
};

class InfoGateChannelMgr : public blood::ChannelManager {
public:
    InfoGateChannelMgr();
    ~InfoGateChannelMgr() override;

    void finalize();                                          // sub_070F0
    bool loadInfoGateList(const wchar_t* xml);                // sub_07A20 (startup)
    bool reloadInfoGateList(const wchar_t* xml);              // sub_07B80 (reload)
    bool BroadcastChangedRankingList(u8 seasonContentsType);  // sub_07CE0

    int  registerInfoGate(InfoGateChannel* ch);               // sub_083A0: 0 ok, 1 null, 3 duplicate
    InfoGateChannel* FindInfoGate(u16 wid);                   // sub_084F0: ADDED reference
    bool replaceInfoGate(InfoGateChannel* ch);                // sub_085A0

    bool OnAccept(blood::Session* session) override;          // sub_086F0
    bool OnConnect(blood::Session* session) override;         // sub_08740
    void OnClose(blood::Session* session) override;           // sub_087C0
    bool PacketHandler(blood::Session* session, blood::Packet* packet) override;  // sub_088C0

    CRITICAL_SECTION lock_;
    std::map<u16, InfoGateChannel*> gates_;   // key = wid; values own one reference
    u64 count_;
    blood::PacketHandlerFn* handlers_;        // +0x50: RVA 0x9F230
    int cmdOffset_;                           // +0x58: 0
    blood::PacketHandlerFn* fragmentHandlers_; // +0x60: RVA 0xA0B00 (all zero in the dump)
    int unauthCmd_;                           // +0x68: 1
};

// sub_07EB0: writes the default infogate-list.config.xml.
bool CreateDefaultInfoGateXml(const wchar_t* path);

// The daemon must use this instance: the hello handler looks up its registered gates here.
InfoGateChannelMgr* TheInfoGateChannelMgr();

// Handlers defined in InfoGatePacketHandler.cpp.
bool HandleRankingInfoGate_HelloReq(blood::Session* session, blood::Packet* packet);
bool HandleRankingInfoGate_RetrieveRankingListReq(blood::Session* session, blood::Packet* packet);
bool HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq(blood::Session* session, blood::Packet* packet);

} // namespace ranking

#endif // RANKING_INFOGATECHANNEL_DECL

#ifndef RANKING_INFOGATECHANNEL_IMPL_SKIP

#include <shlobj.h>
#pragma comment(lib, "shell32.lib")   // SHCreateDirectoryExW

SOURCE_FILE("InfoGateChannel.cpp");

namespace ranking {
namespace {

static const wchar_t* const kMgrTag = L"infogatemgr";
static const wchar_t* const kGateTag = L"infogate";
static const wchar_t* const kListTag = L"daemon-list";
static const wchar_t* const kFuncDispatch = L"InfoGateChannelMgr::PacketHandler";
static const wchar_t* const kFuncBroadcast = L"InfoGateChannelMgr::BroadcastChangedRankingList";

// RVA 0x9F230, 8-byte stride, cmd offset 0.
blood::PacketHandlerFn g_infoGateHandlers[16] = {
    NULL, &HandleRankingInfoGate_HelloReq, NULL, NULL, NULL,
    &HandleRankingInfoGate_RetrieveRankingListReq, NULL, NULL,
    &HandleRankingInfoGate_RetrieveTimeAttackBestRecordReq
};
// RVA 0xA0B00: empty in the process dump.
blood::PacketHandlerFn g_infoGateFragmentHandlers[16] = { NULL };

struct XmlInfoGateRecord {
    u16 wid;
    u32 ip;
    u16 port;
};

void WriteXmlLine(HANDLE file, const wchar_t* text) {
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (bytes <= 1) return;
    std::vector<char> buf(static_cast<size_t>(bytes));
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &buf[0], bytes, NULL, NULL);
    DWORD written = 0;
    WriteFile(file, &buf[0], static_cast<DWORD>(bytes - 1), &written, NULL);
}

// sub_07220: dynamic-load XmlReader_sv64.dll and parse <infogate wid ip-address internal-port/>.
bool LoadXmlInfoGateList(const wchar_t* xml, std::vector<XmlInfoGateRecord>& out) {
    static const wchar_t* func = L"LoadXmlInfoGateList";
    if (!xml || !*xml) {
        LOG(0, 131, L"[infogatemgr], setup infogate list fail, invalid xmlfile", kMgrTag, func);
        return false;
    }
    blood::XmlReaderApi api;
    if (!blood::XmlReader_Open(&api)) {
        LOG(0, 152, L"[infogatemgr], setup infogate list fail, %s missing", kMgrTag, func,
            blood::kXmlReaderDllName);
        return false;
    }
    bool ok = false;
    blood::IXmlReader* reader = NULL;
    blood::IXmlDoc* doc = NULL;
    do {
        reader = api.CreateXmlReader ? api.CreateXmlReader() : NULL;
        if (!reader) { LOG(0, 159, L"[infogatemgr], setup infogate list fail, create xmlreader fail", kMgrTag, func); break; }
        const wchar_t* loaded = L"";
        if (!blood::XmlReader_CheckVersion(api, &loaded)) {
            LOG(0, 166, L"[infogatemgr], setup infogate list fail, xml version mismatch, current-version:%s, load-version:%s",
                kMgrTag, func, blood::kXmlReaderRequiredVersion, loaded);
            break;
        }
        if (!reader->Init(NULL, NULL, 0)) {
            LOG(0, 172, L"[infogatemgr], setup infogate list fail, init xmlreader fail", kMgrTag, func);
            break;
        }
        doc = reader->ReadFile(xml);
        if (!doc) { LOG(0, 179, L"[infogatemgr], setup infogate list fail, read xml file fail", kMgrTag, func); break; }

        blood::IXmlElement* root = doc->GetRootElement();
        for (blood::IXmlElement* e = root ? root->GetFirstChildElement() : NULL;
             e != NULL; e = e->GetNextSiblingElement()) {
            const wchar_t* name = e->GetName();
            if (name && _wcsicmp(name, L"infogate") == 0) {
                const wchar_t* widS  = e->GetAttribute(L"wid");
                const wchar_t* ipS   = e->GetAttribute(L"ip-address");
                const wchar_t* portS = e->GetAttribute(L"internal-port");
                if (!widS || !*widS || !ipS || !*ipS || !portS || !*portS) {
                    LOG(0, 207, L"[infogatemgr], setup infogate list exception, invalid attribute value, line:%d",
                        kMgrTag, func, e->GetLine());
                    continue;
                }
                in_addr addr;
                if (!blood::WideToInetAddr(ipS, &addr)) {
                    LOG(0, 207, L"[infogatemgr], setup infogate list exception, invalid attribute value, line:%d",
                        kMgrTag, func, e->GetLine());
                    continue;
                }
                XmlInfoGateRecord rec;
                rec.wid = static_cast<u16>(_wtoi(widS));
                rec.ip = addr.s_addr;
                rec.port = static_cast<u16>(_wtoi(portS));
                bool replaced = false;
                for (size_t i = 0; i < out.size(); ++i) {
                    if (out[i].wid == rec.wid) { out[i] = rec; replaced = true; break; }
                }
                if (!replaced) out.push_back(rec);
            } else {
                LOG(0, 220, L"[infogatemgr], setup infogate list exception, unknown element '%s', line:%d",
                    kMgrTag, func, name ? name : L"", e->GetLine());
            }
        }
        LOG(3, 239, L"[infogatemgr], setup infogate list with xml complete, xml:%s", kMgrTag, func, xml);
        ok = true;
    } while (false);
    if (doc) reader->DestroyDoc(doc);
    if (reader) api.DestroyXmlReader(reader);
    blood::XmlReader_Close(&api);
    return ok;
}

// sub_07830.
bool RegisterConfigList(InfoGateChannelMgr* mgr, const std::vector<XmlInfoGateRecord>& list) {
    static const wchar_t* func = L"RegisterConfigList";
    if (list.empty()) {
        LOG(0, 261, L"[infogatemgr], setup infogate list fail, null list", kMgrTag, func);
        return false;
    }
    for (size_t i = 0; i < list.size(); ++i) {
        const XmlInfoGateRecord& rec = list[i];
        wchar_t ipText[16];
        wcsncpy_s(ipText, 16, blood::IpToWideString(rec.ip), 15);
        InfoGateChannel* ch = mgr->FindInfoGate(rec.wid);
        if (!ch) {
            ch = new InfoGateChannel(rec.wid, rec.ip, rec.port);
            mgr->registerInfoGate(ch);     // adds a reference
            ch->Release();                 // the table keeps the only one
            LOG(3, 288, L"[infogatemgr], infogate #%d added, ip:%s, port:%d",
                kMgrTag, func, static_cast<int>((i16)rec.wid), ipText, static_cast<int>(rec.port));
        } else {
            ch->ip = rec.ip;
            ch->port = rec.port;
            ch->Release();
            LOG(3, 279, L"[infogatemgr], infogate #%d's ip/port changed, ip:%s, port:%d",
                kMgrTag, func, static_cast<int>((i16)rec.wid), ipText, static_cast<int>(rec.port));
        }
    }
    LOG(3, 294, L"[infogatemgr], setup infogate list complete, infogate-count:%d",
        kMgrTag, func, static_cast<int>(list.size()));
    return true;
}

bool LoadListImpl(InfoGateChannelMgr* mgr, const wchar_t* xml, bool startup) {
    static const wchar_t* startupFunc = L"InfoGateChannelMgr::loadInfoGateList";
    static const wchar_t* reloadFunc = L"InfoGateChannelMgr::reloadInfoGateList";
    const wchar_t* func = startup ? startupFunc : reloadFunc;
    std::vector<XmlInfoGateRecord> list;
    if (!xml || !*xml) {
        LOG(0, 131, L"[infogatemgr], setup infogate list fail, invalid xmlfile", kMgrTag, func);
        return false;
    }
    if (!LoadXmlInfoGateList(xml, list) || !RegisterConfigList(mgr, list)) {
        if (startup) LOG(0, 305, L"[daemon-list], load fail; load xml fail", kListTag, func);
        else         LOG(0, 333, L"[infogatemgr], infogate load fail; load xml fail", kMgrTag, func);
        return false;
    }
    LOG(3, startup ? 322 : 350, L"[infogatemgr], infogate load ok, final-count:%d, xml:%s",
        kMgrTag, func, static_cast<int>(mgr->count_), xml);
    return true;
}

} // namespace

InfoGateChannel::InfoGateChannel(u16 wid_, u32 ip_, u16 port_)
    : wid(wid_), ip(ip_), port(port_) {}

u64 InfoGateChannel::GetChannelValue() { return static_cast<i16>(wid); }

bool InfoGateChannel::send(const char* fmt, ...) {
    blood::Session* session = GetSession();
    if (!session) {
        LOG(0, 39, L"[%s], %s; session is null, wid:%d", kGateTag, L"InfoGateChannel::send",
            static_cast<int>(wid));
        return false;
    }
    va_list ap;
    va_start(ap, fmt);
    blood::Session::SendPacket(session, fmt, ap);
    va_end(ap);
    session->Release();
    return true;
}

bool CreateDefaultInfoGateXml(const wchar_t* path) {
    static const wchar_t* func = L"CreateDefaultInfoGateXml";
    if (!path || !*path) {
        CRASH(382, L"== CRASH == [infogatemgr], create infogate list xml fail, invalid parameter",
              kMgrTag, func);
        return false;
    }
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err != ERROR_PATH_NOT_FOUND) {
            LOG0(0, 393, L"[infogatemgr], create infogate list xml fail, create file fail",
                 kMgrTag, func, static_cast<int>(err));
            return false;
        }
        wchar_t drive[_MAX_DRIVE], dir[_MAX_DIR], name[_MAX_FNAME], ext[_MAX_EXT], dirOnly[260];
        if (_wsplitpath_s(path, drive, _MAX_DRIVE, dir, _MAX_DIR, name, _MAX_FNAME, ext, _MAX_EXT)) {
            LOG(0, 405, L"[infogatemgr], create infogate list xml fail, analyze path fail", kMgrTag, func);
            return false;
        }
        if (!drive[0] || !dir[0]) {
            LOG(0, 411, L"[infogatemgr], create infogate list xml fail, not fully qualified file name, xml:%s",
                kMgrTag, func, path);
            return false;
        }
        if (_wmakepath_s(dirOnly, 260, drive, dir, NULL, NULL)) {
            LOG(0, 417, L"[infogatemgr], create infogate list xml fail, make path fail", kMgrTag, func);
            return false;
        }
        if (SHCreateDirectoryExW(NULL, dirOnly, NULL) != ERROR_SUCCESS) {
            LOG0(0, 423, L"[infogatemgr], create infogate list xml fail, make directory fail",
                 kMgrTag, func, static_cast<int>(GetLastError()));
            return false;
        }
        file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            LOG0(0, 430, L"[infogatemgr], create infogate list xml fail, create file fail",
                 kMgrTag, func, static_cast<int>(GetLastError()));
            return false;
        }
    }
    WriteXmlLine(file, L"<?xml version='1.0' encoding='UTF-8'?>\r\n");
    WriteXmlLine(file, L"<infogate-list>\r\n");
    WriteXmlLine(file, L"    <!-- <infogate wid='[infogate-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->\r\n");
    WriteXmlLine(file, L"</infogate-list>\r\n");
    CloseHandle(file);
    return true;
}

InfoGateChannelMgr::InfoGateChannelMgr()
    : count_(0), handlers_(g_infoGateHandlers), cmdOffset_(0),
      fragmentHandlers_(g_infoGateFragmentHandlers), unauthCmd_(1) {
    InitializeCriticalSection(&lock_);
    // Startup line 107 is emitted by RankingDaemon.cpp with the table pointer and cmd offset.
}

InfoGateChannelMgr::~InfoGateChannelMgr() {
    finalize();
    DeleteCriticalSection(&lock_);
}

void InfoGateChannelMgr::finalize() {
    EnterCriticalSection(&lock_);
    for (std::map<u16, InfoGateChannel*>::iterator it = gates_.begin(); it != gates_.end(); ++it) {
        if (it->second) it->second->Release();
    }
    gates_.clear();
    count_ = 0;
    LeaveCriticalSection(&lock_);
    LOG(1, 124, L"[infogatemgr], infogate session manager finalized", kMgrTag, L"InfoGateChannelMgr::finalize");
}

bool InfoGateChannelMgr::loadInfoGateList(const wchar_t* xml) {
    return LoadListImpl(this, xml, true);
}

bool InfoGateChannelMgr::reloadInfoGateList(const wchar_t* xml) {
    return LoadListImpl(this, xml, false);
}

int InfoGateChannelMgr::registerInfoGate(InfoGateChannel* ch) {
    static const wchar_t* func = L"InfoGateChannelMgr::registerInfoGate";
    if (!ch) {
        LOG(0, 477, L"[infogatemgr], register infogate fail; null infogate parameter", kMgrTag, func);
        return 1;
    }
    wchar_t ipText[16];
    wcsncpy_s(ipText, 16, blood::IpToWideString(ch->ip), 15);
    EnterCriticalSection(&lock_);
    if (gates_.find(ch->wid) != gates_.end()) {
        LeaveCriticalSection(&lock_);
        LOG(0, 497, L"[infogatemgr], register infogate fail; already exists, req-wid:%d, req-ip:%s, req-port:%d",
            kMgrTag, func, static_cast<int>((i16)ch->wid), ipText, static_cast<int>(ch->port));
        return 3;
    }
    gates_[ch->wid] = ch;
    ch->AddRef();
    ++count_;
    LeaveCriticalSection(&lock_);
    LOG(1, 493, L"[infogatemgr], infogate registered, wid:%d, ip:%s, port:%d",
        kMgrTag, func, static_cast<int>((i16)ch->wid), ipText, static_cast<int>(ch->port));
    return 0;
}

InfoGateChannel* InfoGateChannelMgr::FindInfoGate(u16 wid) {
    EnterCriticalSection(&lock_);
    std::map<u16, InfoGateChannel*>::iterator it = gates_.find(wid);
    InfoGateChannel* result = (it != gates_.end()) ? it->second : NULL;
    if (result) result->AddRef();
    LeaveCriticalSection(&lock_);
    return result;
}

bool InfoGateChannelMgr::replaceInfoGate(InfoGateChannel* ch) {
    static const wchar_t* func = L"InfoGateChannelMgr::replaceInfoGate";
    if (!ch) {
        LOG(0, 551, L"[infogatemgr], replace infogate fail; null parameter", kMgrTag, func);
        return false;
    }
    EnterCriticalSection(&lock_);
    std::map<u16, InfoGateChannel*>::iterator it = gates_.find(ch->wid);
    if (it != gates_.end()) {
        if (it->second) it->second->Release();
        gates_.erase(it);
    }
    gates_[ch->wid] = ch;
    ch->AddRef();
    LeaveCriticalSection(&lock_);
    return true;
}

bool InfoGateChannelMgr::BroadcastChangedRankingList(u8 seasonContentsType) {
    // UNVERIFIED: the original decompiled call omits changedTime, but the log and the "hcq"
    // wire format both carry it; the live logs contain real Unix timestamps.
    const u64 changedTime = static_cast<u64>(_time64(NULL));
    EnterCriticalSection(&lock_);
    for (std::map<u16, InfoGateChannel*>::iterator it = gates_.begin(); it != gates_.end(); ++it) {
        InfoGateChannel* ch = it->second;
        if (ch) ch->send("hcq", 4, static_cast<int>(seasonContentsType), (u64)changedTime);
    }
    LeaveCriticalSection(&lock_);
    LOG(1, 373, L"[%s], %s; ok, seasonContentsType:%d, changedTime:0x%I64X",
        kGateTag, kFuncBroadcast, static_cast<int>(seasonContentsType), (u64)changedTime);
    return true;
}

bool InfoGateChannelMgr::OnAccept(blood::Session* session) {
    LOG(3, 582, L"[infogate], 0x%.16I64X, %I64d, accept", kGateTag, L"InfoGateChannelMgr::OnAccept",
        (u64)(session ? session->id : 0), (u64)0);
    return true;
}

bool InfoGateChannelMgr::OnConnect(blood::Session* session) {
    CRASH(588, L"== CRASH == [infogate], 0x%.16I64X, %I64d, connect, invalid call",
          kGateTag, L"InfoGateChannelMgr::OnConnect", (u64)(session ? session->id : 0), (u64)0);
    return false;
}

void InfoGateChannelMgr::OnClose(blood::Session* session) {
    static const wchar_t* func = L"InfoGateChannelMgr::OnClose";
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    if (ch) {
        LOG(3, 599, L"[infogate], 0x%.16I64X, %I64d, close", kGateTag, func,
            (u64)session->id, (u64)ch->GetChannelValue());
        ch->Detach(session, false);
        ch->Release();
    } else {
        LOG(3, 604, L"[infogate], 0x%.16I64X, %I64d, close without channel", kGateTag, func,
            (u64)session->id, (u64)0);
    }
}

bool InfoGateChannelMgr::PacketHandler(blood::Session* session, blood::Packet* packet) {
    if (!session || !packet) {
        CRASH(611, L"== CRASH == [%s], %s; handle packet failed; invalid parameter",
              kGateTag, kFuncDispatch);
        return false;
    }
    if (!packet->current) {
        LOG(0, 618, L"[%s], %s; invalid packet; command is null, cmd:0x%p, sessionId:0x%I64X, portId:%u, sessionIndex:%u",
            kGateTag, kFuncDispatch, (void*)NULL, (u64)session->id,
            (u32)(session->id >> 32), (u32)session->id);
        return false;
    }
    const int cmd = static_cast<u16>(blood::Packet_GetCommand(packet));
    blood::Channel* channel = blood::Session::GetBoundChannel(session);
    const u64 widValue = channel ? channel->GetChannelValue() : 0;
    const int idx = cmd - cmdOffset_;
    if (cmd >= cmdOffset_ && idx >= 0 && idx < 16 && handlers_[idx] != NULL) {
        if (!channel) {
            if (cmd == unauthCmd_) {
                LOG(1, 638, L"[infogate], 0x%.16I64X, %I64d, handle start, cmd:%d",
                    kGateTag, kFuncDispatch, (u64)session->id, (u64)widValue, cmd);
                bool ok = handlers_[idx](session, packet);
                LOG(1, 640, L"[infogate], 0x%.16I64X, %I64d, handle end, cmd:%d",
                    kGateTag, kFuncDispatch, (u64)session->id, (u64)widValue, cmd);
                return ok;
            }
            LOG(0, 643, L"[infogate], 0x%.16I64X, %I64d, invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u",
                kGateTag, kFuncDispatch, (u64)session->id, (u64)widValue, cmd,
                (u32)(session->id >> 32), (u32)session->id);
            return false;
        }
        // No handle start/end logs in the authenticated path (handled by the packet pump).
        bool ok = blood::PacketPumpDispatch(blood::Network::Instance()->iocp(), session, packet,
                                            cmd, cmdOffset_, handlers_, fragmentHandlers_);
        channel->Release();
        return ok;
    }
    LOG(0, 620, L"[infogate], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d",
        kGateTag, kFuncDispatch, (u64)session->id, (u64)widValue, cmd);
    if (channel) channel->Release();
    return false;
}

InfoGateChannelMgr* TheInfoGateChannelMgr() {
    static InfoGateChannelMgr* mgr = new InfoGateChannelMgr();
    return mgr;
}

} // namespace ranking

#endif // RANKING_INFOGATECHANNEL_IMPL_SKIP
