#pragma once
#include <windows.h>
#include <string>
#include <vector>

// A small wrapper around Win32 file operations.

namespace ghostfs
{
	// Writes bytes to a file path (or an ADS stream path like "file.txt:streamname").
	// Returns true on success, false on failure.
	// outError receives a human-readable error string on failure.
	bool WriteToFile(const std::wstring& filePath, const std::vector<BYTE>& data, std::wstring& outError);

	// Reads all bytes from a file path into a vector.
	// Returns true on success.
	bool ReadFromFile(const std::wstring& filePath, std::vector<BYTE>& outData, std::wstring& outError);

	// Converts a Win32 error code to a readable string.
	// We will call this everywhere — Win32 errors are just numbers otherwise.
	std::wstring GetWin32ErrorString(DWORD errorCode);
}// namespace ghostfs