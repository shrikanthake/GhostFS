#pragma once

// windows.h is the master header for all Win32 APIs.
// It is a large header — on some projects people define WIN32_LEAN_AND_MEAN
// before including it to skip rarely-used parts like COM and Winsock.
// We already set WIN32_LEAN_AND_MEAN in project properties, so just including
// it here gives us the core Win32 surface we need.

#include <windows.h>
#include <string>
#include <vector>

// A small wrapper around Win32 file operations.

namespace ghostfs
{
	// WriteToFile and ReadFromFile intentionally accept a std::wstring for the
	// path instead of a plain std::string. Win32 internally works with UTF-16
	// (wide characters). The W suffix on CreateFileW means "wide string version."
	// If we used narrow strings (char*), we would need to convert them, and we
	// would silently break on paths with non-ASCII characters (Cyrillic, Chinese,
	// etc). Using wstring from the start avoids that entire class of bugs.
	
	// filePath can be a normal path OR an ADS path like L"salary.xlsx:ghost_data"
	// Both work identically — that is the elegant part of how ADS is designed.
	bool WriteToFile(const std::wstring& filePath, const std::vector<BYTE>& data, std::wstring& outError);

	// Reads all bytes from a file path into a vector.
	// Returns true on success.
	bool ReadFromFile(const std::wstring& filePath, std::vector<BYTE>& outData, std::wstring& outError);

	// Win32 errors are DWORD values (numbers like 2, 5, 32).
	// This converts them to readable English so we are not debugging error code 87.
	// Converts a Win32 error code to a readable string.
	// We will call this everywhere — Win32 errors are just numbers otherwise.
	std::wstring GetWin32ErrorString(DWORD errorCode);

	// Builds an NTFS ADS path from a base file path and a stream name.
	// Example: BuildStreamPath(L"salary.xlsx", L"ghost_data")
	//          returns L"salary.xlsx:ghost_data"
	//
	// This function exists to make stream path construction readable.
	// A raw string like filePath + L":" + streamName scattered across the
	// codebase is easy to get wrong (wrong colon, wrong order).
	// One function means one place to fix if the format ever changes.
	std::wstring BuildStreamPath(const std::wstring& filePath, const std::wstring& streamName);
}// namespace ghostfs