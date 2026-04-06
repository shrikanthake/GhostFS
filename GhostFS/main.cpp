
#include <iostream>
#include "include/file_utils.h"

int wmain(int argc, wchar_t* argv[]) {
    
    std::wstring error;

    //write a plane file
    std::wstring message = L"Hello From GhostFS";
    std::vector<BYTE> writeData(message.begin(), message.end());

    if (!ghostfs::WriteToFile(L"D:\\Computer\\FirstWin32Project\\Dev\\GhostFS\\GhostFS\\tests\\New Text Document.txt", writeData, error))
    {
        std::wcerr << L"WriteFile Failed with error: " << error << L"\n";
        return 1;
    }

    std::wcout << L"Write succeeded.\n";

    // Read it back and verify the content round-trips correctly
    std::vector<BYTE> readData;

    if (!ghostfs::ReadFromFile(L"D:\\Computer\\FirstWin32Project\\Dev\\GhostFS\\GhostFS\\tests\\New Text Document.txt", readData, error))
    {
        std::wcerr << L"ReadFile failed with error: " << error << L"\n";
        return 1;
    }

    std::wstring readBackData(readData.begin(), readData.end());
    std::wcout << L"Read Back: " << std::wstring(readBackData.begin(), readBackData.end()) << L"\n";

    // Deliberately trigger an error to verify our error handling works
    std::vector<BYTE> dummy;
    if (!ghostfs::ReadFromFile(L"does_not_exist.txt", dummy, error)) {
        std::wcout << L"Expected error caught: " << error << L"\n";
    }

    return 0;
}