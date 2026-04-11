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

	// Opens the target file, calls NtQueryInformationFile to get the raw stream
	// data, then walks the variable-length structure chain to extract each stream
	// name and size.
	//
	// Why we need a loop + growing buffer:
	// We do not know in advance how many streams a file has, so we do not know
	// how large a buffer to provide. The standard pattern is: start with a
	// reasonable size (4KB), call the function, and if it returns
	// STATUS_BUFFER_OVERFLOW, double the buffer and try again.
	bool AdsVault::ListStreams(const std::wstring& targetFilePath, std::vector<StreamInfo>& outStreams, std::wstring& outError)
	{
		outStreams.clear();

		// We need a handle opened with specific access rights for this query.
		// FILE_READ_ATTRIBUTES does not open the file for data access — it only
		// allows querying metadata (names, sizes, timestamps). This is intentional:
		// we want to list streams without needing read permission on the content.
		// FILE_SHARE_READ | FILE_SHARE_WRITE allows other processes to have the
		// file open simultaneously — important because we might list streams on a
		// file that is currently open in another application.
		HANDLE fileHandle = CreateFileW(targetFilePath.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS, ////required for querying certain file info;
															// harmless on regular files, necessary for
															// directories if we ever extend this to folders
			nullptr
		);

		if (fileHandle == INVALID_HANDLE_VALUE)
		{
			DWORD err = GetLastError();
			outError = L"ListStreams: could not open '" + targetFilePath + L"': " + GetWin32ErrorString(err);
			return false;
		}

		// Load NtQueryInformationFile dynamically from ntdll.dll.
		// ntdll.dll is always loaded in every Windows process — GetModuleHandle
		// retrieves its address without loading a new copy.
		// GetProcAddress looks up the function by name and returns a raw pointer.
		// We cast that pointer to our function pointer type so we can call it.
		HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
		if (!ntdll)
		{
			// This should never happen — ntdll is always present — but we check
			// anyway because defensive coding here costs nothing.
			outError = L"ListStreams: could not get ntdll.dll handle.";
			CloseHandle(fileHandle);
			return false;
		}

		// GetProcAddress returns a FARPROC (a generic function pointer).
		// We reinterpret_cast it to our specific function pointer type.
		// This cast is safe because we know the actual function signature matches
		// our typedef — it is documented in the WDK.
		PFN_NtQueryInformationFile NtQueryInformationFile = reinterpret_cast<PFN_NtQueryInformationFile>(GetProcAddress(ntdll, "NtQueryInformationFile"));

		if (!NtQueryInformationFile)
		{
			outError = L"ListStreams: NtQueryInformationFile not found in ntdll.";
			CloseHandle(fileHandle);
			return false;
		}

		// Start with a 4KB buffer. Most files have very few streams, so this
		// is enough in the common case. If not, we grow and retry below.
		ULONG bufferSize = 4096;
		std::vector<BYTE> buffer(bufferSize);

		NTSTATUS status;
		IO_STATUS_BLOCK ioStatus{};

		// Retry loop: if our buffer is too small, double it and try again.
		// STATUS_BUFFER_OVERFLOW (0x80000005) means the data was truncated.
		// We keep doubling until it fits or we hit an unreasonable size.

		while (true)
		{
			buffer.resize(bufferSize);

			status = NtQueryInformationFile(fileHandle, &ioStatus, buffer.data(), // Windows writes the stream info into our buffer
				bufferSize,
				FileStreamInformation // 22 — asking for stream names and sizes
			);

			// STATUS_SUCCESS = 0, STATUS_BUFFER_OVERFLOW = 0x80000005
			// Any other non-zero value is an unexpected error.
			if (status == 0)
			{
				break; //success — buffer was large enough
			}

			if (status == (NTSTATUS)0x80000005)
			{
				// Buffer too small. Double it and try again.
				// Cap at 1MB to avoid runaway allocation on a pathological file.
				if (bufferSize >= 1024 * 1024)
				{
					outError = L"ListStreams: stream info exceeded 1MB — giving up.";
					CloseHandle(fileHandle);
					return false;
				}
				bufferSize = bufferSize * 2;
				continue;
			}

			// Any other NTSTATUS error — format it as hex since NT error codes
			// are not in the Win32 GetLastError table.
			wchar_t hexErr[32];
			swprintf_s(hexErr, L"NTSTATUS 0x%08X", (unsigned)status);
			outError = L"ListStreams: NtQueryInformationFile failed with ";
			outError += hexErr;
			CloseHandle(fileHandle);
			return false;
		}

		// Walk the chain of FILE_STREAM_INFORMATION entries.
		// The entries are packed contiguously in our buffer. NextEntryOffset
		// tells us how many bytes to advance to reach the next entry.
		// When NextEntryOffset is 0, we are on the last entry.
		const BYTE* cursor = buffer.data();

		while (cursor < buffer.data() + bufferSize)
		{
			const FILE_STREAM_INFORMATION* entry = reinterpret_cast<const FILE_STREAM_INFORMATION*>(cursor);

			// StreamName is a wide string of StreamNameLength bytes.
			// Note: StreamNameLength is in BYTES, not characters.
			// Each wchar_t is 2 bytes, so character count = StreamNameLength / 2.
			std::wstring rawName(entry->StreamName, entry->StreamNameLength / sizeof(WCHAR));

			// Windows returns stream names in the format ":streamname:$DATA"
			// for named streams, and "::$DATA" for the default stream.
			//
			// We skip the default stream — it is not a GhostFS stream.
			// For named streams, we strip the leading colon and the trailing :$DATA
			// to get back the clean name like "ghost_data".
			if (rawName == L"::$DATA")
			{
				// This is the default stream — skip it
			}
			else
			{
				// Strip leading ":"  → "ghost_data:$DATA"
				// Strip trailing ":$DATA"  → "ghost_data"
				std::wstring cleanName = rawName;

				if (!cleanName.empty() && cleanName.front() == L':')
					cleanName = cleanName.substr(1);

				// Find and remove the ":$DATA" suffix
				const std::wstring suffix = L":$DATA";
				size_t suffixPos = cleanName.rfind(suffix);
				if (suffixPos != std::wstring::npos)
				{
					cleanName = cleanName.substr(0, suffixPos);
				}

				StreamInfo info;
				info.streamName = cleanName;
				info.sizeBytes = entry->StreamSize.QuadPart;
				outStreams.push_back(info);
			}

			// If NextEntryOffset is 0, this was the last entry — stop walking.
			if (entry->NextEntryOffset == 0)
			{
				break;
			}

			// Advance the cursor by exactly NextEntryOffset bytes to reach
			// the next FILE_STREAM_INFORMATION structure in the buffer.
			cursor = cursor + entry->NextEntryOffset;
		}

		CloseHandle(fileHandle);
		return true;
	}

	// Deleting a named ADS stream is done by passing the full stream path to
	// DeleteFile — the same API you would use to delete a regular file.
	// NTFS handles it correctly: only that named stream is removed. The default
	// stream and all other named streams on the file are untouched.
	//
	// Important limitation to understand:
	// DeleteFile removes the stream's MFT entry, but the cluster data on disk
	// may persist until overwritten by new files. For truly sensitive data,
	// you would zero-fill the stream content first with FSCTL_SET_ZERO_DATA
	// before deleting. We will add that secure version in the self-destruct
	// module (Phase 4). For now, this is the basic non-secure delete.
	bool AdsVault::DeleteStream(const std::wstring& targetFilePath, const std::wstring& streamName, std::wstring& outError)
	{
		std::wstring streamPath = BuildStreamPath(targetFilePath, streamName);

		// DeleteFileW returns TRUE on success, FALSE on failure.
		// It sets the last error on failure, which we retrieve with GetLastError.
		if (!DeleteFileW(streamPath.c_str()))
		{
			DWORD err = GetLastError();
			outError = L"DeleteStream failed on '" + streamPath + L"': "
			+ GetWin32ErrorString(err);
			return false;
		}

		return true;
	}
}