// Ranking - game/world channel manager (original: GameChannel.cpp).
//
// The declaration block below is deliberately shared with GamePacketHandler.cpp: that translation
// unit includes this file with RANKING_GAMECHANNEL_IMPL_SKIP defined, so it sees the exact class
// layout without duplicating any symbol. The daemon can do the same to obtain the declarations.

#ifndef RANKING_GAMECHANNEL_DECL
#define RANKING_GAMECHANNEL_DECL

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

class GameChannel : public blood::Channel {
public:
    GameChannel(u16 serviceType, u16 id, u32 ip, u16 port);

    // vtable +0x38: idle time since this channel was created (logged by the dispatcher).
    u64 GetChannelValue() override;
    // sub_03460: compose and send through the bound session.
    bool send(const char* fmt, ...);

    u16 serviceType;   // +0x28: 1 = game world, 2 = arena
    u16 id;            // +0x2a: cluster id
    u32 ip;            // +0x2c: configured internal address (network byte order)
    u16 port;          // +0x30: internal port
    u64 created;       // creation tick (DaemonMillis)
};

// sub_03500 / sub_03690 - replies 7 and 8 of the game port.
bool SendRetrievePlayerRankingInfoOk(GameChannel* ch, u64 tid, const RankingInfo* info);
bool SendRetrievePlayerRankingInfoFail(GameChannel* ch, u64 tid, u8 playerType, u64 playerId,
                                       u8 seasonType, u16 reason);

class GameChannelMgr : public blood::ChannelManager {
public:
    GameChannelMgr();
    ~GameChannelMgr() override;

    void finalize();                                             // sub_038D0
    bool loadGameList(const wchar_t* xml);                       // sub_042C0
    bool updateGameList(const wchar_t* xml);                     // sub_04420

    u32  registerGame(GameChannel* game);                        // sub_048A0: 0 ok, 1 null, 3 duplicate
    GameChannel* FindGame(u16 serviceType, u16 id);              // sub_04A00: ADDED reference
    bool replaceGame(GameChannel* game);                         // sub_04AC0

    bool OnAccept(blood::Session* session) override;             // sub_04C20
    bool OnConnect(blood::Session* session) override;            // sub_04C70 (invalid call)
    void OnClose(blood::Session* session) override;              // sub_04CF0
    bool PacketHandler(blood::Session* session, blood::Packet* packet) override;  // sub_04DF0

    CRITICAL_SECTION lock_;                    // +0x08: protects the game table
    std::map<u32, GameChannel*> games_;        // key = (serviceType << 16) | id; values own a reference
    u64 count_;                                // +0x40: number of entries
    blood::PacketHandlerFn* handlers_;         // +0x50: RVA 0x9F290
    int cmdOffset_;                            // +0x58: 0
    blood::PacketHandlerFn* fragmentHandlers_; // +0x60: RVA 0xA0A50 (all zero)
    int unauthCmd_;                            // +0x68: 1
};

// sub_04580: writes the default game-list.config.xml (four lines).
bool CreateDefaultGameListXml(const wchar_t* path);

// The daemon must use this instance so that the hello handler sees the registered games.
GameChannelMgr* TheGameChannelMgr();

// The eight game handlers (defined in GamePacketHandler.cpp).
bool HandleRankingGame_HelloReq(blood::Session* session, blood::Packet* packet);
bool HandleRankingGame_PingReq(blood::Session* session, blood::Packet* packet);
bool RetrievePlayerRankingInfo(blood::Session* session, blood::Packet* packet);
bool RetrievePcRankingResultList(blood::Session* session, blood::Packet* packet);
bool LoadGuildRankingResultList(blood::Session* session, blood::Packet* packet);
bool InsertPlayerRatingScore(blood::Session* session, blood::Packet* packet);
bool InsertRankingScore(blood::Session* session, blood::Packet* packet);
bool DeletePlayer(blood::Session* session, blood::Packet* packet);

} // namespace ranking

#endif // RANKING_GAMECHANNEL_DECL

#ifndef RANKING_GAMECHANNEL_IMPL_SKIP

#include <shlobj.h>
#pragma comment(lib, "shell32.lib")   // SHCreateDirectoryExW

SOURCE_FILE("GameChannel.cpp");

namespace ranking {
namespace {

static const wchar_t* const kMgrTag = L"gamemgr";
static const wchar_t* const kGameTag = L"game";
static const wchar_t* const kChannelTag = L"game-channel";
static const wchar_t* const kListTag = L"daemon-list";
static const wchar_t* const kLoadFunc = L"GameChannelMgr::loadGameList";

// RVA 0x9F290, 8-byte stride, cmd-offset 0. Only these eight commands have handlers.
blood::PacketHandlerFn g_gameHandlers[24] = {
    NULL, &HandleRankingGame_HelloReq, NULL, &HandleRankingGame_PingReq,
    NULL, &RetrievePlayerRankingInfo, NULL, NULL, NULL, &RetrievePcRankingResultList,
    NULL, NULL, &LoadGuildRankingResultList, NULL, &InsertPlayerRatingScore, NULL,
    &InsertRankingScore, NULL, &DeletePlayer
};
// RVA 0xA0A50: 24 consecutive zero qwords in the process dump - no fragment handlers.
blood::PacketHandlerFn g_gameFragmentHandlers[24] = { NULL };

struct XmlGameRecord {
    u16 serviceType;
    u16 id;
    u32 ip;
    u16 port;
};

u32 CompositeKey(u16 serviceType, u16 id) { return ((u32)serviceType << 16) | (u32)id; }

// sub_081D0-style line writer: wide text -> UTF-8 -> WriteFile.
void WriteXmlLine(HANDLE file, const wchar_t* text) {
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (bytes <= 1) return;
    std::vector<char> buf(static_cast<size_t>(bytes));
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &buf[0], bytes, NULL, NULL);
    DWORD written = 0;
    WriteFile(file, &buf[0], static_cast<DWORD>(bytes - 1), &written, NULL);
}

// sub_03A10: parse <game service-type id ip-address internal-port/> through XmlReader_sv64.dll.
bool LoadGameListXml(const wchar_t* xml, std::vector<XmlGameRecord>& out) {
    static const wchar_t* func = L"LoadGameListXml";
    if (!xml || !*xml) {
        LOG(0, 0x8e, L"[gamemgr], setup game list fail, invalid xmlfile", kMgrTag, func);
        return false;
    }
    blood::XmlReaderApi api;
    if (!blood::XmlReader_Open(&api)) {
        LOG(0, 163, L"[gamemgr], setup game list fail, %s missing", kMgrTag, func, blood::kXmlReaderDllName);
        return false;
    }
    bool ok = false;
    blood::IXmlReader* reader = NULL;
    blood::IXmlDoc* doc = NULL;
    do {
        reader = api.CreateXmlReader ? api.CreateXmlReader() : NULL;
        if (!reader) { LOG(0, 170, L"[gamemgr], setup game list fail, create xmlreader fail", kMgrTag, func); break; }
        const wchar_t* loaded = L"";
        if (!blood::XmlReader_CheckVersion(api, &loaded)) {
            LOG(0, 177, L"[gamemgr], setup game list fail, xml version mismatch, current-version:%s, load-version:%s",
                kMgrTag, func, blood::kXmlReaderRequiredVersion, loaded);
            break;
        }
        if (!reader->Init(NULL, NULL, 0)) {
            LOG(0, 183, L"[gamemgr], setup game list fail, init xmlreader fail", kMgrTag, func);
            break;
        }
        doc = reader->ReadFile(xml);
        if (!doc) { LOG(0, 190, L"[gamemgr], setup game list fail, read xml file fail", kMgrTag, func); break; }

        blood::IXmlElement* root = doc->GetRootElement();
        for (blood::IXmlElement* e = root ? root->GetFirstChildElement() : NULL;
             e != NULL; e = e->GetNextSiblingElement()) {
            const wchar_t* name = e->GetName();
            if (name && _wcsicmp(name, L"game") == 0) {
                const wchar_t* st   = e->GetAttribute(L"service-type");
                const wchar_t* id   = e->GetAttribute(L"id");
                const wchar_t* ip   = e->GetAttribute(L"ip-address");
                const wchar_t* port = e->GetAttribute(L"internal-port");
                if (!st || !*st || !id || !*id || !ip || !*ip || !port || !*port) {
                    LOG(0, 219, L"[gamemgr], setup game list exception, invalid attribute value, line:%d",
                        kMgrTag, func, e->GetLine());
                    continue;
                }
                in_addr addr;
                if (!blood::WideToInetAddr(ip, &addr)) {
                    LOG(0, 219, L"[gamemgr], setup game list exception, invalid attribute value, line:%d",
                        kMgrTag, func, e->GetLine());
                    continue;
                }
                XmlGameRecord rec;
                rec.serviceType = static_cast<u16>(_wtoi(st));
                rec.id = static_cast<u16>(_wtoi(id));
                rec.ip = addr.s_addr;
                rec.port = static_cast<u16>(_wtoi(port));
                // The original's vector insertion replaces an earlier record with the same 4-byte key.
                bool replaced = false;
                for (size_t i = 0; i < out.size(); ++i) {
                    if (out[i].serviceType == rec.serviceType && out[i].id == rec.id) {
                        out[i] = rec;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced) out.push_back(rec);
            } else {
                LOG(0, 233, L"[gamemgr], setup game list exception, unknown element '%s', line:%d",
                    kMgrTag, func, name ? name : L"", e->GetLine());
            }
        }
        LOG(3, 253, L"[gamemgr], setup game list with xml complete, xml:%s", kMgrTag, func, xml);
        ok = true;
    } while (false);
    if (doc) reader->DestroyDoc(doc);
    if (reader) api.DestroyXmlReader(reader);
    blood::XmlReader_Close(&api);
    return ok;
}

// sub_04090: register new games / update the IP and port of known games.
bool ApplyGameList(GameChannelMgr* mgr, const std::vector<XmlGameRecord>& list) {
    static const wchar_t* func = L"ApplyGameList";
    if (list.empty()) {
        LOG(0, 275, L"[gamemgr], setup game list fail, null list", kMgrTag, func);
        return false;
    }
    for (size_t i = 0; i < list.size(); ++i) {
        const XmlGameRecord& rec = list[i];
        wchar_t ipText[16];
        wcsncpy_s(ipText, 16, blood::IpToWideString(rec.ip), 15);
        GameChannel* game = mgr->FindGame(rec.serviceType, rec.id);
        if (!game) {
            game = new GameChannel(rec.serviceType, rec.id, rec.ip, rec.port);
            mgr->registerGame(game);       // registerGame adds a reference
            game->Release();               // table owns the remaining one
            LOG(3, 296, L"[gamemgr], game serviceType:%d, id:%d added, ip:%s, port:%d",
                kMgrTag, func, static_cast<int>(rec.serviceType), static_cast<int>(rec.id), ipText,
                static_cast<int>(rec.port));
        } else {
            game->ip = rec.ip;
            game->port = rec.port;
            game->Release();
            LOG(3, 289, L"[gamemgr], game serviceType:%d, id:%d's ip/port changed, ip:%s, port:%d",
                kMgrTag, func, static_cast<int>(rec.serviceType), static_cast<int>(rec.id), ipText,
                static_cast<int>(rec.port));
        }
    }
    LOG(3, 302, L"[gamemgr], setup game list complete, game-list-count:%d",
        kMgrTag, func, static_cast<int>(list.size()));
    return true;
}

} // namespace

GameChannel::GameChannel(u16 st, u16 id_, u32 ip_, u16 port_)
    : serviceType(st), id(id_), ip(ip_), port(port_), created(blood::DaemonMillis()) {}

u64 GameChannel::GetChannelValue() { return blood::DaemonMillis() - created; }

bool GameChannel::send(const char* fmt, ...) {
    blood::Session* session = GetSession();       // GetSession is vtable +0x30 and adds a reference
    if (!session) {
        LOG(0, 38, L"[%s], %s; session is null, wid:%d", kChannelTag, L"GameChannel::send",
            static_cast<int>(id));
        return false;
    }
    va_list ap;
    va_start(ap, fmt);
    blood::Session::SendPacket(session, fmt, ap);
    va_end(ap);
    session->Release();
    return true;
}

bool SendRetrievePlayerRankingInfoOk(GameChannel* ch, u64 tid, const RankingInfo* info) {
    if (!ch || !info) return false;
    // UNVERIFIED: the final q is info->topRankerPrimaryScore (+0x90), not the logged topRankerId.
    bool ok = ch->send("hqQqciiqqisq", 7,
        (u64)tid, (int)info->playerType, (u64)info->playerId, (int)info->seasonContentsType,
        (int)info->ranking, (int)info->rankingPerJob, (u64)info->primaryScore,
        (u64)info->lastAccumulationRequestTime, (int)info->topRankerRanking,
        info->topRankerName, (u64)info->topRankerPrimaryScore);
    LOG(1, 38, L"[%s], %s; ret:%s, tid:0x%I64X, seasonContentsType:%d, playerType:%d, playerId:0x%I64X, job:%d, primaryScore:0x%I64X, lastAccumulationRequestTime:0x%I64Xranking:%d, rankingPerJob:%d, topRankerName:%s, topRankerId:0x%I64X, topRankerPrimaryScore:0x%I64X, topRankerRanking:%d",
        kChannelTag, L"SendRetrievePlayerRankingInfoOk", ok ? L"true" : L"false", (u64)tid,
        (int)info->seasonContentsType, (int)info->playerType, (u64)info->playerId,
        (int)info->job, (u64)info->primaryScore, (u64)info->lastAccumulationRequestTime,
        (int)info->ranking, (int)info->rankingPerJob, info->topRankerName,
        (u64)info->topRankerId, (u64)info->topRankerPrimaryScore, (int)info->topRankerRanking);
    return ok;
}

bool SendRetrievePlayerRankingInfoFail(GameChannel* ch, u64 tid, u8 playerType, u64 playerId,
                                       u8 seasonType, u16 reason) {
    if (!ch || !playerId) return false;
    bool ok = ch->send("hqQqcE", 8, (u64)tid, (int)playerType, (u64)playerId,
                       (int)seasonType, (int)reason);
    LOG(1, 89, L"[%s], %s; ret:%s, tid:0x%I64X, playerType:%d, playerId:0x%I64X, seasonContentsType:%d, failReason:%d",
        kChannelTag, L"SendRetrievePlayerRankingInfoFail", ok ? L"true" : L"false", (u64)tid,
        (int)playerType, (u64)playerId, (int)seasonType, (int)reason);
    return ok;
}

bool CreateDefaultGameListXml(const wchar_t* path) {
    static const wchar_t* func = L"CreateDefaultGameListXml";
    if (!path || !*path) {
        CRASH(366, L"== CRASH == [gamemgr], create game list xml fail, invalid parameter",
              kMgrTag, func);
        return false;
    }
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err != ERROR_PATH_NOT_FOUND) {
            LOG0(0, 377, L"[gamemgr], create game list xml fail, create file fail", kMgrTag, func,
                 static_cast<int>(err));
            return false;
        }
        wchar_t drive[_MAX_DRIVE], dir[_MAX_DIR], name[_MAX_FNAME], ext[_MAX_EXT], dirOnly[260];
        if (_wsplitpath_s(path, drive, _MAX_DRIVE, dir, _MAX_DIR, name, _MAX_FNAME, ext, _MAX_EXT)) {
            LOG(0, 389, L"[gamemgr], create game list xml fail, analyze path fail", kMgrTag, func);
            return false;
        }
        if (!drive[0] || !dir[0]) {
            LOG(0, 395, L"[gamemgr], create game list xml fail, not fully qualified file name, xml:%s",
                kMgrTag, func, path);
            return false;
        }
        if (_wmakepath_s(dirOnly, 260, drive, dir, NULL, NULL)) {
            LOG(0, 401, L"[gamemgr], create game list xml fail, make path fail", kMgrTag, func);
            return false;
        }
        if (SHCreateDirectoryExW(NULL, dirOnly, NULL) != ERROR_SUCCESS) {
            LOG0(0, 407, L"[gamemgr], create game list xml fail, make directory fail", kMgrTag, func,
                 static_cast<int>(GetLastError()));
            return false;
        }
        file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            LOG0(0, 414, L"[gamemgr], create game list xml fail, create file fail", kMgrTag, func,
                 static_cast<int>(GetLastError()));
            return false;
        }
    }
    WriteXmlLine(file, L"<?xml version='1.0' encoding='UTF-8'?>\r\n");
    WriteXmlLine(file, L"<game-list>\r\n");
    WriteXmlLine(file, L"    <!-- <game service-type='[1:game or 2:arena]' id='[cluster-id or arena-id]' ip-address='[internal-IP]' internal-port='[internal-port]'/> -->\r\n");
    WriteXmlLine(file, L"</game-list>\r\n");
    CloseHandle(file);
    return true;
}

GameChannelMgr::GameChannelMgr()
    : count_(0), handlers_(g_gameHandlers), cmdOffset_(0),
      fragmentHandlers_(g_gameFragmentHandlers), unauthCmd_(1) {
    InitializeCriticalSection(&lock_);
    LOG(1, 118, L"[gamemgr], game session manager initialized, packet-handler-list:%p, cmd-offset:%d",
        kMgrTag, L"GameChannelMgr::GameChannelMgr", (void*)handlers_, cmdOffset_);
}

GameChannelMgr::~GameChannelMgr() {
    finalize();
    DeleteCriticalSection(&lock_);
}

void GameChannelMgr::finalize() {
    EnterCriticalSection(&lock_);
    for (std::map<u32, GameChannel*>::iterator it = games_.begin(); it != games_.end(); ++it) {
        if (it->second) it->second->Release();
    }
    games_.clear();
    count_ = 0;
    LeaveCriticalSection(&lock_);
    LOG(1, 135, L"[gamemgr], game session manager finalized", kMgrTag, L"GameChannelMgr::finalize");
}

bool GameChannelMgr::loadGameList(const wchar_t* xml) {
    std::vector<XmlGameRecord> list;
    if (!xml || !*xml) {
        LOG(0, 0x8e, L"[gamemgr], setup game list fail, invalid xmlfile", kMgrTag, kLoadFunc);
        return false;
    }
    if (!LoadGameListXml(xml, list) || !ApplyGameList(this, list)) {
        LOG(0, 313, L"[daemon-list], load fail; load xml fail", kListTag, kLoadFunc);
        return false;
    }
    LOG(3, 330, L"[gamemgr], game load ok, final-count:%d, xml:%s", kMgrTag, kLoadFunc,
        static_cast<int>(count_), xml);
    return true;
}

bool GameChannelMgr::updateGameList(const wchar_t* xml) {
    static const wchar_t* func = L"GameChannelMgr::updateGameList";
    std::vector<XmlGameRecord> list;
    if (!xml || !*xml) {
        LOG(0, 0x8e, L"[gamemgr], setup game list fail, invalid xmlfile", kMgrTag, func);
        return false;
    }
    if (!LoadGameListXml(xml, list) || !ApplyGameList(this, list)) {
        LOG(0, 341, L"[daemon-list], update fail; load xml fail", kListTag, func);
        return false;
    }
    LOG(3, 358, L"[gamemgr], game load ok, final-count:%d, xml:%s", kMgrTag, func,
        static_cast<int>(count_), xml);
    return true;
}

u32 GameChannelMgr::registerGame(GameChannel* game) {
    static const wchar_t* func = L"GameChannelMgr::registerGame";
    if (!game) {
        LOG(0, 462, L"[gamemgr], register game fail; null world parameter", kMgrTag, func);
        return 1;
    }
    const u32 key = CompositeKey(game->serviceType, game->id);
    wchar_t ipText[16];
    wcsncpy_s(ipText, 16, blood::IpToWideString(game->ip), 15);
    EnterCriticalSection(&lock_);
    if (games_.find(key) != games_.end()) {
        LeaveCriticalSection(&lock_);
        LOG(0, 484, L"[gamemgr], register game fail; already exists, req-serviceType:%d, req-id:%d, req-ip:%s, req-port:%d",
            kMgrTag, func, static_cast<int>(game->serviceType), static_cast<int>(game->id),
            ipText, static_cast<int>(game->port));
        return 3;
    }
    games_[key] = game;
    game->AddRef();
    ++count_;
    LeaveCriticalSection(&lock_);
    LOG(1, 480, L"[gamemgr], game registered, serviceType:%d, id:%d, ip:%s, port:%d",
        kMgrTag, func, static_cast<int>(game->serviceType), static_cast<int>(game->id),
        ipText, static_cast<int>(game->port));
    return 0;
}

GameChannel* GameChannelMgr::FindGame(u16 serviceType, u16 id) {
    const u32 key = CompositeKey(serviceType, id);
    EnterCriticalSection(&lock_);
    std::map<u32, GameChannel*>::iterator it = games_.find(key);
    GameChannel* result = (it != games_.end()) ? it->second : NULL;
    if (result) result->AddRef();
    LeaveCriticalSection(&lock_);
    return result;
}

bool GameChannelMgr::replaceGame(GameChannel* game) {
    static const wchar_t* func = L"GameChannelMgr::replaceGame";
    if (!game) {
        LOG(0, 542, L"[gamemgr], replace game fail; null parameter", kMgrTag, func);
        return false;
    }
    const u32 key = CompositeKey(game->serviceType, game->id);
    EnterCriticalSection(&lock_);
    std::map<u32, GameChannel*>::iterator it = games_.find(key);
    if (it != games_.end()) {
        if (it->second) it->second->Release();
        games_.erase(it);
    }
    games_[key] = game;
    game->AddRef();
    LeaveCriticalSection(&lock_);
    return true;
}

bool GameChannelMgr::OnAccept(blood::Session* session) {
    LOG(3, 575, L"[game], 0x%.16I64X, %I64d, accept", kGameTag, L"GameChannelMgr::OnAccept",
        (u64)(session ? session->id : 0), (u64)0);
    return true;
}

bool GameChannelMgr::OnConnect(blood::Session* session) {
    CRASH(581, L"== CRASH == [game], 0x%.16I64X, %I64d, connect, invalid call",
          kGameTag, L"GameChannelMgr::OnConnect", (u64)(session ? session->id : 0), (u64)0);
    return false;
}

void GameChannelMgr::OnClose(blood::Session* session) {
    static const wchar_t* func = L"GameChannelMgr::OnClose";
    blood::Channel* ch = blood::Session::GetBoundChannel(session);
    if (ch) {
        LOG(3, 590, L"[game], 0x%.16I64X, %I64d, close", kGameTag, func,
            (u64)session->id, (u64)ch->GetChannelValue());
        ch->Detach(session, false);
        ch->Release();
    } else {
        LOG(3, 595, L"[game], 0x%.16I64X, %I64d, close without channel", kGameTag, func,
            (u64)session->id, (u64)0);
    }
}

bool GameChannelMgr::PacketHandler(blood::Session* session, blood::Packet* packet) {
    static const wchar_t* func = L"GameChannelMgr::PacketHandler";
    if (!session || !packet) {
        CRASH(602, L"== CRASH == [%s], %s; handle packet failed; invalid parameter", kGameTag, func);
        return false;
    }
    if (!packet->current) {
        // sub_04DF0 logs this at 0x261 (609); the report's table does not list this record.
        LOG(0, 609, L"[%s], %s; invalid packet; command is null, cmd:0x%p, sessionId:0x%I64X, portId:%u, sessionIndex:%u",
            kGameTag, func, (void*)NULL, (u64)session->id, (u32)(session->id >> 32), (u32)session->id);
        return false;
    }
    // The command is the first field of the received buffer; the original loads it signed.
    const int cmd = static_cast<short>(blood::Packet_GetCommand(packet));
    blood::Channel* channel = blood::Session::GetBoundChannel(session);
    const u64 idle = channel ? channel->GetChannelValue() : 0;
    const int idx = cmd - cmdOffset_;
    if (cmd >= cmdOffset_ && idx >= 0 && idx < 24 && handlers_[idx] != NULL) {
        if (!channel) {
            if (cmd == unauthCmd_) {
                LOG(1, 629, L"[game], 0x%.16I64X, %I64d, handle start, cmd:%d", kGameTag, func,
                    (u64)session->id, (u64)idle, cmd);
                bool ok = handlers_[idx](session, packet);
                LOG(1, 631, L"[game], 0x%.16I64X, %I64d, handle end, cmd:%d", kGameTag, func,
                    (u64)session->id, (u64)idle, cmd);
                return ok;
            }
            LOG(0, 634, L"[game], 0x%.16I64X, %I64d, invalid packet command of not authorized session, command:%d, portId:%u, sessionIndex:%u",
                kGameTag, func, (u64)session->id, (u64)idle, cmd,
                (u32)(session->id >> 32), (u32)session->id);
            return false;
        }
        // Fragment table is empty; the normal IOCP packet pump runs every authed handler.
        bool ok = blood::PacketPumpDispatch(blood::Network::Instance()->iocp(), session, packet,
                                            cmd, cmdOffset_, handlers_, fragmentHandlers_);
        channel->Release();
        return ok;
    }
    LOG(0, 619, L"[game], 0x%.16I64X, %I64d, handle fail, no such cmd, cmd:%d", kGameTag, func,
        (u64)session->id, (u64)idle, cmd);
    if (channel) channel->Release();
    return false;
}

GameChannelMgr* TheGameChannelMgr() {
    static GameChannelMgr* mgr = new GameChannelMgr();
    return mgr;
}

} // namespace ranking

#endif // RANKING_GAMECHANNEL_IMPL_SKIP
