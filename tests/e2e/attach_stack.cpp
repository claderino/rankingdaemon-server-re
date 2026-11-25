// Diagnostic: print live thread contexts and module-relative stacks for a test daemon PID.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>

#pragma comment(lib, "dbghelp.lib")

struct RemoteModule { DWORD64 base, end; char name[MAX_PATH]; };
static RemoteModule modules[256];
static int moduleCount = 0;

static void LoadModules(DWORD pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 m;
    memset(&m, 0, sizeof(m));
    m.dwSize = sizeof(m);
    if (Module32First(snap, &m)) {
        do {
            if (moduleCount < 256) {
                modules[moduleCount].base = (DWORD64)m.modBaseAddr;
                modules[moduleCount].end = modules[moduleCount].base + m.modBaseSize;
                snprintf(modules[moduleCount].name, sizeof(modules[moduleCount].name), "%s", m.szModule);
                ++moduleCount;
            }
        } while (Module32Next(snap, &m));
    }
    CloseHandle(snap);
}

static const char* ModuleFor(DWORD64 address, DWORD64& rva) {
    for (int i = 0; i < moduleCount; ++i) {
        if (address >= modules[i].base && address < modules[i].end) {
            rva = address - modules[i].base;
            return modules[i].name;
        }
    }
    rva = address;
    return "?";
}

int main(int argc, char** argv) {
    if (argc != 2) { printf("usage: attach_stack.exe <pid>\n"); return 2; }
    const DWORD pid = (DWORD)strtoul(argv[1], NULL, 10);
    HANDLE process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!process) { printf("OpenProcess failed %lu\n", GetLastError()); return 1; }
    LoadModules(pid);
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    if (!SymInitialize(process, NULL, TRUE)) printf("SymInitialize failed %lu\n", GetLastError());

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, pid);
    if (snap == INVALID_HANDLE_VALUE) { printf("thread snapshot failed %lu\n", GetLastError()); return 1; }
    THREADENTRY32 t;
    memset(&t, 0, sizeof(t));
    t.dwSize = sizeof(t);
    if (Thread32First(snap, &t)) {
        do {
            if (t.th32OwnerProcessID != pid) continue;
            HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                                       FALSE, t.th32ThreadID);
            if (!thread) continue;
            if (SuspendThread(thread) == (DWORD)-1) { CloseHandle(thread); continue; }
            CONTEXT context;
            memset(&context, 0, sizeof(context));
            context.ContextFlags = CONTEXT_FULL;
            BOOL got = GetThreadContext(thread, &context);
            printf("\nTID %lu suspend=%ld context=%ld RIP=%016llX RSP=%016llX RBP=%016llX\n",
                   t.th32ThreadID, (LONG)0, got, (unsigned long long)context.Rip,
                   (unsigned long long)context.Rsp, (unsigned long long)context.Rbp);
            if (got) {
                STACKFRAME64 frame;
                memset(&frame, 0, sizeof(frame));
                frame.AddrPC.Offset = context.Rip;
                frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrStack.Offset = context.Rsp;
                frame.AddrStack.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = context.Rbp;
                frame.AddrFrame.Mode = AddrModeFlat;
                for (int i = 0; i < 32; ++i) {
                    DWORD64 rva = 0;
                    const char* module = ModuleFor(frame.AddrPC.Offset, rva);
                    printf("  %02d %s+0x%llX\n", i, module, (unsigned long long)rva);
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context,
                                     NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL)) break;
                    if (!frame.AddrPC.Offset) break;
                }
            }
            ResumeThread(thread);
            CloseHandle(thread);
        } while (Thread32Next(snap, &t));
    }
    CloseHandle(snap);
    SymCleanup(process);
    CloseHandle(process);
    return 0;
}
