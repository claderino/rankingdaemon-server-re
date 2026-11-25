// Private smoke test for the IOCP network core: loopback listener on port 22599.
// Links ONLY the twelve network files + RefCntObject.cpp + these local stubs.
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "../../RankingDaemon/src/BloodLib/NetworkInternal.h"
#include "../../RankingDaemon/src/BloodLib/PacketBufferHandler.h"
#include <new>
#include <stdio.h>

using namespace blood;

// ---------------------------------------------------------------------------------------------
// Stubs for the subsystems written by the other agents.
// ---------------------------------------------------------------------------------------------
namespace blood {

static u64 g_baseTick = 0;
u64 DaemonMillis() {
    if (g_baseTick == 0) g_baseTick = GetTickCount64();
    return GetTickCount64() - g_baseTick;
}
TimerQueue* DaemonTimers() { return NULL; }
static DelayedRelease g_delayed;
DelayedRelease& TheDelayedRelease() { return g_delayed; }

void LogWrite(int level, const wchar_t* file, int line, const wchar_t* fmt,
              const wchar_t*, const wchar_t*, ...) {
    wprintf(L"[%s:%d level=%d] %s\n", file ? file : L"?", line, level, fmt ? fmt : L"");
}
void LogWrite0(int level, const wchar_t* file, int line, const wchar_t* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    unsigned code = va_arg(ap, unsigned);
    wprintf(L"[%s:%d level=%d] %s (error %u)\n", file ? file : L"?", line, level,
            fmt ? fmt : L"", code);
    va_end(ap);
}
const wchar_t* LogLevelName(int) { return L""; }

void PacketBuffer::Destroy() { this->~PacketBuffer(); free(this); }
PacketBuffer* PacketBuffer::Acquire() {
    void* mem = calloc(1, sizeof(PacketBuffer));
    PacketBuffer* b = new (mem) PacketBuffer;
    b->size = 2;
    b->next = NULL;
    b->encryptedData = NULL;
    b->encryptedSize = 0;
    return b;
}

unsigned short ComposeFormatV(void* dest, int /*size*/, const char* fmt, int /*len*/, va_list ap) {
    u8* out = (u8*)dest;
    u8* start = out;
    for (const char* p = fmt; *p; ++p) {
        switch (*p) {
        case 'c': case 'Q': *out++ = (u8)va_arg(ap, int); break;
        case 'h': case 'E': case 'U': case 'C': case 'u': {
            u16 v = (u16)va_arg(ap, int);
            memcpy(out, &v, 2); out += 2; break;
        }
        case 'i': case 'd': {
            u32 v = (u32)va_arg(ap, int);
            memcpy(out, &v, 4); out += 4; break;
        }
        case 'q': {
            u64 v = va_arg(ap, u64);
            memcpy(out, &v, 8); out += 8; break;
        }
        default: break;
        }
    }
    return (unsigned short)(out - start);
}
unsigned short ComposeFormat(void* dest, int size, const char* fmt, int len, ...) {
    va_list ap; va_start(ap, len);
    unsigned short r = ComposeFormatV(dest, size, fmt, len, ap);
    va_end(ap); return r;
}
unsigned short DecomposeFormat(const void*, int, const char*, ...) { return 0; }
unsigned short DecomposeFormatV(const void*, int, const char*, va_list) { return 0; }

void Packet_Init(Packet* p) {
    p->splitter = NULL;
    p->current = p->first = p->last = NULL;
}
int Packet_GetSize(const Packet* p) { return p && p->current ? p->current->size : 0; }
u16 Packet_GetCommand(const Packet* p) {
    return p && p->current ? *(const u16*)p->current->Fields() : 0;
}
int Packet_GetFree(const Packet* p) { return p && p->current ? 4000 - p->current->size : 0; }
u8* Packet_GetEnd(const Packet* p) { return p && p->current ? p->current->End() : NULL; }
u8* Packet_BeginAppend(Packet*) { return NULL; }
u8* Packet_NewBuffer(Packet*, PacketUtil*) { return NULL; }
u16 Packet_ComposeAtV(Packet*, PacketUtil*, int, va_list) { return 0; }
u16 Packet_ComposeAt(Packet*, PacketUtil*, int, ...) { return 0; }
void Packet_AddBytes(Packet*, const void*, u16) {}
void Packet_Advance(Packet*, i16) {}
short Packet_Decompose(Packet*, const char*, ...) { return 0; }
void Packet_Release(Packet* p) {
    if (!p) return;
    PacketBuffer* b = p->first;
    while (b) { PacketBuffer* next = b->next; b->Release(); b = next; }
    p->splitter = NULL;
    p->current = p->first = p->last = NULL;
}
void Packet_Finalize(Packet*) {}
void Packet_CopyBody(const Packet* raw, Packet* clone) {
    Packet_Init(clone);
    if (!raw || !raw->current) return;
    u16 bodySize = (u16)(raw->current->size - 2);
    PacketBuffer* b = PacketBuffer::Acquire();
    memcpy(b->Fields(), raw->current->Fields(), bodySize);
    b->size = (u16)(bodySize + 2);
    clone->current = clone->first = clone->last = b;
}

int TrustedPacketBufferHandler::Validate(Session*, const u16* hdr, int avail, u16** out) {
    if (avail > 1) {
        int sz = *hdr;
        if (sz < 2 || sz > 4000) return -1;
        if (sz <= avail) { if (out) *out = (u16*)hdr; return sz; }
    }
    return 0;
}

FragmentPacketConcatenater::FragmentPacketConcatenater()
    : write_(NULL), size_(0), buffer_(NULL), capacity_(0), command_(0), total_(0) {}
FragmentPacketConcatenater::~FragmentPacketConcatenater() { free(buffer_); }
void FragmentPacketConcatenater::Reset() { size_ = 0; write_ = buffer_; }
bool FragmentPacketConcatenater::Add(const void*, u16) { return false; }
bool FragmentPacketConcatenater::Clone(const FragmentPacketConcatenater*) { return false; }
int FragmentPacketConcatenater::HeaderBytes(const u16*, u16) { return -1; }
bool FragmentPacketConcatenater::SessionAdd(PacketBuffer*, bool* complete) {
    if (complete) *complete = false;
    return false;
}
bool FragmentPacket_Clone(FragmentPacketConcatenater*, const FragmentPacketConcatenater*) {
    return false;
}
FragmentPacketSplitter::FragmentPacketSplitter() : command_(0), first_(NULL), last_(NULL) {}
bool FragmentPacketSplitter::AddBuffer(u16*, u16*) { return false; }
bool FragmentPacketSplitter::Finalize(u16*) { return false; }
void FragmentPacketSplitter::Clear() { first_ = last_ = NULL; }
void FragmentPacketSplitter::Reset() { command_ = 0; first_ = last_ = NULL; }

} // namespace blood

// ---------------------------------------------------------------------------------------------
// Test: accept one connection, receive one packet, echo it back.
// ---------------------------------------------------------------------------------------------
class EchoManager : public ChannelManager {
public:
    bool PacketHandler(Session* s, Packet* p) override {
        u16 cmd = Packet_GetCommand(p);
        const u8* fields = p->current->Fields();
        u16 value = fields != NULL && p->current->size >= 6
                    ? *(const u16*)(fields + 2) : 0;
        Session::SendFmt(s, "hh", (int)cmd, (int)value);
        return true;
    }
};

int main() {
    Network* net = Network::Create();
    if (!net || !net->Initialize(2)) { printf("net_smoke: initialize failed\n"); return 1; }
    EchoManager mgr;
    if (!net->OpenPort(1, 22599, 3, &mgr, 16) || !net->StartPort(1)) {
        printf("net_smoke: open port failed\n"); return 1;
    }
    SOCKET c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(22599);
    sin.sin_addr.S_un.S_addr = inet_addr("127.0.0.1");
    if (connect(c, (sockaddr*)&sin, sizeof(sin)) == SOCKET_ERROR) {
        printf("net_smoke: connect failed %d\n", WSAGetLastError());
        return 2;
    }
    u8 request[6] = { 6, 0, 3, 0, 5, 0 };
    if (send(c, (const char*)request, 6, 0) != 6) { printf("net_smoke: send failed\n"); return 3; }
    fd_set fds; FD_ZERO(&fds); FD_SET(c, &fds);
    timeval tv = { 5, 0 };
    int r = select(0, &fds, NULL, NULL, &tv);
    if (r <= 0) { printf("net_smoke: no echo (timeout)\n"); return 4; }
    u8 reply[6] = { 0 };
    int got = recv(c, (char*)reply, 6, 0);
    bool ok = got == 6 && memcmp(request, reply, 6) == 0;
    printf("net_smoke: %s (got %d bytes: %02x %02x %02x %02x %02x %02x)\n",
           ok ? "PASS" : "FAIL", got, reply[0], reply[1], reply[2],
           reply[3], reply[4], reply[5]);
    closesocket(c);
    net->Finalize();
    net->Release();
    return ok ? 0 : 5;
}
