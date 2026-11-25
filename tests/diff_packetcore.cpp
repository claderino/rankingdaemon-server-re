// Differential test of the reconstructed packet core against the ORIGINAL RankingDaemon code.
//
//   diff_packetcore.exe <RankingDaemon.oracle.dll>
//
// The original image is loaded as a DLL (imports resolved, entry point not run).  Its logger
// pointer is cleared so its trace calls become no-ops.  The original objects are laid out
// byte-exactly (PacketUtil 0xA8, FragmentPacketSplitter 0x20, Packet 0x20, buffers = u16 arrays
// whose first word is the wire size) and the original functions are called by RVA.  Every step
// (SetFormat, ComposeAtV, BeginRepeat/NextElement/EndRepeat, manual buffer chaining through
// Splitter::AddBuffer, AddBytes, Finalize, Validate) is replayed on both sides; return values,
// buffer bytes, sizes, the complete cursor state and the splitter state must match.
//
// The original's Packet_NewBuffer is NOT called: its TLS buffer pool is not initialised in the
// loaded image.  Chaining is emulated by hand in exactly the same way on both sides.
// BloodLib.h includes winsock2.h before windows.h (an include-order requirement of the SDK).
#include "../RankingDaemon/src/BloodLib/BloodLib.h"

#include <stdarg.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../RankingDaemon/src/BloodLib/Packet.h"
#include "../RankingDaemon/src/BloodLib/PacketBufferHandler.h"
#include "../RankingDaemon/src/BloodLib/PacketUtil.h"
#include "../RankingDaemon/src/BloodLib/FragmentPacket.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef short i16;

static HMODULE g_orig = NULL;
static long g_fail = 0, g_total = 0;
static std::string g_what;

static LONG WINAPI OnCrash(EXCEPTION_POINTERS* ep) {
    printf("\nCRASH code %08lX at %p", ep->ExceptionRecord->ExceptionCode,
           ep->ExceptionRecord->ExceptionAddress);
    if (ep->ExceptionRecord->ExceptionCode == 0xC000FFFF) {
        if (ep->ExceptionRecord->NumberParameters >= 3) {
            // our own Assert_FailA: info = { file, line, text }
            const wchar_t* file = (const wchar_t*)ep->ExceptionRecord->ExceptionInformation[0];
            int line = (int)ep->ExceptionRecord->ExceptionInformation[1];
            const wchar_t* text = (const wchar_t*)ep->ExceptionRecord->ExceptionInformation[2];
            printf("  ASSERT(mine) %ls:%d %ls", file ? file : L"?", line, text ? text : L"?");
        } else if (ep->ExceptionRecord->NumberParameters >= 1) {
            // the original's Assert_FailA (sub_2FF00): one parameter, a heap block
            // { const wchar_t* file; int line; wchar_t text[] }
            const u8* blk = (const u8*)ep->ExceptionRecord->ExceptionInformation[0];
            printf("  ASSERT(orig) nparams=%lu info: %p", ep->ExceptionRecord->NumberParameters, blk);
            if (blk) {
                const wchar_t* file = *(const wchar_t* const*)blk;
                int line = *(const int*)(blk + 8);
                printf(" file=%p line=%d text='", file, line);
                const wchar_t* text = (const wchar_t*)(blk + 0xC);
                for (int i = 0; text && i < 120 && text[i]; ++i) putchar(text[i] < 128 ? (char)text[i] : '?');
                printf("'");
            }
            // find the return address into the original image on the stack
            if (g_orig) {
                u64* sp = (u64*)ep->ContextRecord->Rsp;
                for (int i = 0; i < 40; ++i) {
                    u64 v = sp[i];
                    if ((HMODULE)v >= g_orig && (HMODULE)v < (HMODULE)((char*)g_orig + 0x400000)) {
                        printf("  caller in original at RVA %#llx", (unsigned long long)(v - (uintptr_t)g_orig));
                        break;
                    }
                }
            }
        }
    }
    MEMORY_BASIC_INFORMATION mbi;
    memset(&mbi, 0, sizeof(mbi));
    VirtualQuery(ep->ExceptionRecord->ExceptionAddress, &mbi, sizeof(mbi));
    wchar_t mod[MAX_PATH] = L"?";
    if (mbi.AllocationBase) GetModuleFileNameW((HMODULE)mbi.AllocationBase, mod, MAX_PATH);
    printf(" in %ls +%#llx", mod,
           (unsigned long long)((uintptr_t)ep->ExceptionRecord->ExceptionAddress - (uintptr_t)mbi.AllocationBase));
    printf(", %s\n", g_what.c_str());
    printf("   nparams=%lu info:", ep->ExceptionRecord->NumberParameters);
    for (ULONG i = 0; i < ep->ExceptionRecord->NumberParameters && i < 6; ++i)
        printf(" %p", (void*)ep->ExceptionRecord->ExceptionInformation[i]);
    printf("\n");
    if (ep->ExceptionRecord->NumberParameters >= 3) {
        printf("   info2 as text: %ls\n",
               (const wchar_t*)ep->ExceptionRecord->ExceptionInformation[2]);
    }
    MEMORY_BASIC_INFORMATION mi2; memset(&mi2, 0, sizeof(mi2));
    VirtualQuery((void*)ep->ExceptionRecord->ExceptionInformation[1], &mi2, sizeof(mi2));
    if (mi2.AllocationBase) {
        wchar_t mn[MAX_PATH] = L"?";
        GetModuleFileNameW((HMODULE)mi2.AllocationBase, mn, MAX_PATH);
        printf("   info1 in %ls +%#llx\n", mn,
               (unsigned long long)((uintptr_t)ep->ExceptionRecord->ExceptionInformation[1] - (uintptr_t)mi2.AllocationBase));
    }
    CONTEXT* c = ep->ContextRecord;
    printf("   rip=%llx rsp=%llx rcx=%llx rdx=%llx r8=%llx r9=%llx\n",
           (unsigned long long)c->Rip, (unsigned long long)c->Rsp,
           (unsigned long long)c->Rcx, (unsigned long long)c->Rdx,
           (unsigned long long)c->R8, (unsigned long long)c->R9);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void Fail(const char* label, const std::string& what) {
    if (++g_fail > 30) return;
    printf("FAIL %s: %s\n", label, what.c_str());
}

// ---------------------------------------------------------------------------------------------
// Original function signatures and object layouts (see the briefing, fact 5).
// ---------------------------------------------------------------------------------------------
typedef void (__cdecl *O_SetFormat)(void*, const char*, int);
typedef void (__cdecl *O_AddSubIndex)(void*, int);
typedef void (__cdecl *O_AdjustCounts)(void*, void*, void*);
typedef const char* (__cdecl *O_CurrentFormat)(void*);
typedef void (__cdecl *O_SkipRepeatBlockAt)(void*);
typedef void (__cdecl *O_BeginRepeat)(void*, void*);
typedef void (__cdecl *O_EndRepeat)(void*);
typedef u16 (__cdecl *O_ComposeAtV)(void*, void*, int, void*);
typedef void (__cdecl *O_Advance)(void*, i16);
typedef void (__cdecl *O_AddBytes)(void*, const void*, u16);
typedef bool (__cdecl *O_AddBuffer)(void*, u16*, u16*);
typedef bool (__cdecl *O_Finalize)(void*, u16*);
typedef void (__cdecl *O_Clear)(void*);
typedef int (__cdecl *O_Validate)(void*, void*, const u16*, int, void*, u16**);

struct OUtil { unsigned char b[0xA8]; };
struct OSplitter { unsigned char b[0x20]; };
struct OPacket { void* splitter; u16* current; u16* first; u16* last; };
struct OBuffer { u16 w[2001]; };                 // w[0] = size, bytes follow

static u16* OCount(void* u, int i) { return *(u16**)((char*)u + 0x18 + 8 * i); }   // the stored countSlot pointer
static int* OStart(void* u, int i) { return (int*)((char*)u + 0x30 + 4 * i); }
static int& OIndex(void* u) { return *(int*)((char*)u + 0x14); }
static int& ODepth(void* u) { return *(int*)((char*)u + 0x3c); }
static int& OSubTop(void* u) { return *(int*)((char*)u + 0xa0); }
static const char*& OFmt(void* u) { return *(const char**)((char*)u + 0x08); }
static int& OFmtLen(void* u) { return *(int*)((char*)u + 0x10); }
static u16* OSplitCmd(void* s) { return (u16*)((char*)s + 0x08); }
static u32** OSplitFirst(void* s) { return (u32**)((char*)s + 0x10); }
static u32** OSplitLast(void* s) { return (u32**)((char*)s + 0x18); }

// ---------------------------------------------------------------------------------------------
// A scenario is a list of steps replayed identically on both sides.
// ---------------------------------------------------------------------------------------------
struct Step {
    enum Kind { kCompose, kBegin, kEnd, kNext, kNewBuffer, kAddBytes, kFinalize } kind;
    int n;                       // field count for kCompose, byte count for kAddBytes, depth for kNext
    int nargs;
    u64 args[16];
    Step(Kind k, int v = 0) : kind(k), n(v), nargs(0) { memset(args, 0, sizeof(args)); }
};

static u64 NextArg(u64& seed) {
    seed += 0x9E3779B97F4A7C15ull;
    u64 z = seed;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static void AddCompose(std::vector<Step>& s, int n, u64& seed) {
    Step st(Step::kCompose, n);
    st.nargs = n;
    for (int i = 0; i < n && i < 16; ++i) st.args[i] = NextArg(seed);
    s.push_back(st);
}

static u8 g_pattern[4000];

// ---------------------------------------------------------------------------------------------
// Side interface
// ---------------------------------------------------------------------------------------------
struct Side {
    virtual ~Side() {}
    virtual void SetFormat(const char* fmt, int start) = 0;
    virtual void Compose(int n, const u64* args) = 0;
    virtual void Begin() = 0;
    virtual void End() = 0;
    virtual void Next(int depth) = 0;
    virtual void NewBuffer() = 0;
    virtual void AddBytes(int len) = 0;
    virtual void Finalize() = 0;
    virtual int Count() const = 0;
    virtual u16* Header(int i) const = 0;
    virtual int CurrentIndex() const = 0;
    virtual int FirstIndex() const = 0;
    virtual int LastIndex() const = 0;
    virtual const char* Format() const = 0;
    virtual int FormatLen() const = 0;
    virtual int Index() const = 0;
    virtual int Depth() const = 0;
    virtual int SubTop() const = 0;
    virtual u16* CountSlot(int i) const = 0;
    virtual int* StartIndex(int i) const = 0;
    virtual u16 SplitterCommand() const = 0;
    virtual u32* SplitterFirst() const = 0;
    virtual u32* SplitterLast() const = 0;
    virtual bool HasSplitter() const = 0;
    virtual int Free() const = 0;               // bytes still writable into the current buffer
};

static int IndexOf(const Side& s, const void* p) {
    for (int i = 0; i < s.Count(); ++i) {
        u16* h = s.Header(i);
        if ((const u8*)p >= (const u8*)h && (const u8*)p < (const u8*)h + *h) {
            return i;
        }
    }
    return -1;
}

static std::string PtrDesc(const Side& s, const void* p) {
    if (!p) return "null";
    int idx = IndexOf(s, p);
    if (idx < 0) return "foreign";
    char b[48];
    _snprintf_s(b, sizeof(b), _TRUNCATE, "buf%d+%d", idx,
                (int)((const u8*)p - (const u8*)s.Header(idx)));
    return b;
}

static void Compare(const Side& o, const Side& m, const char* label) {
    ++g_total;
    char msg[256];
    if (o.Count() != m.Count()) {
        _snprintf_s(msg, sizeof(msg), _TRUNCATE, "buffer count %d vs %d", o.Count(), m.Count());
        Fail(label, msg); return;
    }
    for (int i = 0; i < o.Count(); ++i) {
        u16* a = o.Header(i);
        u16* b = m.Header(i);
        if (*a != *b) {
            _snprintf_s(msg, sizeof(msg), _TRUNCATE, "buf%d size %u vs %u", i, *a, *b);
            Fail(label, msg); return;
        }
        if (memcmp(a, b, *a) != 0) {
            int k = 0; while (k < *a && ((u8*)a)[k] == ((u8*)b)[k]) ++k;
            _snprintf_s(msg, sizeof(msg), _TRUNCATE, "buf%d byte %d: %02X vs %02X", i, k,
                        ((u8*)a)[k], ((u8*)b)[k]);
            Fail(label, msg); return;
        }
    }
    if (o.CurrentIndex() != m.CurrentIndex() || o.FirstIndex() != m.FirstIndex() ||
        o.LastIndex() != m.LastIndex()) {
        _snprintf_s(msg, sizeof(msg), _TRUNCATE, "chain links %d/%d/%d vs %d/%d/%d",
                    o.CurrentIndex(), o.FirstIndex(), o.LastIndex(),
                    m.CurrentIndex(), m.FirstIndex(), m.LastIndex());
        Fail(label, msg); return;
    }
    if (o.Format() != m.Format() || o.FormatLen() != m.FormatLen() || o.Index() != m.Index() ||
        o.Depth() != m.Depth() || o.SubTop() != m.SubTop()) {
        _snprintf_s(msg, sizeof(msg), _TRUNCATE,
                    "util state fmt %p/%p len %d/%d index %d/%d depth %d/%d subTop %d/%d",
                    (const void*)o.Format(), (const void*)m.Format(), o.FormatLen(), m.FormatLen(),
                    o.Index(), m.Index(), o.Depth(), m.Depth(), o.SubTop(), m.SubTop());
        Fail(label, msg); return;
    }
    for (int i = 0; i < 3; ++i) {
        if (PtrDesc(o, o.CountSlot(i)) != PtrDesc(m, m.CountSlot(i)) ||
            *o.StartIndex(i) != *m.StartIndex(i)) {
            std::string d = "countSlot/start[";
            d += (char)('0' + i);
            char p[96];
            _snprintf_s(p, sizeof(p), _TRUNCATE, "%s(%p) vs %s(%p)",
                        PtrDesc(o, o.CountSlot(i)).c_str(), (const void*)o.CountSlot(i),
                        PtrDesc(m, m.CountSlot(i)).c_str(), (const void*)m.CountSlot(i));
            d += "] "; d += p;
            char b[64]; _snprintf_s(b, sizeof(b), _TRUNCATE, " (start %d vs %d)",
                                    *o.StartIndex(i), *m.StartIndex(i));
            d += b;
            Fail(label, d); return;
        }
    }
    if (o.HasSplitter() != m.HasSplitter()) { Fail(label, "splitter presence differs"); return; }
    if (o.HasSplitter()) {
        if (o.SplitterCommand() != m.SplitterCommand() ||
            PtrDesc(o, o.SplitterFirst()) != PtrDesc(m, m.SplitterFirst()) ||
            PtrDesc(o, o.SplitterLast()) != PtrDesc(m, m.SplitterLast())) {
            std::string d = "splitter cmd ";
            char b[128]; _snprintf_s(b, sizeof(b), _TRUNCATE, "%u vs %u, first %s vs %s, last %s vs %s",
                                     o.SplitterCommand(), m.SplitterCommand(),
                                     PtrDesc(o, o.SplitterFirst()).c_str(),
                                     PtrDesc(m, m.SplitterFirst()).c_str(),
                                     PtrDesc(o, o.SplitterLast()).c_str(),
                                     PtrDesc(m, m.SplitterLast()).c_str());
            d += b; Fail(label, d); return;
        }
    }
}

static void Run(Side& side, const std::vector<Step>& steps) {
    for (size_t i = 0; i < steps.size(); ++i) {
        const Step& st = steps[i];
        // Never let a step overflow the current buffer: the original asserts fatally on
        // overflow. Callers in the original do exactly this check before composing.
        int need = 0;
        if (st.kind == Step::kCompose) need = st.n > 0 ? st.n * 9 : 64;
        else if (st.kind == Step::kAddBytes) need = st.n;
        else if (st.kind == Step::kBegin) need = 2;
        if (need && side.Free() < need) side.NewBuffer();
        switch (st.kind) {
            case Step::kCompose: side.Compose(st.n, st.args); break;
            case Step::kBegin: side.Begin(); break;
            case Step::kEnd: side.End(); break;
            case Step::kNext: side.Next(st.n); break;
            case Step::kNewBuffer: side.NewBuffer(); break;
            case Step::kAddBytes: side.AddBytes(st.n); break;
            case Step::kFinalize: side.Finalize(); break;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// ORIGINAL side
// ---------------------------------------------------------------------------------------------
struct OrigSide : Side {
    OUtil util;
    OSplitter splitter;
    OPacket packet;
    std::vector<OBuffer*> bufs;
    O_SetFormat setFormat;
    O_AddSubIndex addSubIndex;
    O_AdjustCounts adjustCounts;
    O_CurrentFormat currentFormat;
    O_SkipRepeatBlockAt skipBlock;
    O_BeginRepeat beginRepeat;
    O_EndRepeat endRepeat;
    O_ComposeAtV composeAtV;
    O_Advance advance;
    O_AddBytes addBytes;
    O_AddBuffer addBuffer;
    O_Finalize finalize;

    explicit OrigSide(u16 command, bool fragmented) {
        memset(&util, 0xCC, sizeof(util));
        memset(&splitter, 0xCC, sizeof(splitter));
        memset(&packet, 0, sizeof(packet));
        void** vu = (void**)((char*)g_orig + 0x62870);
        void** vs = (void**)((char*)g_orig + 0x628B0);
        *(void**)util.b = (void*)vu;
        // The original constructor initialises these; SetFormat alone does not.
        OFmt(&util) = NULL;
        OFmtLen(&util) = 0;
        OIndex(&util) = 0;
        ODepth(&util) = -1;
        OSubTop(&util) = -1;
        for (int i = 0; i < 3; ++i) {
            *(u16***)((char*)util.b + 0x18 + 8 * i) = NULL;   // the stored countSlot pointer
            *OStart(&util, i) = 0;
        }
        *(void**)splitter.b = (void*)vs;
        *OSplitCmd(&splitter) = command;
        *OSplitFirst(&splitter) = NULL;
        *OSplitLast(&splitter) = NULL;
        packet.splitter = fragmented ? (void*)&splitter : NULL;
        setFormat = (O_SetFormat)vu[1];
        addSubIndex = (O_AddSubIndex)vu[2];
        adjustCounts = (O_AdjustCounts)vu[4];
        currentFormat = (O_CurrentFormat)vu[5];
        skipBlock = (O_SkipRepeatBlockAt)vu[7];
        addBuffer = (O_AddBuffer)vs[0];
        finalize = (O_Finalize)vs[1];
        beginRepeat = (O_BeginRepeat)((char*)g_orig + 0x2E6F0);
        endRepeat = (O_EndRepeat)((char*)g_orig + 0x2E9C0);
        composeAtV = (O_ComposeAtV)((char*)g_orig + 0x2C560);
        advance = (O_Advance)((char*)g_orig + 0x2C730);
        addBytes = (O_AddBytes)((char*)g_orig + 0x2C660);
    }
    ~OrigSide() { for (size_t i = 0; i < bufs.size(); ++i) delete bufs[i]; }

    void SetFormat(const char* fmt, int start) override { setFormat(&util, fmt, start); }
    void Compose(int n, const u64* args) override {
        g_what = "original ComposeAtV";
        u16 r = composeAtV(&packet, &util, n, (void*)args);
        g_what.clear();
        (void)r;
    }
    void Begin() override { g_what = "original BeginRepeat"; beginRepeat(&util, &packet); g_what.clear(); }
    void End() override { g_what = "original EndRepeat"; endRepeat(&util); g_what.clear(); }
    void Next(int depth) override {
        // Compilers inlined this after each element; the sub[] stack is never used here.
        int i = OStart(&util, depth)[0] + 1;
        if (OSubTop(&util) < 0) OIndex(&util) = i;
        // sub[] entries are left untouched (subTop stays -1 in every scenario).
        u16* slot = OCount(&util, depth);
        if (slot) ++*slot;
    }
    void NewBuffer() override {
        u16* old = packet.current;
        u8* oldEnd = old ? (u8*)old + *old : NULL;
        OBuffer* b = new OBuffer;
        memset(b->w, 0xCD, sizeof(b->w));
        b->w[0] = 2;
        if (!packet.first) packet.first = b->w;
        packet.last = b->w;
        packet.current = b->w;
        bufs.push_back(b);
        if (packet.splitter) {
            g_what = "original AddBuffer";
            bool ok = addBuffer(&splitter, old, b->w);
            g_what.clear();
            if (!ok) { Fail("original AddBuffer returned false", "unexpected"); return; }
        }
        g_what = "original AdjustCounts";
        adjustCounts(&util, &packet, oldEnd);
        g_what.clear();
    }
    void AddBytes(int len) override {
        g_what = "original AddBytes"; addBytes(&packet, g_pattern, (u16)len); g_what.clear();
    }
    void Finalize() override {
        if (packet.splitter) {
            g_what = "original Finalize"; finalize(&splitter, packet.current); g_what.clear();
        }
    }
    int Count() const override { return (int)bufs.size(); }
    u16* Header(int i) const override { return bufs[i]->w; }
    int CurrentIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i]->w == packet.current) return i; return -1;
    }
    int FirstIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i]->w == packet.first) return i; return -1;
    }
    int LastIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i]->w == packet.last) return i; return -1;
    }
    const char* Format() const override { return OFmt((void*)&util); }
    int FormatLen() const override { return OFmtLen((void*)&util); }
    int Index() const override { return OIndex((void*)&util); }
    int Depth() const override { return ODepth((void*)&util); }
    int SubTop() const override { return OSubTop((void*)&util); }
    u16* CountSlot(int i) const override { return OCount((void*)&util, i); }
    int* StartIndex(int i) const override { return OStart((void*)&util, i); }
    u16 SplitterCommand() const override { return *OSplitCmd((void*)&splitter); }
    u32* SplitterFirst() const override { return *OSplitFirst((void*)&splitter); }
    u32* SplitterLast() const override { return *OSplitLast((void*)&splitter); }
    bool HasSplitter() const override { return packet.splitter != NULL; }
    int Free() const override { return packet.current ? 4000 - *packet.current : 4000; }
};

// ---------------------------------------------------------------------------------------------
// RECONSTRUCTION side
// ---------------------------------------------------------------------------------------------
struct MineSide : Side {
    blood::PacketUtil util;
    blood::FragmentPacketSplitter splitter;
    blood::Packet packet;
    std::vector<blood::PacketBuffer*> bufs;
    bool fragmented;

    explicit MineSide(u16 command, bool frag) : fragmented(frag) {
        blood::Packet_Init(&packet);
        splitter.SetCommand(command);
        splitter.Clear();
        if (frag) packet.splitter = &splitter;
    }
    ~MineSide() { blood::Packet_Release(&packet); }

    void SetFormat(const char* fmt, int start) override { util.SetFormat(fmt, start); }
    void Compose(int n, const u64* args) override {
        g_what = "mine ComposeAtV";
        blood::Packet_ComposeAtV(&packet, &util, n, (va_list)args);
        g_what.clear();
    }
    void Begin() override { g_what = "mine BeginRepeat"; util.BeginRepeat(&packet); g_what.clear(); }
    void End() override { g_what = "mine EndRepeat"; util.EndRepeat(); g_what.clear(); }
    void Next(int depth) override { (void)depth; util.NextElement(); }
    void NewBuffer() override {
        blood::PacketBuffer* old = packet.current;
        u8* oldEnd = blood::Packet_GetEnd(&packet);
        blood::PacketBuffer* b = blood::PacketBuffer::Acquire();
        memset(b->Fields(), 0xCD, blood::PacketBuffer::kCapacity);
        b->size = 2;
        b->next = NULL;
        if (!packet.first) packet.first = b;
        else packet.last->next = b;
        packet.last = b;
        packet.current = b;
        bufs.push_back(b);
        if (packet.splitter) {
            g_what = "mine AddBuffer";
            if (!splitter.AddBuffer(old ? (u16*)&old->size : NULL, (u16*)&b->size)) {
                Fail("mine AddBuffer returned false", "unexpected");
            }
            g_what.clear();
        }
        g_what = "mine AdjustCounts"; util.AdjustCounts(&packet, oldEnd); g_what.clear();
    }
    void AddBytes(int len) override { blood::Packet_AddBytes(&packet, g_pattern, (u16)len); }
    void Finalize() override { if (packet.splitter) blood::Packet_Finalize(&packet); }
    int Count() const override { return (int)bufs.size(); }
    u16* Header(int i) const override { return (u16*)&bufs[i]->size; }
    int CurrentIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i] == packet.current) return i; return -1;
    }
    int FirstIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i] == packet.first) return i; return -1;
    }
    int LastIndex() const override {
        for (int i = 0; i < (int)bufs.size(); ++i) if (bufs[i] == packet.last) return i; return -1;
    }
    const char* Format() const override { return util.format; }
    int FormatLen() const override { return util.formatLen; }
    int Index() const override { return util.index; }
    int Depth() const override { return util.depth; }
    int SubTop() const override { return util.subTop; }
    u16* CountSlot(int i) const override { return util.countSlot[i]; }
    int* StartIndex(int i) const override { return (int*)&util.startIndex[i]; }
    u16 SplitterCommand() const override { return splitter.GetCommand(); }
    u32* SplitterFirst() const override { return splitter.first_; }
    u32* SplitterLast() const override { return splitter.last_; }
    bool HasSplitter() const override { return packet.splitter != NULL; }
    int Free() const override { return blood::Packet_GetFree(&packet); }
};

// ---------------------------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------------------------
static void RunScenario(const char* name, const char* fmt, int start, u16 cmd, bool fragmented,
                        const std::vector<Step>& steps) {
    g_what = name;
    OrigSide orig(cmd, fragmented);
    MineSide mine(cmd, fragmented);
    orig.SetFormat(fmt, start);
    mine.SetFormat(fmt, start);
    g_what = std::string(name) + " (orig steps)";
    Run(orig, steps);
    g_what = std::string(name) + " (mine steps)";
    Run(mine, steps);
    g_what = std::string(name) + " (compare)";
    Compare(orig, mine, name);
    g_what.clear();
}

static void TestPlain(int n) {
    std::vector<Step> s;
    u64 seed = 0x1234 + n;
    Step first(Step::kNewBuffer); s.push_back(first);   // plain buffer, size 2, no fragment header
    AddCompose(s, 1, seed);                             // "h" = command
    s.push_back(Step(Step::kBegin));
    for (int i = 0; i < n; ++i) {
        AddCompose(s, 2, seed);                         // "cc"
        s.push_back(Step(Step::kNext, 0));
    }
    s.push_back(Step(Step::kEnd));
    char name[64]; _snprintf_s(name, sizeof(name), _TRUNCATE, "plain hCcc; n=%d", n);
    RunScenario(name, "hCcc;", 0, 2, false, s);
}

static void TestFlat(const char* fmt, const char* name, u16 cmd, int elemFields, int n) {
    std::vector<Step> s;
    u64 seed = 0x5678 + n + elemFields;
    s.push_back(Step(Step::kNewBuffer));                 // fragment header
    AddCompose(s, 2, seed);                             // "hq": the 6-byte header is not composed
    s.push_back(Step(Step::kBegin));
    for (int i = 0; i < n; ++i) {
        if (i && (i % 100) == 0) s.push_back(Step(Step::kNewBuffer));
        AddCompose(s, elemFields, seed);
        s.push_back(Step(Step::kNext, 0));
    }
    s.push_back(Step(Step::kEnd));
    s.push_back(Step(Step::kFinalize));
    char label[96]; _snprintf_s(label, sizeof(label), _TRUNCATE, "%s n=%d", name, n);
    RunScenario(label, fmt, 2, cmd, true, s);
}

static void TestNested(int n) {
    static const char* fmt = "hiCihihqqqCihqqhQ;;CihihqqqCihqqhQ;;";
    std::vector<Step> s;
    u64 seed = 0xABCD + n;
    s.push_back(Step(Step::kNewBuffer));
    s.push_back(Step(Step::kBegin));                     // outer 'C' (no "hq" prefix in this format)
    for (int i = 0; i < n; ++i) {
        if (i && (i % 60) == 0) s.push_back(Step(Step::kNewBuffer));
        AddCompose(s, 7, seed);                         // "ihihqqq"
        s.push_back(Step(Step::kBegin));                // inner 'C'
        AddCompose(s, 6, seed);                         // "ihqqhQ"
        s.push_back(Step(Step::kNext, 1));
        s.push_back(Step(Step::kEnd));                  // inner
        s.push_back(Step(Step::kNext, 0));              // outer cursor back to its element start
    }
    s.push_back(Step(Step::kEnd));                      // outer
    s.push_back(Step(Step::kFinalize));
    char label[64]; _snprintf_s(label, sizeof(label), _TRUNCATE, "nested n=%d", n);
    RunScenario(label, fmt, 2, 2, true, s);
}

static void TestComposeAll() {
    // fieldCount -1 composes formatLen-index fields, then (original quirk) moves the cursor back 1.
    std::vector<Step> s;
    u64 seed = 0xF00D;
    s.push_back(Step(Step::kNewBuffer));
    AddCompose(s, -1, seed);
    RunScenario("compose fieldCount=-1", "hhqh", 0, 3, false, s);
}

static void TestAddBytes() {
    std::vector<Step> s;
    s.push_back(Step(Step::kNewBuffer));
    s.push_back(Step(Step::kAddBytes, 123));
    RunScenario("AddBytes", "h", 0, 3, false, s);
}

static void TestMultiBufferRaw() {
    // Fill three 4000-byte fragments by hand to exercise FIRST / MORE_DATA / END_DATA flags.
    std::vector<Step> s;
    s.push_back(Step(Step::kNewBuffer));
    s.push_back(Step(Step::kAddBytes, 3992));
    s.push_back(Step(Step::kNewBuffer));
    s.push_back(Step(Step::kAddBytes, 3992));
    s.push_back(Step(Step::kNewBuffer));
    s.push_back(Step(Step::kAddBytes, 3992));
    s.push_back(Step(Step::kFinalize));
    RunScenario("multi-buffer flags", "hiqq", 2, 7, true, s);
}

typedef int (__cdecl *OValidate)(void*, void*, const u16*, int, void*, u16**);

static void TestValidate(OValidate origValidate) {
    static u16 hdr[8];
    static const u16 sizes[] = { 6, 6, 6, 6 };
    static const int avail[] = { 0, 1, 5, 6 };
    blood::TrustedPacketBufferHandler handler;
    int dummy = 0;
    for (int i = 0; i < 4; ++i) {
        memset(hdr, 0xEE, sizeof(hdr));
        hdr[0] = sizes[i];
        u16* o1 = NULL;
        u16* o2 = NULL;
        ++g_total;
        int r1 = origValidate(&dummy, NULL, hdr, avail[i], NULL, &o1);
        int r2 = handler.Validate(NULL, hdr, avail[i], &o2);
        if (r1 != r2 || o1 != o2) {
            char b[128];
            _snprintf_s(b, sizeof(b), _TRUNCATE, "avail=%d: ret %d/%d, out %p/%p",
                        avail[i], r1, r2, (void*)o1, (void*)o2);
            Fail("Validate", b);
        }
    }
}

int main(int argc, char** argv) {
    const char* exe = argc > 1 ? argv[1]
        : "C:\\serverside_re\\ranking\\analysis\\RankingDaemon.oracle.dll";
    SetUnhandledExceptionFilter(OnCrash);
    g_orig = LoadLibraryExA(exe, NULL, 0);
    if (!g_orig) {
        printf("LoadLibraryEx(%s) failed, error %lu\n", exe, GetLastError());
        return 255;
    }
    // Clear the daemon pointer and the global log pointer: the original's LogWrite returns at once.
    *(void**)((char*)g_orig + 0xA0B68) = 0;
    *(void**)((char*)g_orig + 0xA0B88) = 0;

    for (int i = 0; i < 4000; ++i) g_pattern[i] = (u8)(i * 37 + 11);

    const int counts[] = { 0, 1, 2, 500 };
    for (int k = 0; k < 4; ++k) {
        TestPlain(counts[k]);
        TestFlat("hihqCihhchiqq;", "flat cmd10", 10, 8, counts[k]);
        TestFlat("hihqChqchhihiqq;", "flat cmd2", 2, 10, counts[k]);
        TestNested(counts[k]);
    }
    TestComposeAll();
    TestAddBytes();
    TestMultiBufferRaw();
    TestValidate((OValidate)((char*)g_orig + 0x349B0));

    printf("%s: %ld checks, %ld failures\n", g_fail ? "FAIL" : "PASS", g_total, g_fail);
    fflush(stdout);
    __try { FreeLibrary(g_orig); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_fail ? 1 : 0;
}
