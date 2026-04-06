#pragma once
#include <windows.h>
#include <string>
#include <vector>

// AdsVault is the storage layer of GhostFS.
// Its only job is to put bytes into NTFS named streams and get them back out.
// It does not know about encryption, rules, or self-destruct — those are
// higher-level concerns. This class stays focused on one thing: stream I/O.
//
// This separation matters because when something breaks, you want to know
// immediately whether the problem is "bytes are not reaching disk" (AdsVault)
// or "bytes are being encrypted wrong" (the crypto layer above it).

namespace ghostfs
{

	// Describes one named stream found on a file.
	// We use a struct rather than a pair<> because named members are self-documenting.
	struct StreamInfo
	{
		std::wstring streamName; //the stream name, e.g. L"ghost_data"
		LONGLONG sizeBytes; //exact byte size of this stream's content
	};

	class AdsVault
	{
	public:

		// StoreStream writes 'data' into the named ADS stream of 'targetFile'.
		// If the stream already exists, it is overwritten completely.
		//
		// Example:
		//   StoreStream(L"C:\\Work\\salary.xlsx", L"ghost_data", encryptedBytes, err)
		//   This creates/overwrites the stream salary.xlsx:ghost_data on disk.
		bool StoreStream(const std::wstring& targetFilePath, const std::wstring& streamName, const std::vector<BYTE>& data, std::wstring& outError);

		// ReadStream reads all bytes from the named ADS stream back into memory.
		// Returns false if the stream does not exist (which is a normal condition —
		// callers should check before assuming a file has been vaulted). vaulted - never processed file
		bool ReadStream(const std::wstring& targetFilePath, const std::wstring& streamName, std::vector<BYTE>& outData, std::wstring& outError);

		// ListStreams enumerates every named stream attached to targetFile.
		bool ListStreams(const std::wstring& targetFilePath, std::vector<StreamInfo>& outStreams, std::wstring& outError);

		// DeleteStream removes a single named stream permanently.
		// The default data stream and all other streams are untouched.
		// Note: this uses a simple delete, not a secure zero-fill.
		// We will add the secure version in the self-destruct module later.
		bool DeleteStream(const std::wstring& targetFilePath, const std::wstring& streamName, const std::wstring& outError);
	};

}//namespace ghostfs
