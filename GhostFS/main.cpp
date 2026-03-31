#include <windows.h>
#include <iostream>

int wmain(int argc, wchar_t* argv[]) {
    // Quick ADS write test — paste inside wmain().
    HANDLE h = CreateFileW(
        L"test.txt:ghost_test",   // ADS syntax
        GENERIC_WRITE, 0, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (h == INVALID_HANDLE_VALUE) {
        std::wcout << L"FAIL: " << GetLastError() << L"\n";
    }
    else {
        DWORD written;
        const char* data = "Hello from ADS!";
        WriteFile(h, data, strlen(data), &written, NULL);
        CloseHandle(h);
        std::wcout << L"SUCCESS: ADS stream written\n";
        // Verify: open cmd, type: more < test.txt:ghost_test
    }

    return 0;
}