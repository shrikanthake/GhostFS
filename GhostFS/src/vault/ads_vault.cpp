#include <windows.h>
#include "../../include/ads_vault.h"
#include "../../include/file_utils.h"

typedef LONG NTSTATUS;

typedef struct _IO_STATUS_BLOCK {
	union {
		NTSTATUS Status;    // result code — STATUS_SUCCESS = 0, errors are negative
		PVOID    Pointer;
	};
	ULONG_PTR Information;  // for some queries, extra info about the result
} IO_STATUS_BLOCK, * PIO_STATUS_BLOCK;

typedef struct _FILE_STREAM_INFORMATION {
	ULONG         NextEntryOffset;       // add this to current pointer to get next entry
	ULONG         StreamNameLength;      // in bytes, not characters (Unicode = 2 bytes each)
	LARGE_INTEGER StreamSize;            // actual content size in bytes
	LARGE_INTEGER StreamAllocationSize;  // rounded up to NTFS cluster boundary (usually 4096)
	WCHAR         StreamName[1];         // first character of the name — rest follows in memory
} FILE_STREAM_INFORMATION, * PFILE_STREAM_INFORMATION;

const ULONG FileStreamInformation = 22;

// Function pointer type for NtQueryInformationFile
typedef NTSTATUS(WINAPI* PFN_NtQueryInformationFile)(
	HANDLE                 FileHandle,
	PIO_STATUS_BLOCK       IoStatusBlock,
	PVOID                  FileInformation,  // buffer we provide; Windows fills it in
	ULONG                  Length,           // size of our buffer in bytes
	ULONG                  FileInformationClass  // what we are asking for (22 = streams)
	);


namespace ghostfs
{
	//We already have WriteToFile which accepts
	// any valid Win32 path. An ADS path like "salary.xlsx:ghost_data" IS a valid
	// Win32 path — CreateFile understands the colon notation natively. So all
	// we do here is build the correct path string and hand it to WriteToFile.
	//
	// There is no special "ADS write API." The same CreateFile + WriteFile you
	// already know handles it. NTFS transparently routes the write to the correct
	// named stream based on the colon in the path.
	bool AdsVault::StoreStream(const std::wstring& targetFilePath, const std::wstring& streamName, const std::vector<BYTE>& data, std::wstring& outError)
	{
		
		// BuildStreamPath simply concatenates: targetFile + L":" + streamName
		// We centralised this in Phase 0 to avoid scattered string concatenation
		// that is easy to get wrong (forgetting the colon, wrong order, etc).
		std::wstring streamPath = BuildStreamPath(targetFilePath, streamName);

		// WriteToFile opens the path with CREATE_ALWAYS, which means:
		// - if the stream does not exist yet, it is created
		// - if the stream already exists, it is completely overwritten
		// This is the correct behaviour for a vault store operation.
		if (!WriteToFile(streamPath, data, outError))
		{
			// Prefix the error with context so the caller knows which operation
			// failed without having to parse the error string.
			outError = L"StoreStream failed: " + outError;
			return false;
		}

		return true;
	}

	// Same pattern as StoreStream — build the ADS path, call ReadFromFile.
	// ReadFromFile opens with OPEN_EXISTING, so if the stream does not exist
	// (i.e. this file has never been vaulted), it will fail with a clear error
	// rather than returning zero bytes silently.
	bool AdsVault::ReadStream(const std::wstring& targetFilePath, const std::wstring& streamName, std::vector<BYTE>& outData, std::wstring& outError)
	{
		std::wstring streamPath = BuildStreamPath(targetFilePath, streamName);

		if (!ReadFromFile(streamPath, outData, outError))
		{
			outError = L"ReadStream failed: " + outError;
			return false;
		}

		return true;
	}
}