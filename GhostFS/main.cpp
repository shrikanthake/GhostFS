
#include <iostream>
#include "include/file_utils.h"
#include "include/ads_vault.h"

int wmain(int argc, wchar_t* argv[]) {
    
    //std::wstring error;

    ////write a plane file
    //std::wstring message = L"Hello From GhostFS";
    //std::vector<BYTE> writeData(message.begin(), message.end());

    //if (!ghostfs::WriteToFile(L"D:\\Computer\\FirstWin32Project\\Dev\\GhostFS\\GhostFS\\tests\\New Text Document.txt", writeData, error))
    //{
    //    std::wcerr << L"WriteFile Failed with error: " << error << L"\n";
    //    return 1;
    //}

    //std::wcout << L"Write succeeded.\n";

    //// Read it back and verify the content round-trips correctly
    //std::vector<BYTE> readData;

    //if (!ghostfs::ReadFromFile(L"D:\\Computer\\FirstWin32Project\\Dev\\GhostFS\\GhostFS\\tests\\New Text Document.txt", readData, error))
    //{
    //    std::wcerr << L"ReadFile failed with error: " << error << L"\n";
    //    return 1;
    //}

    //std::wstring readBackData(readData.begin(), readData.end());
    //std::wcout << L"Read Back: " << std::wstring(readBackData.begin(), readBackData.end()) << L"\n";

    //// Deliberately trigger an error to verify our error handling works
    //std::vector<BYTE> dummy;
    //if (!ghostfs::ReadFromFile(L"does_not_exist.txt", dummy, error)) {
    //    std::wcout << L"Expected error caught: " << error << L"\n";
    //}

    ghostfs::AdsVault vault;
    std::wstring error;

    // Test setup: create a visible "carrier" file.
    // In GhostFS the carrier is the decoy — the file that appears empty to
    // anyone not using GhostFS. The real content lives in its ADS streams.
    // We create it as a plain empty file first, then attach streams to it.
    const std::wstring carrierFile = L"D:\\Computer\\FirstWin32Project\\Dev\\GhostFS\\GhostFS\\tests\\carrier_test.txt";

    // Write a visible decoy message to the default stream (what Explorer sees)
    std::string decoy = "Nothing to see here!";
    std::vector<BYTE> decoyBytes(decoy.begin(), decoy.end());

    if (!ghostfs::WriteToFile(carrierFile, decoyBytes, error))
    {
        std::wcerr << L"Could not create carrier file: " << error << L"\n";
        return 1;
    }

    std::wcout << L"Carrier file created: " << carrierFile << L"\n";

    // Test 1: Store a secret payload in the ghost_data ADS stream
    // On disk this creates: carrier_test.txt:ghost_data
    // Explorer still shows carrier_test.txt as containing "Nothing to see here."
    std::string secret = "This is secret code Bravo-69-7";
    std::vector<BYTE> secrteBytes(secret.begin(), secret.end());

    if (!vault.StoreStream(carrierFile, L"ghost_data", secrteBytes, error))
    {
        std::wcerr << L"StoreStream failed: " << error << L"\n";
        return 1;
    }

    std::wcout << L"Secret stored in ADS stream.\n";

    // Test 2: Read it back and verify it matches what we wrote
    std::vector<BYTE> readBack;
    if (!vault.ReadStream(carrierFile, L"ghost_data", readBack, error))
    {
        std::wcerr << L"ReadStream failed: " << error << L"\n";
        return 1;
    }

    std::wcout << L"Data read Successfully" << L"\n";

    std::string recovered(readBack.begin(), readBack.end());
    if (recovered != secret) {
        std::wcerr << L"Data mismatch — ADS round-trip broken!\n";
        return 1;
    }
    std::wcout << L"Round-trip verified: \""
        << std::wstring(recovered.begin(), recovered.end())
        << L"\"\n";

   // Test 3: Verify the carrier file's default stream is untouched.
   // This confirms that writing to :ghost_data did not corrupt the visible file.

    std::vector<BYTE> defaultContent;
    if (!ghostfs::ReadFromFile(carrierFile, defaultContent, error)) {
        std::wcerr << L"Could not read carrier file: " << error << L"\n";
        return 1;
    }

    std::string visibleContent(defaultContent.begin(), defaultContent.end());
    std::wcout << L"Carrier default stream still shows: \""
        << std::wstring(visibleContent.begin(), visibleContent.end())
        << L"\"\n";

    // Test ListStreams — store a second stream, then list all
    std::vector<BYTE> rulesData = { '{', '}' }; // placeholder JSON
    vault.StoreStream(carrierFile, L"ghost_rules", rulesData, error);

    std::vector<ghostfs::StreamInfo> streams;
    if (!vault.ListStreams(carrierFile, streams, error)) {
        std::wcerr << L"ListStreams failed: " << error << L"\n";
    }
    else {
        std::wcout << L"\nStreams on " << carrierFile << L":\n";
        for (const auto& s : streams)
            std::wcout << L"  :" << s.streamName << L"  (" << s.sizeBytes << L" bytes)\n";
    }

    // Test DeleteStream
    if (!vault.DeleteStream(carrierFile, L"ghost_rules", error))
        std::wcerr << L"DeleteStream failed: " << error << L"\n";
    else
        std::wcout << L"\nghost_rules stream deleted.\n";

    // List again to confirm deletion
    streams.clear();
    vault.ListStreams(carrierFile, streams, error);
    std::wcout << L"Streams remaining after delete:\n";
    for (const auto& s : streams)
        std::wcout << L"  :" << s.streamName << L"  (" << s.sizeBytes << L" bytes)\n";

    return 0;
}