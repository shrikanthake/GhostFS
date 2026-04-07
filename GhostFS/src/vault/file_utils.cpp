#include "../../include/file_utils.h"

namespace ghostfs
{
    // Every Win32 function that fails stores an error code in a thread-local
    // variable. You retrieve it by calling GetLastError(). But GetLastError()
    // gives you a number like 5 or 32, which means nothing without a lookup table.
    // FormatMessage does that lookup and gives back an English string.
    //
    // FormatMessage is notoriously ugly. Here is what each flag means:
    //
    //   FORMAT_MESSAGE_ALLOCATE_BUFFER — instead of us providing a buffer,
    //     we ask Windows to allocate one and hand us a pointer to it.
    //     We are responsible for freeing it with LocalFree (not delete, not free).
    //
    //   FORMAT_MESSAGE_FROM_SYSTEM — look up the error code in Windows' own
    //     system message table, not in some custom message file.
    //
    //   FORMAT_MESSAGE_IGNORE_INSERTS — some system messages have placeholders
    //     like %1 and %2 for dynamic values. We are not providing those values,
    //     so tell FormatMessage to leave the placeholders as-is rather than crash.

    std::wstring GetWin32ErrorString(DWORD errorCode)
    {
        if (errorCode == ERROR_SUCCESS)
            return L"No error.";

        // FormatMessage wants an LPWSTR (wchar_t*) as the output buffer parameter.
        // But when FORMAT_MESSAGE_ALLOCATE_BUFFER is set, it actually expects a
        // pointer-to-pointer (LPWSTR*) so it can write the address of the buffer it
        // allocates. The function signature is wrong — it declares LPWSTR but expects
        // LPWSTR*. This is a known Windows API design mistake from the 1990s.
        // reinterpret_cast is the only way to satisfy the compiler here. We are not
        // converting values — we are telling the compiler to treat our LPWSTR* as
        // an LPWSTR so the call compiles, knowing Windows will use it as LPWSTR*.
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
    // // This is the foundation of GhostFS. Every piece of data we store — whether
    // it is the encrypted file content, the rule JSON, or the open-count metadata
    // — gets written by this function. The same function works for both:
    //   normal files:  L"C:\\Work\\salary.xlsx"
    //   ADS streams:   L"C:\\Work\\salary.xlsx:ghost_data"
    //
    // NTFS handles the stream name transparently. CreateFile does not care whether
    // there is a colon in the path — it just opens whatever NTFS points it to.
    bool WriteToFile(const std::wstring& filePath, const std::vector<BYTE>& data, std::wstring& outError)
    {
        // CreateFile is the Swiss Army knife of Win32 file I/O.
       // The name is misleading — it opens existing files too. Think of it as
       // "open-or-create-file-with-these-access-rights."
       //
       // GENERIC_WRITE — we want write permission. If the file is read-only,
       //   this will fail with ERROR_ACCESS_DENIED (error 5). Combining with
       //   GENERIC_READ would give read+write access but we do not need that here.
       //
       // 0 for sharing — no other process can open this file while we have it.
       //   FILE_SHARE_READ would allow concurrent readers. We pass 0 because we
       //   are about to overwrite the file, and a concurrent reader would see
       //   partial data mid-write.
       // CREATE_ALWAYS — if the file exists, overwrite it. If it does not exist,
        //   create it. Other options like OPEN_EXISTING or OPEN_ALWAYS give
        //   different behaviour — we will use OPEN_EXISTING in ReadFromFile below.
        //
        // FILE_ATTRIBUTE_NORMAL — just a plain file. Alternatives include
        //   FILE_ATTRIBUTE_HIDDEN or FILE_FLAG_DELETE_ON_CLOSE (self-deleting
        //   temp files). We use NORMAL for now.
        //
        // The last parameter is a template file handle for copying attributes.
        // We do not need that, so nullptr.

        HANDLE fileHandle = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        // INVALID_HANDLE_VALUE is (HANDLE)(-1), which is 0xFFFFFFFF on 32-bit.
        // This is NOT the same as NULL (0). Checking for NULL would miss this error
        // silently — the code would continue and crash later with a confusing error.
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

            // WriteFile writes raw bytes synchronously (because we pass nullptr
            // for the OVERLAPPED parameter). "Synchronous" means this call blocks
            // until Windows has handed the data to the I/O subsystem. The data
            // may still be in the OS write-back cache, not yet on physical disk.
            // If you need guaranteed disk persistence (e.g. after a power cut),
            // you would call FlushFileBuffers after WriteFile. For GhostFS we
            // accept the OS cache behaviour — it is correct in normal operation.
            //
            // The size parameter is DWORD (32-bit), but data.size() returns
            // size_t (64-bit on x64). static_cast converts the 64-bit size_t
            // to 32-bit DWORD. This is safe as long as the data is under 4GB.
            // If we ever handle files larger than 4GB, we would need to loop
            // WriteFile in chunks. For GhostFS encrypted blobs, 4GB is fine.
            BOOL writeOk = WriteFile(fileHandle, data.data(), static_cast<DWORD>(data.size()), &bytesWritten, nullptr);

            // We check two things: did WriteFile report success, AND did it write
            // the expected number of bytes. WriteFile can return TRUE but write
            // fewer bytes than requested (e.g. if the disk is nearly full).
            // Checking only the return value would silently produce a corrupt file.
            if (!writeOk || bytesWritten != static_cast<DWORD>(data.size()))
            {
                DWORD err = GetLastError();
                outError = L"WriteFile failed on '" + filePath + L"': " + GetWin32ErrorString(err);

                // We must close the handle before returning. Returning early without
                // closing would leak a kernel resource. In a GUI app or long-running
                // service, handle leaks accumulate until the process runs out of handles
                // and starts failing on unrelated operations — very hard to debug.
                CloseHandle(fileHandle);
                return false;
            }
        }
        CloseHandle(fileHandle);
        return true;
    }

    // ReadFromFile
    //
    // Win32 has no fread equivalent that "reads the whole file." ReadFile reads
    // exactly N bytes starting from the current file position. So we must first
    // ask Windows how big the file is, then ask it to read that many bytes.

    bool ReadFromFile(const std::wstring& filePath, std::vector<BYTE>& outData, std::wstring& outError)
    {
        // OPEN_EXISTING means "fail if the file does not already exist."
        // Unlike CREATE_ALWAYS used in WriteToFile, we do not want to accidentally
        // create a zero-byte file when trying to read a path that does not exist.
        //
        // FILE_SHARE_READ allows other processes to open this file for reading
        // at the same time as us. We allow this because a read-only open from
        // two processes simultaneously is safe — neither can corrupt the other's read.
        HANDLE fileHandle = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (fileHandle == INVALID_HANDLE_VALUE)
        {
            DWORD err = GetLastError();
            outError = L"CreateFile failed on " + filePath + L": " + GetWin32ErrorString(err);
            return false;
        }

        // GetFileSizeEx returns the file size as a LARGE_INTEGER — a union that
        // holds a 64-bit value in a way that works on both 32-bit and 64-bit Windows.
        //
        // The union has three members:
        //   LowPart  (DWORD) — the lower 32 bits
        //   HighPart (LONG)  — the upper 32 bits
        //   QuadPart (LONGLONG) — the full 64-bit value in one shot
        //
        // Always use QuadPart. LowPart and HighPart exist only for old 32-bit code
        // that could not handle 64-bit integers natively. On modern 64-bit Windows,
        // QuadPart gives you the actual file size correctly in one line.
        LARGE_INTEGER fileSize{};   // {} initialises all fields to zero

        if (!GetFileSizeEx(fileHandle, &fileSize))
        {
            DWORD err = GetLastError();
            outError = L"GetFileSizeEx failed on '" + filePath + L"': " + GetWin32ErrorString(err);
            CloseHandle(fileHandle);
            return false;
        }

        if (fileSize.QuadPart == 0)
        {
            outData.clear();
            CloseHandle(fileHandle);
            return true;
        }

        // Allocate exactly as many bytes as the file contains.
        // We cast QuadPart (64-bit LONGLONG) to size_t (64-bit on x64) — safe here
        // because size_t and LONGLONG are the same width on 64-bit platforms.
        // On a 32-bit build with a file larger than 2GB this would overflow, but
        // GhostFS targets 64-bit Windows exclusively, so this is fine.
        outData.resize(static_cast<size_t>(fileSize.QuadPart));

        DWORD bytesRead = 0;
        DWORD readOk = ReadFile(fileHandle, outData.data(), static_cast<DWORD>(fileSize.QuadPart), &bytesRead, nullptr);

        if (!readOk || bytesRead != static_cast<DWORD>(fileSize.QuadPart))
        {
            DWORD err = GetLastError();
            outError = L"ReadFile failed on '" + filePath + L"': " + GetWin32ErrorString(err);
            CloseHandle(fileHandle);
            return false;
        }

        CloseHandle(fileHandle);
        return true;
    }

    std::wstring BuildStreamPath(const std::wstring& filePath, const std::wstring& streamName)
    {
        // NTFS ADS syntax is simply "filename:streamname".
        // The colon is the separator. Stream names can be almost anything
        // except a few reserved characters. We prefix with "ghost_" by
        // convention so our streams are identifiable and do not accidentally
        // collide with system streams (like Zone.Identifier, which Windows
        // uses to mark files downloaded from the internet).
        return filePath + L":" + streamName;
    }
}//namespace ghostfs

