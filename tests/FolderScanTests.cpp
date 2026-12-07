#include "stdafx.h"
#include "FolderScan.h"
#include "Hasher.h"
#include "PdfReport.h"
#include "Utils.h"
#include <iostream>

namespace
{
    void Check(bool success, const char* message)
    {
        if (!success)
            throw std::runtime_error(message);
    }

    void Write(const std::wstring& path, const std::string& bytes)
    {
        HANDLE file = CreateFileW(folders::ExtendedPath(path).c_str(), GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, 0, nullptr);
        Check(file != INVALID_HANDLE_VALUE, "Create file");
        utils::AutoCloseHandle close(file);
        DWORD written = 0;
        Check(WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
            written == bytes.size(), "Write file");
    }

    void Mkdir(const std::wstring& path)
    {
        Check(CreateDirectoryW(folders::ExtendedPath(path).c_str(), nullptr) != FALSE, "Create directory");
    }

    void CheckAlgorithms()
    {
        const struct { LPCWSTR name; const char* expected; } vectors[] = {
            {L"MD5", "900150983cd24fb0d6963f7d28e17f72"},
            {L"SHA1", "a9993e364706816aba3e25717850c26c9cd0d89d"},
            {L"SHA1-base32", "VGMT4NSHA2AWVOR6EVYXQUGCNSONBWE5"},
            {L"SHA256", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
            {L"SHA384", "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7"},
            {L"SHA512", "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"},
            {L"CRC32", "352441c2"}
        };
        for (const auto& vector : vectors)
        {
            auto hash = CreateHasher(vector.name);
            BYTE abc[] = {'a', 'b', 'c'};
            hash->Init();
            hash->HashBlock(abc, 1);
            hash->HashBlock(abc + 1, 2);
            hash->Stop();
            Check(_stricmp(hash->GetHash(), vector.expected) == 0, "Known-answer hash");
        }
    }

    void CheckScans(const std::wstring& fixture)
    {
        const auto root = fixture + L"\\tree";
        const auto nested = root + L"\\nested";
        const DWORD junctionAttributes = GetFileAttributesW((root + L"\\loop").c_str());
        const bool localJunction = junctionAttributes != INVALID_FILE_ATTRIBUTES &&
            (junctionAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        const unsigned int localSkips = localJunction ? 1 : 0;
        Mkdir(nested);
        Mkdir(nested + L"\\empty");
        Write(root + L"\\abc", "abc");
        Write(root + L"\\zero", "");
        Write(root + L"\\hidden", "abc");
        Write(root + L"\\system", "abc");
        Write(root + L"\\locked", "abc");
        Check(SetFileAttributesW((root + L"\\hidden").c_str(), FILE_ATTRIBUTE_HIDDEN) != FALSE, "Hidden flag");
        Check(SetFileAttributesW((root + L"\\system").c_str(), FILE_ATTRIBUTE_SYSTEM) != FALSE, "System flag");
        Check(SetFileAttributesW((root + L"\\abc").c_str(), FILE_ATTRIBUTE_READONLY) != FALSE, "Read-only flag");
        HANDLE locked = CreateFileW((root + L"\\locked").c_str(), GENERIC_READ, 0,
            nullptr, OPEN_EXISTING, 0, nullptr);
        Check(locked != INVALID_HANDLE_VALUE, "Lock fixture");
        utils::AutoCloseHandle close(locked);

        auto deep = nested;
        for (int index = 0; index < 5; ++index)
        {
            deep += L"\\" + std::wstring(70, L'a');
            Mkdir(deep);
        }
        const auto longFile = deep + L"\\long.txt";
        Check(longFile.size() > MAX_PATH, "Long-path fixture");
        Write(longFile, "abc");
        Mkdir(fixture + L"\\nested-only");
        Mkdir(fixture + L"\\nested-only\\child");
        Write(fixture + L"\\nested-only\\child\\abc", "abc");

        const auto proceed = [] { return true; };
        const auto noProgress = [](const folders::Summary&, unsigned long long) {};
        std::vector<folders::FileResult> results;
        const auto capture = [&](folders::FileResult&& file) { results.push_back(std::move(file)); };

        folders::Summary top;
        top.roots = {root};
        top.algorithm = L"SHA256";
        folders::Scan(top, proceed, capture, noProgress);
        Check(top.files == 5 && top.successful == 4 && top.failed == 1 && top.skipped == 1 + localSkips && top.directories == 1 && top.processedFiles == 4,
            "Top-level totals and junction skip");
        Check(top.issues.size() == 2 + localSkips, "Top-level exception records");

        folders::Summary recursive;
        recursive.roots = {root, fixture + L"\\nested-only", fixture + L"\\missing"};
        recursive.algorithm = L"SHA256";
        recursive.options.recursive = true;
        recursive.options.hidden = recursive.options.system = recursive.options.emptyFiles = false;
        results.clear();
        folders::Scan(recursive, proceed, capture, noProgress);
        Check(recursive.files == 7 && recursive.finishedFiles == 7 && recursive.successful == 3 && recursive.processedFiles == 3 &&
            recursive.directories == 10 &&
            recursive.skipped == 3 + localSkips && recursive.failed == 2 && recursive.emptyDirectories == 1 &&
            recursive.bytes == 9, "Recursive totals, failures, filters, and empty directory");
        Check(recursive.issues.size() == 5 + localSkips, "Recursive exceptions");
        bool sawLong = false;
        for (const auto& file : results)
        {
            sawLong = sawLong || file.path == longFile;
            Check(_wcsicmp(file.hash.c_str(),
                L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0, "File hash");
        }
        Check(sawLong, "Long-path result");

        folders::Summary junction;
        std::wstring junctionPath = root + L"\\loop";
        if (!localJunction)
        {
            wchar_t windows[MAX_PATH] = {};
            GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
            junctionPath = std::wstring(windows, 3) + L"Documents and Settings";
        }
        const DWORD attributes = GetFileAttributesW(junctionPath.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        {
            junction.roots = {junctionPath};
            junction.algorithm = L"SHA256";
            junction.options.recursive = true;
            folders::Scan(junction, proceed, capture, noProgress);
            Check(junction.files == 0 && junction.skipped == 1, "Explicit junction root");
            if (!localJunction)
                std::cout << "Explicit Windows junction passed; descendant junction fixture unavailable.\n";
        }
        else
            std::cout << "SKIP: no usable junction fixture.\n";

        folders::Summary cancelled;
        cancelled.roots = {root};
        cancelled.algorithm = L"SHA256";
        cancelled.options.recursive = true;
        results.clear();
        folders::Scan(cancelled, [&] { return results.empty(); }, capture, noProgress);
        Check(results.size() == 1 && cancelled.successful == 1 && cancelled.finishedFiles >= 1 &&
            cancelled.cancelled, "Cancellation preserves completed result");

        Mkdir(fixture + L"\\changing");
        const auto changingFile = fixture + L"\\changing\\file";
        Write(changingFile, std::string(2 * 1024 * 1024, 'x'));
        folders::Summary stoppedDuringRead;
        stoppedDuringRead.roots = {fixture + L"\\changing"};
        stoppedDuringRead.algorithm = L"SHA256";
        bool keepReading = true;
        folders::Scan(stoppedDuringRead, [&] { return keepReading; }, capture,
            [&](const folders::Summary&, unsigned long long bytes)
            {
                if (bytes)
                    keepReading = false;
            });
        Check(stoppedDuringRead.cancelled && stoppedDuringRead.skipped == 1 &&
            stoppedDuringRead.successful == 0 && stoppedDuringRead.issues.size() == 1 &&
            stoppedDuringRead.issues.front().skipped && stoppedDuringRead.issues.front().path == changingFile,
            "Partial file is documented as skipped");

        folders::Summary modified;
        modified.roots = {fixture + L"\\changing"};
        modified.algorithm = L"SHA256";
        bool changed = false;
        folders::Scan(modified, proceed, capture, [&](const folders::Summary&, unsigned long long bytes)
        {
            if (bytes && !changed)
            {
                Write(changingFile, "");
                changed = true;
            }
        });
        Check(modified.warnings == 1 && modified.successful == 1 && modified.processedFiles == 0 && modified.bytes == 1024 * 1024,
            "Truncation warning and bytes read");

        CStringW error;
        std::vector<std::shared_ptr<folders::Summary>> scans{std::make_shared<folders::Summary>(recursive)};
        Check(pdfreport::SaveForensicHashReportBatch((fixture + L"\\exceptions.pdf").c_str(),
            {}, error, scans, CStringW(L"Test case")), "Exception-only PDF");
        std::ifstream report((fixture + L"\\exceptions.pdf").c_str(), std::ios::binary);
        std::ostringstream pdf;
        pdf << report.rdbuf();
        const std::string text = pdf.str();
        const auto summary = text.find("(FOLDER SCAN SUMMARY)");
        Check(text.find("(CASE DETAILS)") < summary && text.find("UTC") != std::string::npos,
            "PDF metadata headings and local timestamps");
        Check(text.find("(FOLDER SCAN 1)") == std::string::npos,
            "A single scan appears only in the summary");
        const auto errors = text.find("(Folder Scan Errors and Warnings)");
        const auto skips = text.find("(Skipped Files and Folders)");
        Check(summary != std::string::npos && errors != std::string::npos &&
            skips != std::string::npos && summary < errors && errors < skips &&
            text.find("(Skipped zero-byte file)", skips) != std::string::npos,
            "Skipped entries appear in the final PDF table");
        std::vector<ForensicHashReportData> rows(25);
        for (size_t index = 0; index < rows.size(); ++index)
        {
            auto& row = rows[index];
            row.pathname.Format(L"C:\\Test\\Directory%zu\\abc.txt", index);
            row.fileSize = 3;
            row.algorithm = L"SHA-256";
            row.hash = L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
            GetSystemTimeAsFileTime(&row.hashStartedUtc);
            row.hashedUtc = row.hashStartedUtc;
            row.suppressUserProfile = false;
        }
        Check(pdfreport::SaveForensicHashReportBatch((fixture + L"\\multipage.pdf").c_str(),
            rows, error, scans), "Multi-path PDF");

        auto first = std::make_shared<folders::Summary>();
        first->roots = {L"C:\\Evidence"};
        first->options.recursive = true;
        first->start = recursive.start;
        first->end = recursive.end;
        first->files = 3;
        first->processedFiles = 2;
        auto second = std::make_shared<folders::Summary>(*first);
        second->roots = {L"D:\\More"};
        second->files = 2;
        second->processedFiles = 1;
        first->skipped = second->skipped = 1;
        first->issues.push_back({L"C:\\Evidence\\skip.txt", L"Skipped hidden entry", 0, true});
        second->issues.push_back({L"D:\\More\\skip.txt", L"Skipped zero-byte file", 0, true});
        rows.resize(3);
        rows[0].pathname = L"C:\\Evidence\\Beta\\c.txt";
        rows[1].pathname = L"C:\\Evidence\\Alpha\\Child\\b.txt";
        rows[2].pathname = L"D:\\More\\a.txt";
        Check(pdfreport::SaveForensicHashReportBatch((fixture + L"\\combined.pdf").c_str(),
            rows, error, {first, second}), "Combined scan PDF");
        std::ifstream combined((fixture + L"\\combined.pdf").c_str(), std::ios::binary);
        std::ostringstream combinedPdf;
        combinedPdf << combined.rdbuf();
        const auto document = combinedPdf.str();
        const auto rootPath = document.find(R"((C:\\Evidence))");
        const auto alphaPath = document.find(R"((C:\\Evidence\\Alpha))");
        const auto childPath = document.find(R"((C:\\Evidence\\Alpha\\Child))");
        const auto betaPath = document.find(R"((C:\\Evidence\\Beta))");
        const auto secondRoot = document.find(R"((D:\\More))");
        Check(rootPath < alphaPath && alphaPath < childPath && childPath < betaPath &&
            betaPath < secondRoot && secondRoot != std::string::npos,
            "Folder paths use tree order independently of result-row order");
        const auto pathsHeading = document.find("(FILE PATHS)");
        const auto firstScan = document.find("(FOLDER SCAN 1)");
        const auto secondScan = document.find("(FOLDER SCAN 2)");
        const auto hashHeading = document.find("(FILE HASHES)");
        const auto firstPageEnd = document.find("endstream", pathsHeading);
        Check(firstPageEnd < hashHeading && hashHeading < document.find("endstream", firstPageEnd + 9) &&
            document.find("(FILE HASHES)", hashHeading + 1) == std::string::npos,
            "All hashes start on page two when at least one row would overflow page one");
        const auto skippedTable = document.find("(Skipped Files and Folders)");
        const auto firstGroup = document.find("(Folder Scan 1)", skippedTable);
        const auto secondGroup = document.find("(Folder Scan 2)", skippedTable);
        Check(document.find("(5 found / 3 processed / 2 exceptions)") != std::string::npos &&
            pathsHeading < rootPath && secondRoot < firstScan && firstScan < secondScan &&
            secondScan < document.find("endstream", pathsHeading) && secondScan < skippedTable &&
            document.find("reparse points skipped") == std::string::npos,
            "Combined totals and paired scan sections after the file paths");
        Check(skippedTable < firstGroup && firstGroup < secondGroup && secondGroup != std::string::npos &&
            secondGroup < document.find("endstream", firstGroup) &&
            document.find("(Reason)", firstGroup) < secondGroup &&
            document.find("(Reason)", secondGroup) < document.find("(Skipped zero-byte file)", secondGroup),
            "Each scan has its own skipped-items table");

        const auto shortPath = fixture + L"\\hashes-on-first-page.pdf";
        Check(pdfreport::SaveForensicHashReport(shortPath.c_str(), rows.front(), error), "Single-row PDF");
        std::ifstream shortReport(shortPath.c_str(), std::ios::binary);
        std::ostringstream shortPdf;
        shortPdf << shortReport.rdbuf();
        const auto shortDocument = shortPdf.str();
        Check(shortDocument.find("(FILE HASHES)") < shortDocument.find("endstream"),
            "Hashes stay on page one when all rows fit");

        const auto makeSkipReport = [&](int count, const wchar_t* name)
        {
            auto scan = std::make_shared<folders::Summary>(*first);
            scan->issues.clear();
            scan->files = scan->skipped = count;
            scan->processedFiles = 0;
            for (int i = 0; i < count; ++i)
                scan->issues.push_back({L"C:\\Evidence\\Item-" + std::to_wstring(i),
                    L"Skipped hidden entry", 0, true});
            const auto path = fixture + L"\\" + name;
            Check(pdfreport::SaveForensicHashReportBatch(path.c_str(), {}, error, {scan}),
                "Generate skip pagination PDF");
            std::ifstream input(path.c_str(), std::ios::binary);
            std::ostringstream output;
            output << input.rdbuf();
            return output.str();
        };
        const auto intact = makeSkipReport(18, L"intact-table.pdf");
        const auto table = intact.find("(Folder Scan 1)");
        const auto firstItem = intact.find("Item-0)", table);
        const auto lastItem = intact.find("Item-17)", firstItem);
        Check(table != std::string::npos && firstItem < lastItem &&
            lastItem < intact.find("endstream", table) &&
            intact.find("endstream", intact.find("(CASE DETAILS)")) < table,
            "A table that fits on one page moves there intact");

        const auto split = makeSkipReport(60, L"continued-table.pdf");
        const auto continuation = split.find(R"((Folder Scan 1 \(continued\)))");
        Check(continuation != std::string::npos &&
            split.find("endstream", split.find("(Folder Scan 1)")) < continuation &&
            split.find("Item-59)", continuation) != std::string::npos,
            "An oversized table repeats its scan heading on a continuation page");
    }
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 2;
    try
    {
        CheckAlgorithms();
        CheckScans(argv[1]);
        std::cout << "Folder scan, PDF, and seven hash known-answer tests passed.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
