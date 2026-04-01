#include "../../include/file_utils.h"

namespace ghostfs
{
	// Win32 functions don't throw exceptions. They return a BOOL (success/fail)
	// and store the actual error code in a thread-local variable. You retrieve it
	// with GetLastError(). But GetLastError() returns a DWORD (a number like 5
	// or 32). FormatMessage translates that number into a readable English string.
	//
	// FormatMessage is one of the ugliest Win32 APIs, but we only have to write
	// this wrapper once and then we always have readable errors.

    std::wstring GetWin32ErrorString(DWORD errorCode)
    {
        if (errorCode == ERROR_SUCCESS)
            return L"No error.";

        // FormatMessage can allocate the buffer for us if we pass
        // FORMAT_MESSAGE_ALLOCATE_BUFFER. We must free it with LocalFree.
        LPWSTR rawBuffer = nullptr;

        DWORD charCount = FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER |  // let Windows allocate the buffer
            FORMAT_MESSAGE_FROM_SYSTEM |  // look up the code in the system table
            FORMAT_MESSAGE_IGNORE_INSERTS,    // don't try to fill in %1, %2 params
            nullptr,                          // message source (null = system table)
            errorCode,                        // the error code to translate
            MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // use default language
            reinterpret_cast<LPWSTR>(&rawBuffer),      // receives the allocated buffer
            0,                                // minimum buffer size (0 = auto)
            nullptr                           // no arguments for %1, %2 inserts
        );

        if (charCount == 0 || rawBuffer == nullptr)
            return L"Unknown error (FormatMessage failed).";

        // Copy into a std::wstring so we own the memory, then free the raw buffer.
        // LocalFree is required here — this buffer was allocated by Windows, not by
        // new/malloc, so delete[] would be wrong.
        std::wstring result(rawBuffer);
        LocalFree(rawBuffer);

        // FormatMessage adds a trailing \r\n. Strip it for cleaner output.
        while (!result.empty() && (result.back() == L'\n' || result.back() == L'\r'))
            result.pop_back();

        return result;
    }

    // WriteToFile
    //
    // This is the Win32 equivalent of fopen + fwrite + fclose.
    // The key function is CreateFile. Despite the name, it is not just for creating
    // files — it is the general-purpose function for opening ANY file system object
    // including existing files, ADS streams, directories, and device handles.
    //
    // filePath can be:
    //   "C:\Work\salary.xlsx"              <- normal file
    //   "C:\Work\salary.xlsx:ghost_data"   <- ADS stream
    // The same code handles both. That is the elegant part of the ADS design.

    bool WriteToFile(const std::wstring& filePath, const std::vector<BYTE>& data, std::wstring& outError)
    {
        // CreateFile opens or creates a file.
        //   filePath        — what to open
        //   GENERIC_WRITE   — we want write access (could also add GENERIC_READ)
        //   0               — no sharing: other processes cannot open this while we have it
        //   nullptr         — default security attributes (inheritable by child processes)
        //   CREATE_ALWAYS   — create new, or overwrite if it already exists
        //   FILE_ATTRIBUTE_NORMAL — a plain file, no special attributes
        //   nullptr         — no template file

        // On success: returns a valid HANDLE (some non-special number)
        // On failure: returns INVALID_HANDLE_VALUE (which is (HANDLE)-1, i.e. 0xFFFFFFFF)

        // Important: NEVER check (handle == NULL). Always check INVALID_HANDLE_VALUE.
        // NULL is 0. INVALID_HANDLE_VALUE is -1. They are different. Checking for NULL
        // will silently miss errors.

        HANDLE fileHandle = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (fileHandle == INVALID_HANDLE_VALUE)
        {
            // GetLastError() returns the error code for the LAST Win32 API call
            // on this thread. Call it immediately after the failed function —
            // any other Win32 call in between will overwrite the error code.
            DWORD err = GetLastError();
            outError = L"CreateFile failed: " + GetWin32ErrorString(err);
            return false;
        }

        // If data is empty, we still succeeded (we created an empty file/stream).
        if (!data.empty())
        {
            DWORD bytesWritten = 0;

            // WriteFile writes raw bytes from a buffer into the file.
            // It returns FALSE on failure, not -1 or nullptr.
            // bytesWritten may be less than data.size() in theory (e.g. disk full mid-write),
            // so we check both the return value AND that all bytes were written.
        }
    }
}
