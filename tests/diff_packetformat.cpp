// Differential test of the reconstructed packet field engine against the ORIGINAL code.
//
//   diff_packetformat.exe <path to RankingDaemon.unpacked.exe> [trials]
//
// The original image is loaded with LoadLibraryEx (entry point not run; imports resolved), its
// logger pointer is cleared so its trace calls return immediately, and the original
// Compose (rva 0x35CC0) / Decompose (rva 0x36050) are called by RVA with the same random
// format strings and arguments as the reconstruction (blood::ComposeFormat / DecomposeFormat).
// Lengths, bytes, return values and output buffers must be identical.
//
// The original aborts the process on a compose overflow (fatal assert), so compose overflow is
// only tested on the reconstruction; decompose errors are traced (not fatal) and are tested on both.
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../RankingDaemon/src/BloodLib/PacketFormat.h"

typedef unsigned short(__cdecl* ComposeFn)(void*, int, const char*, int, void*);
typedef unsigned short(__cdecl* DecomposeFn)(const void*, int, const char*, void*);

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t Next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    unsigned Pick(unsigned n) { return (unsigned)(Next() % n); }
};

static const int kBuf = 4096;
static unsigned char g_buf1[kBuf], g_buf2[kBuf];
static long g_fail = 0, g_total = 0;

static HMODULE g_base;
static unsigned long g_trial = 0;
static std::string g_what;      // what is running right now (for crash reports)

static LONG WINAPI OnCrash(EXCEPTION_POINTERS* ep) {
    MEMORY_BASIC_INFORMATION mbi;
    memset(&mbi, 0, sizeof(mbi));
    VirtualQuery(ep->ExceptionRecord->ExceptionAddress, &mbi, sizeof(mbi));
    HMODULE mod = (HMODULE)mbi.AllocationBase;
    wchar_t modname[MAX_PATH] = L"?";
    if (mod) GetModuleFileNameW(mod, modname, MAX_PATH);
    printf("\nCRASH code %08lX at %p", ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
    if (mod) printf(" in %ls +%#llx", modname, (unsigned long long)((uintptr_t)ep->ExceptionRecord->ExceptionAddress - (uintptr_t)mod));
    printf(" (param %p), trial %lu, %s\n", (void*)ep->ExceptionRecord->ExceptionInformation[1], g_trial, g_what.c_str());
    CONTEXT* c = ep->ContextRecord;
    printf("   rip=%llx rsp=%llx rcx=%llx rdx=%llx r8=%llx r9=%llx rax=%llx rbx=%llx rsi=%llx rdi=%llx rbp=%llx r12=%llx r13=%llx r14=%llx r15=%llx\n",
           (unsigned long long)c->Rip, (unsigned long long)c->Rsp, (unsigned long long)c->Rcx, (unsigned long long)c->Rdx,
           (unsigned long long)c->R8, (unsigned long long)c->R9, (unsigned long long)c->Rax, (unsigned long long)c->Rbx,
           (unsigned long long)c->Rsi, (unsigned long long)c->Rdi, (unsigned long long)c->Rbp, (unsigned long long)c->R12,
           (unsigned long long)c->R13, (unsigned long long)c->R14, (unsigned long long)c->R15);
    printf("   stack:");
    for (int i = 0; i < 10; ++i) printf(" %llx", (unsigned long long)((uint64_t*)c->Rsp)[i]);
    printf("\n");
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}

static std::string Slot(const uint64_t* a, int i) { char b[32]; sprintf_s(b, "%016llx", (unsigned long long)a[i]); return b; }

static void Fail(const char* what, const std::string& fmt, const std::vector<uint64_t>& a, const std::string& detail) {
    if (++g_fail > 25) return;
    printf("FAIL %s  fmt=\"%s\" args=[", what, fmt.c_str());
    for (size_t i = 0; i < a.size(); ++i) printf("%s%s", i ? "," : "", Slot(a.data(), (int)i).c_str());
    printf("]  %s\n", detail.c_str());
}

// Keep generated data alive for the duration of a trial.
struct Keep {
    std::vector<std::vector<unsigned char>> bytes;
    std::vector<std::vector<wchar_t>> wide;
    unsigned char* Bytes(size_t n, Rng& rng) {
        bytes.push_back(std::vector<unsigned char>(n));
        for (auto& x : bytes.back()) x = (unsigned char)rng.Next();
        return bytes.back().data();
    }
    wchar_t* Wide(size_t n, Rng& rng) {
        wide.push_back(std::vector<wchar_t>(n + 1));
        for (size_t i = 0; i < n; ++i) {
            unsigned k = rng.Pick(4);
            wide.back()[i] = (wchar_t)(k == 0 ? 0xAC00 + rng.Pick(0x200) : (k == 1 ? 1 + rng.Pick(0x7E) : 0x20 + rng.Pick(0x5E)));
        }
        wide.back()[n] = 0;
        return wide.back().data();
    }
};

static std::string MakeFormat(Rng& rng, int maxLen, bool allowP) {
    static const char alpha[] = "chqibsdKQECdUfhcqdibschsEEUCuu";
    int n = 1 + (int)rng.Pick((unsigned)maxLen);
    std::string f;
    for (int i = 0; i < n; ++i) {
        char c = allowP && rng.Pick(12) == 0 ? 'P' : alpha[rng.Pick((unsigned)strlen(alpha))];
        f.push_back(c);
    }
    return f;
}

// Build the compose argument slots for `fmt`; returns false if the format would overflow kBuf.
static bool MakeComposeArgs(const std::string& fmt, Rng& rng, Keep& keep, std::vector<uint64_t>& a, int& needed) {
    needed = 0;
    for (char c : fmt) {
        switch (c) {
            case 'c': case 'Q': case 'h': case 'E': case 'U': case 'C': case 'i': case 'd': {
                unsigned k = rng.Pick(5);
                uint64_t v = k == 0 ? 0 : k == 1 ? rng.Pick(0x100) : k == 2 ? (uint64_t)rng.Next() : k == 3 ? (uint64_t)-1 : (uint64_t)(int64_t)(int)rng.Pick(0x7FFFFFFF);
                if (rng.Pick(2)) v &= 0xFFFFFFFFull;        // typical: 32-bit value in the slot
                a.push_back(v);
                needed += (c == 'c' || c == 'Q') ? 1 : (c == 'i' || c == 'd') ? 4 : 2;
                break;
            }
            case 'f': {
                double d = rng.Pick(4) == 0 ? 0.0 : (double)(int64_t)rng.Next() / 1.0e9;
                uint64_t bits; memcpy(&bits, &d, 8);
                a.push_back(bits);
                needed += 4;
                break;
            }
            case 'q': a.push_back(rng.Next()); needed += 8; break;
            case 'o': a.push_back((uint64_t)(uintptr_t)keep.Bytes(16, rng)); needed += 16; break;
            case 's': {
                size_t n = rng.Pick(31);
                a.push_back((uint64_t)(uintptr_t)keep.Wide(n, rng));
                needed += 2 + (int)n * 2;
                break;
            }
            case 'b': case 'K': {
                int n = (int)rng.Pick(41);
                a.push_back((uint64_t)(uintptr_t)keep.Bytes((size_t)n + 1, rng));
                a.push_back((uint64_t)(unsigned)n);
                needed += 2 + n;
                break;
            }
            case 'P': {
                int n = (int)rng.Pick(21);
                a.push_back(1 + rng.Pick(255));
                a.push_back(rng.Pick(0x10000));
                a.push_back((uint64_t)(uintptr_t)keep.Bytes((size_t)n + 1, rng));
                a.push_back((uint64_t)(unsigned)n);
                needed += 5 + n;
                break;
            }
            default: return false;
        }
        if (needed > 3500) return false;
    }
    return a.size() <= 16;
}

static void TestCompose(ComposeFn origCompose, ComposeFn mineCompose, Rng& rng) {
    Keep keep;
    std::string fmt = MakeFormat(rng, 8, true);
    std::vector<uint64_t> a;
    int needed = 0;
    if (!MakeComposeArgs(fmt, rng, keep, a, needed)) return;
    if (needed < 1) return;
    ++g_total;
    unsigned char fill = (unsigned char)rng.Next();
    int len = rng.Pick(2) ? (int)fmt.size() : 0;          // explicit length or NUL-terminated
    memset(g_buf1, fill, kBuf);
    memset(g_buf2, fill, kBuf);
    char what[512];
    sprintf_s(what, "compose fmt=\"%s\" len=%d nslots=%zu a0=%016llx a1=%016llx", fmt.c_str(), len, a.size(),
              a.empty() ? 0ull : (unsigned long long)a[0], a.size() > 1 ? (unsigned long long)a[1] : 0ull);
    g_what = what;
    unsigned short r1 = origCompose(g_buf1, 4000, fmt.c_str(), len, (void*)a.data());
    g_what = std::string("MINE ") + what;
    unsigned short r2 = mineCompose(g_buf2, 4000, fmt.c_str(), len, (void*)a.data());
    g_what = "";
    char d[256];
    if (r1 != r2) { sprintf_s(d, "length: original %u, reconstructed %u", r1, r2); Fail("compose length", fmt, a, d); return; }
    if (r1 != (unsigned short)needed) { sprintf_s(d, "original wrote %u, expected %u", r1, (unsigned short)needed); Fail("compose expected length", fmt, a, d); }
    if (memcmp(g_buf1, g_buf2, r1) != 0) {
        int i = 0; while (i < r1 && g_buf1[i] == g_buf2[i]) ++i;
        sprintf_s(d, "bytes differ at %d: %02X vs %02X", i, g_buf1[i], g_buf2[i]);
        Fail("compose bytes", fmt, a, d);
    }
    // untouched tail must still hold the fill byte on both sides
    for (int i = r1; i < kBuf; ++i) if (g_buf1[i] != fill || g_buf2[i] != fill) { Fail("compose wrote past end", fmt, a, ""); break; }
    // exact-size buffer: must succeed identically; one byte short: reconstruction must fail cleanly
    if (rng.Pick(3) == 0) {
        memset(g_buf1, fill, kBuf); memset(g_buf2, fill, kBuf);
        g_what = std::string("EXACT-ORIG ") + what;
        unsigned short e1 = origCompose(g_buf1, needed, fmt.c_str(), (int)fmt.size(), (void*)a.data());
        g_what = std::string("EXACT-MINE ") + what;
        unsigned short e2 = mineCompose(g_buf2, needed, fmt.c_str(), (int)fmt.size(), (void*)a.data());
        g_what = "";
        if (e1 != e2 || memcmp(g_buf1, g_buf2, e1) != 0) { sprintf_s(d, "exact size: %u vs %u", e1, e2); Fail("compose exact", fmt, a, d); }
    }
    if (rng.Pick(3) == 0) {
        memset(g_buf2, fill, kBuf);
        g_what = std::string("SHORT-MINE ") + what;
        unsigned short s2 = mineCompose(g_buf2, needed - 1, fmt.c_str(), (int)fmt.size(), (void*)a.data());
        g_what = "";
        if (s2 != 0) { sprintf_s(d, "short buffer returned %u", s2); Fail("compose overflow not detected", fmt, a, d); }
    }
}

// One decompose trial: `src`/`size` is decomposed with both implementations into identically
// initialised outputs. `mode` picks caps for s / K / P.
static void DecomposeOnce(DecomposeFn origDecompose, DecomposeFn mineDecompose, const std::string& fmt, const unsigned char* src, int size,
                          Rng& rng, const char* label) {
    struct Out { unsigned char fixed[16]; wchar_t s[128]; unsigned char b[128]; unsigned char type; uint16_t id; short len; };
    static Out o1, o2;                                     // 16-byte aligned statics
    unsigned char pat = (unsigned char)rng.Next();
    memset(&o1, pat, sizeof(o1)); memset(&o2, pat, sizeof(o2));
    short cap1 = (short)(int16_t)(uint16_t)rng.Pick(0x10000), cap2 = cap1;
    short capP1 = (short)(int16_t)(uint16_t)rng.Pick(0x10000), capP2 = capP1;
    unsigned short sCap = (unsigned short)rng.Pick(0x10000);
    std::vector<uint64_t> a1, a2;
    for (char c : fmt) {
        uint64_t base1 = (uint64_t)(uintptr_t)&o1, base2 = (uint64_t)(uintptr_t)&o2;
        switch (c) {
            case 's':
                a1.push_back(base1 + offsetof(Out, s)); a1.push_back(sCap);
                a2.push_back(base2 + offsetof(Out, s)); a2.push_back(sCap);
                break;
            case 'b': case 'K':
                a1.push_back(base1 + offsetof(Out, b)); a1.push_back((uint64_t)(uintptr_t)&cap1);
                a2.push_back(base2 + offsetof(Out, b)); a2.push_back((uint64_t)(uintptr_t)&cap2);
                break;
            case 'P':
                a1.push_back(base1 + offsetof(Out, type)); a1.push_back(base1 + offsetof(Out, id));
                a1.push_back(base1 + offsetof(Out, b)); a1.push_back((uint64_t)(uintptr_t)&capP1);
                a2.push_back(base2 + offsetof(Out, type)); a2.push_back(base2 + offsetof(Out, id));
                a2.push_back(base2 + offsetof(Out, b)); a2.push_back((uint64_t)(uintptr_t)&capP2);
                break;
            case ';': break;
            default:
                a1.push_back(base1 + offsetof(Out, fixed)); a2.push_back(base2 + offsetof(Out, fixed));
        }
        if (a1.size() > 16) return;
    }
    ++g_total;
    unsigned short r1 = origDecompose(src, size, fmt.c_str(), (void*)a1.data());
    unsigned short r2 = mineDecompose(src, size, fmt.c_str(), (void*)a2.data());
    char d[256];
    if (r1 != r2) { sprintf_s(d, "return: original %u, reconstructed %u (size %d)", r1, r2, size); Fail(label, fmt, a1, d); return; }
    if (memcmp(&o1, &o2, sizeof(o1)) != 0 || cap1 != cap2 || capP1 != capP2) {
        const unsigned char* p1 = (const unsigned char*)&o1, * p2 = (const unsigned char*)&o2;
        int i = 0; while (i < (int)sizeof(o1) && p1[i] == p2[i]) ++i;
        sprintf_s(d, "outputs differ at offset %d: %02X vs %02X (cap %d/%d, %d/%d)", i, p1[i], p2[i], cap1, cap2, capP1, capP2);
        Fail(label, fmt, a1, d);
    }
}

static void TestDecompose(DecomposeFn origDecompose, DecomposeFn mineDecompose, ComposeFn origCompose, Rng& rng) {
    Keep keep;
    std::string fmt = MakeFormat(rng, 8, true);
    // 'P' is excluded from decompression: the original's property path loads its source pointer
    // from the packet data (sub_36050+0x25E: mov rdx,[rdx]) and crashes on any input; no format of
    // this daemon uses 'P', so it is only verified for composing.
    if (fmt.find('P') != std::string::npos) return;
    std::vector<uint64_t> a;
    int needed = 0;
    if (!MakeComposeArgs(fmt, rng, keep, a, needed)) return;
    static unsigned char src[kBuf];
    memset(src, 0, kBuf);
    unsigned short n = origCompose(src, 4000, fmt.c_str(), (int)fmt.size(), (void*)a.data());
    if (n == 0) return;
    // 1) the full packet, with caps large enough to succeed
    {
        struct Out { unsigned char fixed[16]; wchar_t s[128]; unsigned char b[128]; unsigned char type; uint16_t id; short len; };
        static Out o1, o2;
        memset(&o1, 0, sizeof(o1)); memset(&o2, 0, sizeof(o2));
        static unsigned char bb1[16][128], bb2[16][128];    // one buffer + capacity per b/K field
        static short caps1[16], caps2[16];
        memset(bb1, 0, sizeof(bb1)); memset(bb2, 0, sizeof(bb2));
        for (int i = 0; i < 16; ++i) caps1[i] = caps2[i] = 0x7FFF;
        int ncap = 0;
        std::vector<uint64_t> a1, a2;
        for (char c : fmt) {
            uint64_t b1 = (uint64_t)(uintptr_t)&o1, b2 = (uint64_t)(uintptr_t)&o2;
            switch (c) {
                case 's': a1.push_back(b1 + offsetof(Out, s)); a1.push_back(127); a2.push_back(b2 + offsetof(Out, s)); a2.push_back(127); break;
                case 'b': case 'K': a1.push_back((uint64_t)(uintptr_t)bb1[ncap]); a1.push_back((uint64_t)(uintptr_t)&caps1[ncap]);
                          a2.push_back((uint64_t)(uintptr_t)bb2[ncap]); a2.push_back((uint64_t)(uintptr_t)&caps2[ncap]); ++ncap; break;
                case ';': break;
                default: a1.push_back(b1 + offsetof(Out, fixed)); a2.push_back(b2 + offsetof(Out, fixed));
            }
        }
        ++g_total;
        unsigned short r1 = origDecompose(src, 4000, fmt.c_str(), (void*)a1.data());
        unsigned short r2 = mineDecompose(src, 4000, fmt.c_str(), (void*)a2.data());
        char d[256];
        if (r1 != n || r2 != n) { sprintf_s(d, "roundtrip returned %u / %u, composed %u", r1, r2, n); Fail("decompose roundtrip length", fmt, a1, d); }
        if (memcmp(&o1, &o2, sizeof(o1)) != 0 || memcmp(bb1, bb2, sizeof(bb1)) != 0 || memcmp(caps1, caps2, sizeof(caps1)) != 0) {
            Fail("decompose roundtrip outputs", fmt, a1, "outputs differ");
        }
    }
    // 2) every truncation and a few random sizes: both must agree on the error path
    for (int size = 0; size <= n + 2; ++size) {
        // keep the caps generous so that only source-size errors are exercised here
        Rng r2(rng.Next());
        DecomposeOnce(origDecompose, mineDecompose, fmt, src, size, r2, "decompose truncated");
    }
    // 3) random caps and random garbage sources
    for (int t = 0; t < 4; ++t) {
        static unsigned char junk[kBuf];
        int size = (int)rng.Pick(60);
        for (int i = 0; i < size; ++i) junk[i] = (unsigned char)rng.Next();
        DecomposeOnce(origDecompose, mineDecompose, fmt, junk, size, rng, "decompose garbage");
    }
    // 4) valid packet but hostile caps
    for (int t = 0; t < 3; ++t) DecomposeOnce(origDecompose, mineDecompose, fmt, src, n, rng, "decompose caps");
}

static void UnloadQuietlyImpl(HMODULE base) {
    __try {
        FreeLibrary(base);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        printf("(exception %08lX while unloading the original image - ignored)\n", GetExceptionCode());
    }
}

static void UnloadQuietly(HMODULE base) {
    UnloadQuietlyImpl(base);
    fflush(stdout);
}

int main(int argc, char** argv) {
    const char* exe = argc > 1 ? argv[1] : "C:\\serverside_re\\ranking\\analysis\\RankingDaemon.oracle.dll";
    int trials = argc > 2 ? atoi(argv[2]) : 4000;

    SetUnhandledExceptionFilter(OnCrash);
    HMODULE base = LoadLibraryExA(exe, NULL, 0);
    if (!base) { printf("LoadLibraryEx(%s) failed, error %lu\n", exe, GetLastError()); return 255; }
    g_base = base;
    *(void**)((char*)base + 0xA0B88) = 0;                 // g_log = NULL: original trace calls become no-ops
    ComposeFn origCompose = (ComposeFn)((char*)base + 0x35CC0);
    DecomposeFn origDecompose = (DecomposeFn)((char*)base + 0x36050);
    ComposeFn mineCompose = (ComposeFn)&blood::ComposeFormatV;   // MSVC x64: va_list is char*
    DecomposeFn mineDecompose = (DecomposeFn)&blood::DecomposeFormatV;
    printf("original image at %p; %d trials each; memmove slot=%016llx\n", (void*)base, trials,
           (unsigned long long)*(uint64_t*)((char*)base + 0x5F500));
    fflush(stdout);

    Rng rng(0xC0FFEE1234ull);
    for (int t = 0; t < trials; ++t) { g_trial = (unsigned long)t; TestCompose(origCompose, mineCompose, rng); }
    long composeTotal = g_total;
    for (int t = 0; t < trials; ++t) { g_trial = (unsigned long)(trials + t); TestDecompose(origDecompose, mineDecompose, origCompose, rng); }

    printf("%s: compose %ld checks, decompose %ld checks, %ld failures\n", g_fail ? "FAIL" : "PASS", composeTotal, g_total - composeTotal, g_fail);
    fflush(stdout);
    // The loaded image is a program, not a DLL: its CRT never ran its startup, so the process-detach
    // notification would run uninitialised CRT teardown. Unload it here, ignoring anything it raises.
    UnloadQuietly(base);
    return g_fail ? 1 : 0;
}
