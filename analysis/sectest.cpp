#include <windows.h>
#include <winternl.h>
#include <cstdio>
#include <initializer_list>
typedef NTSTATUS (NTAPI *pNtCreateSection)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PLARGE_INTEGER, ULONG, ULONG, HANDLE);
typedef NTSTATUS (NTAPI *pNtOpenFile)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, ULONG, ULONG);
int main(int argc, char** argv) {
    auto NtCreateSection = (pNtCreateSection)GetProcAddress(GetModuleHandleA("ntdll"), "NtCreateSection");
    auto NtOpenFile = (pNtOpenFile)GetProcAddress(GetModuleHandleA("ntdll"), "NtOpenFile");
    for (int i = 1; i < argc; i++) {
        wchar_t w[512]; MultiByteToWideChar(CP_ACP, 0, argv[i], -1, w, 512);
        UNICODE_STRING us; wchar_t nt[600]; swprintf_s(nt, L"\\??\\%ls", w); RtlInitUnicodeString(&us, nt);
        OBJECT_ATTRIBUTES oa; InitializeObjectAttributes(&oa, &us, OBJ_CASE_INSENSITIVE, NULL, NULL);
        HANDLE f; IO_STATUS_BLOCK ios;
        
        NTSTATUS st = NtOpenFile(&f, FILE_READ_DATA | SYNCHRONIZE, &oa, &ios, FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
        if (st < 0) { printf("%ls: NtOpenFile %08lx\n", w, (unsigned long)st); continue; }
        HANDLE s; LARGE_INTEGER ms; ms.QuadPart = 0;
        for (ULONG ul : {(ULONG)SEC_IMAGE, (ULONG)SEC_IMAGE_NO_EXECUTE, (ULONG)SEC_COMMIT}) {
            st = NtCreateSection(&s, SECTION_MAP_READ | SECTION_QUERY, NULL, &ms, PAGE_READONLY, ul, f);
            printf("%ls  %-22s -> %08lx\n", w, ul == SEC_IMAGE ? "SEC_IMAGE" : (ul == SEC_IMAGE_NO_EXECUTE ? "SEC_IMAGE_NO_EXECUTE" : "SEC_COMMIT"), (unsigned long)st);
            if (st >= 0) NtClose(s);
        }
        NtClose(f);
    }
    return 0;
}


