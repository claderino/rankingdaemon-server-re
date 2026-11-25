#include <windows.h>
#include <cstdio>
int main(int argc, char** argv) {
    const char* f = argv[1];
    struct { const char* n; DWORD flags; } t[] = {
        {"AS_DATAFILE          ", LOAD_LIBRARY_AS_DATAFILE},
        {"AS_IMAGE_DATA        ", LOAD_LIBRARY_AS_IMAGE_RESOURCE},
        {"DONT_RESOLVE         ", DONT_RESOLVE_DLL_REFERENCES},
        {"full                 ", 0},
    };
    for (auto& x : t) {
        SetLastError(0);
        HMODULE h = LoadLibraryExA(f, NULL, x.flags);
        printf("%s -> %p err=%lu\n", x.n, (void*)h, GetLastError());
        if (h) FreeLibrary(h);
    }
    return 0;
}
