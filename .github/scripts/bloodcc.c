// Windows C compiler wrapper for the Blood CI build. Blood passes
// -fno-gnu-inline-asm to every external package's C sources; Clang's own
// system headers (pulled in through the Windows SDK) use __asm__, so drop
// that flag and exec the real clang with the remaining arguments.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *real = getenv("BLOOD_REAL_CC");
    if (real == NULL || real[0] == '\0') {
        fprintf(stderr, "bloodcc: BLOOD_REAL_CC is not set\n");
        return 1;
    }
    char command[65536];
    int len = snprintf(command, sizeof(command), "\"%s\"", real);
    if (len < 0 || (size_t)len >= sizeof(command)) {
        fprintf(stderr, "bloodcc: argument list too long\n");
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-fno-gnu-inline-asm") == 0 ||
            strcmp(argv[i], "-fno-asm-blocks") == 0 ||
            strcmp(argv[i], "-fno-autolink") == 0) {
            continue;
        }
        int added = snprintf(
            command + len,
            sizeof(command) - (size_t)len,
            " \"%s\"",
            argv[i]
        );
        if (added < 0 || (size_t)len + (size_t)added >= sizeof(command)) {
            fprintf(stderr, "bloodcc: argument list too long\n");
            return 1;
        }
        len += added;
    }
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "bloodcc: CreateProcess failed (%lu)\n", GetLastError());
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD status = 1;
    GetExitCodeProcess(pi.hProcess, &status);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)status;
}