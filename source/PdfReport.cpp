#include "stdafx.h"
#include "PdfReport.h"
#include <iomanip>
#include <map>
#include <cmath>

namespace
{
    const int PAGE_WIDTH = 792;   // US Letter landscape: 11 x 8.5 inches
    const int PAGE_HEIGHT = 612;
    const int LEFT = 36;
    const int RIGHT = 756;
    const int FOOTER_Y = 20;
    const int TABLE_BOTTOM = 42;
    const int CONTENT_TOP = 552;
    const int COL_FILE = 36;
    const int COL_SIZE = 200;
    const int COL_ALGORITHM = 310;
    const int COL_PATH = 395;
    const int COL_HASH = 445;
    const int COL_END = 756;
    const int TABLE_HEADER_HEIGHT = 24;
    const int LINE_HEIGHT = 11;

    std::string Narrow( const CStringW& value )
    {
        if (value.IsEmpty()) return std::string();
        int len = ::WideCharToMultiByte( CP_ACP, 0, value, value.GetLength(), NULL, 0, NULL, NULL );
        std::string result( len, '\0' );
        if (len > 0)
            ::WideCharToMultiByte( CP_ACP, 0, value, value.GetLength(), &result[0], len, NULL, NULL );
        return result;
    }

    std::string EscapePdf( const std::string& value )
    {
        std::string out;
        for (size_t i = 0; i < value.size(); ++i)
        {
            unsigned char c = (unsigned char)value[i];
            if (c == '\\' || c == '(' || c == ')') out += '\\';
            if (c == '\r' || c == '\n') out += ' ';
            else if (c >= 32) out += (char)c;
        }
        return out;
    }

    CStringW FormatLocal( const FILETIME& ft )
    {
        SYSTEMTIME utc = {0}, local = {0};
        ::FileTimeToSystemTime( &ft, &utc );
        ::SystemTimeToTzSpecificLocalTime( NULL, &utc, &local );

        FILETIME localFt = {0};
        ::SystemTimeToFileTime( &local, &localFt );
        ULARGE_INTEGER uUtc, uLocal;
        uUtc.LowPart = ft.dwLowDateTime; uUtc.HighPart = ft.dwHighDateTime;
        uLocal.LowPart = localFt.dwLowDateTime; uLocal.HighPart = localFt.dwHighDateTime;
        LONGLONG minutes = ((LONGLONG)uLocal.QuadPart - (LONGLONG)uUtc.QuadPart) / (10LL * 1000LL * 1000LL * 60LL);
        wchar_t sign = minutes < 0 ? L'-' : L'+';
        if (minutes < 0) minutes = -minutes;
        CStringW s;
        s.Format( L"%04u-%02u-%02u %02u:%02u:%02u (UTC%c%02lld:%02lld)",
            local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond,
            sign, minutes / 60, minutes % 60 );
        return s;
    }

    CStringW FileNameOnly( const CStringW& path )
    {
        return CStringW(::PathFindFileNameW((LPCWSTR)path));
    }

    CStringW DirectoryOnly( const CStringW& path )
    {
        const int slash = path.ReverseFind(L'\\');
        return slash < 0 ? CStringW() : path.Left(slash == 2 && path[1] == L':' ? slash + 1 : slash);
    }

    CStringW SuppressUserProfileName( const CStringW& directory )
    {
        // This affects report presentation only. The original pathname retained by
        // CyoHash and used for hashing is never modified.
        CStringW result(directory);
        CStringW lower(directory);
        lower.MakeLower();

        const CStringW marker(L"\\users\\");
        const int markerPos = lower.Find(marker);
        if (markerPos < 0)
            return result;

        const int profileStart = markerPos + marker.GetLength();
        if (profileStart >= directory.GetLength())
            return result;

        int profileEnd = directory.Find(L'\\', profileStart);
        if (profileEnd < 0)
            profileEnd = directory.GetLength();

        if (profileEnd <= profileStart)
            return result;

        CStringW remainder;
        if (profileEnd < directory.GetLength())
            remainder = directory.Mid(profileEnd);

        return CStringW(L"%USERPROFILE%") + remainder;
    }

    ULONGLONG FileTimeValue( const FILETIME& ft )
    {
        ULARGE_INTEGER value;
        value.LowPart = ft.dwLowDateTime;
        value.HighPart = ft.dwHighDateTime;
        return value.QuadPart;
    }

    std::vector<std::string> Wrap( const std::string& text, size_t width )
    {
        std::vector<std::string> lines;
        if (text.empty()) { lines.push_back(""); return lines; }
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t count = __min(width, text.size() - pos);
            size_t end = pos + count;
            if (end < text.size())
            {
                size_t space = text.rfind(' ', end);
                if (space != std::string::npos && space > pos + width / 2) end = space;
            }
            lines.push_back(text.substr(pos, end - pos));
            pos = end;
            while (pos < text.size() && text[pos] == ' ') ++pos;
        }
        return lines;
    }

    void TextLine( std::ostringstream& c, const char* font, int size, int x, int y, const std::string& text )
    {
        c << "BT /" << font << " " << size << " Tf " << x << " " << y << " Td (" << EscapePdf(text) << ") Tj ET\n";
    }

    void DrawFieldValue(std::ostringstream& content, int x, int y, int available,
        const std::string& value)
    {
        // Helvetica advance widths in thousandths of an em, ASCII 32 through 126.
        static const unsigned short widths[] = {
            278,278,355,556,556,889,667,191,333,333,389,584,278,333,278,278,
            556,556,556,556,556,556,556,556,556,556,278,278,584,584,584,556,
            1015,667,667,722,722,667,611,778,722,278,500,667,556,833,722,778,
            667,778,722,667,611,722,667,944,667,667,611,278,278,278,469,556,
            333,556,556,500,556,556,278,556,556,222,222,500,222,833,556,556,
            556,556,333,500,278,556,500,722,500,500,500,334,260,334,584
        };
        int advance = 0;
        for (unsigned char ch : value)
            advance += ch >= 32 && ch <= 126 ? widths[ch - 32] : 1000;
        const double width = advance * 9.0 / 1000;
        if (width <= available)
        {
            TextLine(content, "F1", 9, x, y, value);
            return;
        }

        // Keep a long value on one line without clipping its forensic text.
        const int percent = static_cast<int>(available * 10000.0 / width);
        content << "BT /F1 9 Tf " << percent / 100 << "." << (percent / 10) % 10 << percent % 10
            << " Tz " << x << " " << y << " Td (" << EscapePdf(value) << ") Tj 100 Tz ET\n";
    }

    void DrawLine( std::ostringstream& c, int x1, int y1, int x2, int y2 )
    {
        // Explicitly reset the stroke color to black before every rule. This
        // prevents row background fills from affecting grid rendering in PDF
        // viewers that are sensitive to graphics-state ordering.
        c << "0 G 0.55 w " << x1 << " " << y1 << " m " << x2 << " " << y2 << " l S\n";
    }

    void DrawTableHeader( std::ostringstream& c, int top )
    {
        const int bottom = top - TABLE_HEADER_HEIGHT;
        c << "0.94 g " << LEFT << " " << bottom << " " << (RIGHT - LEFT) << " " << TABLE_HEADER_HEIGHT << " re f 0 g\n";
        DrawLine(c, LEFT, top, RIGHT, top);
        DrawLine(c, LEFT, bottom, RIGHT, bottom);
        DrawLine(c, COL_FILE, top, COL_FILE, bottom);
        DrawLine(c, COL_SIZE, top, COL_SIZE, bottom);
        DrawLine(c, COL_ALGORITHM, top, COL_ALGORITHM, bottom);
        DrawLine(c, COL_PATH, top, COL_PATH, bottom);
        DrawLine(c, COL_HASH, top, COL_HASH, bottom);
        DrawLine(c, COL_END, top, COL_END, bottom);
        TextLine(c, "F2", 9, COL_FILE + 6, bottom + 8, "File Name");
        TextLine(c, "F2", 9, COL_SIZE + 6, bottom + 8, "File Size (bytes)");
        TextLine(c, "F2", 9, COL_ALGORITHM + 6, bottom + 8, "Algorithm");
        TextLine(c, "F2", 9, COL_PATH + 6, bottom + 8, "Path");
        TextLine(c, "F2", 9, COL_HASH + 6, bottom + 8, "Hash Value");
    }

    int RowHeight( const ForensicHashReportData& item )
    {
        const std::vector<std::string> fileLines = Wrap(Narrow(FileNameOnly(item.pathname)), 29);
        const std::vector<std::string> algorithmLines = Wrap(Narrow(item.algorithm), 12);
        const std::vector<std::string> hashLines = Wrap(Narrow(item.hash), 70);
        size_t lineCount = __max(fileLines.size(), algorithmLines.size());
        lineCount = __max(lineCount, hashLines.size());
        int height = 8 + (int)lineCount * LINE_HEIGHT;
        if (height < 25) height = 25;
        return height;
    }

    std::wstring HashMatchKey( const ForensicHashReportData& item )
    {
        CStringW algorithm(item.algorithm);
        CStringW hash(item.hash);
        algorithm.MakeUpper();
        hash.MakeUpper();

        std::wstring key((LPCWSTR)algorithm);
        key += L"\x1f";
        key += (LPCWSTR)hash;
        return key;
    }

    std::vector<int> BuildMatchGroups( const std::vector<ForensicHashReportData>& data )
    {
        std::map<std::wstring, size_t> counts;
        for (size_t i = 0; i < data.size(); ++i)
            ++counts[HashMatchKey(data[i])];

        std::map<std::wstring, int> groupIds;
        std::vector<int> groups(data.size(), -1);
        int nextGroup = 0;

        for (size_t i = 0; i < data.size(); ++i)
        {
            const std::wstring key = HashMatchKey(data[i]);
            if (counts[key] < 2)
                continue;

            std::map<std::wstring, int>::iterator existing = groupIds.find(key);
            if (existing == groupIds.end())
            {
                groupIds[key] = nextGroup;
                groups[i] = nextGroup;
                ++nextGroup;
            }
            else
            {
                groups[i] = existing->second;
            }
        }

        return groups;
    }

    std::string PdfColorComponent( unsigned int value )
    {
        // Convert an 8-bit component to a PDF 0..1 decimal without relying on
        // the process locale. Values used here are 192..255, so three decimal
        // places remain unique for every component value.
        if (value >= 255)
            return "1.000";

        const unsigned int thousandths = (value * 1000u + 127u) / 255u;
        std::ostringstream valueText;
        valueText << "0." << std::setw(3) << std::setfill('0') << thousandths;
        return valueText.str();
    }

    void FillMatchHighlight( std::ostringstream& c, int top, int bottom, int group )
    {
        if (group < 0)
            return;

        // Generate a unique pastel RGB value for every duplicate group rather
        // than cycling through a finite palette. Multiplication by an odd
        // constant is a permutation in the 18-bit space, so group colors do
        // not repeat for the first 262,144 distinct match groups. Each 6-bit
        // channel is shifted into the 192..255 range to keep the fill light
        // enough for black table text and rules.
        const unsigned int packed =
            (static_cast<unsigned int>(group + 1) * 2654435761u) & 0x3ffffu;
        const unsigned int red = 192u + (packed & 0x3fu);
        const unsigned int green = 192u + ((packed >> 6) & 0x3fu);
        const unsigned int blue = 192u + ((packed >> 12) & 0x3fu);

        c << PdfColorComponent(red) << " "
          << PdfColorComponent(green) << " "
          << PdfColorComponent(blue) << " rg "
          << LEFT << " " << bottom << " " << (RIGHT - LEFT) << " " << (top - bottom)
          << " re f 0 g\n";
    }

    void DrawRow( std::ostringstream& c, int top, int height, const ForensicHashReportData& item, int matchGroup, int pathIndicator )
    {
        const int bottom = top - height;
        FillMatchHighlight(c, top, bottom, matchGroup);

        // Draw the complete grid after the background fill. Drawing both the
        // top and bottom rules for every row prevents highlighted rows from
        // covering a neighboring horizontal rule in Edge and other viewers.
        DrawLine(c, LEFT, top, RIGHT, top);
        DrawLine(c, LEFT, bottom, RIGHT, bottom);
        DrawLine(c, COL_FILE, top, COL_FILE, bottom);
        DrawLine(c, COL_SIZE, top, COL_SIZE, bottom);
        DrawLine(c, COL_ALGORITHM, top, COL_ALGORITHM, bottom);
        DrawLine(c, COL_PATH, top, COL_PATH, bottom);
        DrawLine(c, COL_HASH, top, COL_HASH, bottom);
        DrawLine(c, COL_END, top, COL_END, bottom);

        const std::vector<std::string> fileLines = Wrap(Narrow(FileNameOnly(item.pathname)), 29);
        const std::vector<std::string> algorithmLines = Wrap(Narrow(item.algorithm), 12);
        const std::vector<std::string> hashLines = Wrap(Narrow(item.hash), 70);
        int textY = top - 15;
        for (size_t i = 0; i < fileLines.size(); ++i)
            TextLine(c, "F1", 8, COL_FILE + 6, textY - (int)i * LINE_HEIGHT, fileLines[i]);

        std::ostringstream sizeText;
        sizeText << item.fileSize;
        TextLine(c, "F1", 8, COL_SIZE + 6, textY, sizeText.str());

        for (size_t i = 0; i < algorithmLines.size(); ++i)
            TextLine(c, "F1", 8, COL_ALGORITHM + 6, textY - (int)i * LINE_HEIGHT, algorithmLines[i]);

        std::ostringstream pathText;
        pathText << pathIndicator;
        TextLine(c, "F1", 8, COL_PATH + 19, textY, pathText.str());

        for (size_t i = 0; i < hashLines.size(); ++i)
            TextLine(c, "F3", 7, COL_HASH + 6, textY - (int)i * LINE_HEIGHT, hashLines[i]);
    }

    bool IsZeroFileTime( const FILETIME& ft )
    {
        return ft.dwLowDateTime == 0 && ft.dwHighDateTime == 0;
    }

    void HashingTimes( const std::vector<ForensicHashReportData>& data, FILETIME& startTime, FILETIME& endTime )
    {
        startTime = IsZeroFileTime(data[0].hashStartedUtc) ? data[0].hashedUtc : data[0].hashStartedUtc;
        endTime = data[0].hashedUtc;
        ULONGLONG startValue = FileTimeValue(startTime);
        ULONGLONG endValue = FileTimeValue(endTime);

        for (size_t i = 1; i < data.size(); ++i)
        {
            const FILETIME candidateStart = IsZeroFileTime(data[i].hashStartedUtc) ? data[i].hashedUtc : data[i].hashStartedUtc;
            const ULONGLONG candidateStartValue = FileTimeValue(candidateStart);
            const ULONGLONG candidateEndValue = FileTimeValue(data[i].hashedUtc);
            if (candidateStartValue < startValue)
            {
                startTime = candidateStart;
                startValue = candidateStartValue;
            }
            if (candidateEndValue > endValue)
            {
                endTime = data[i].hashedUtc;
                endValue = candidateEndValue;
            }
        }
    }

    using ScanSummaries = std::vector<std::shared_ptr<folders::Summary>>;

    // A zero separator sorts before every folder-name character, so a branch
    // and its descendants stay together ahead of the next alphabetical sibling.
    std::wstring FolderKey(CStringW path)
    {
        path.TrimRight(L'\\');
        path.MakeUpper();
        std::wstring key(path.GetString());
        for (auto& ch : key)
            if (ch == L'\\')
                ch = L'\0';
        return key;
    }

    struct SourcePaths
    {
        std::vector<CStringW> paths;
        std::vector<int> indicators;
        SourcePaths(const std::vector<ForensicHashReportData>& data,
            const ScanSummaries& scans, bool suppressUserProfile)
        {
            std::map<std::wstring, CStringW> directories;
            std::vector<std::wstring> roots;
            for (const auto& scan : scans)
                for (const auto& root : scan->roots)
                {
                    const CStringW path(root.c_str());
                    auto key = FolderKey(path);
                    if (directories.emplace(key, path).second)
                        roots.push_back(std::move(key));
                }

            for (const auto& item : data)
            {
                CStringW path = DirectoryOnly(item.pathname);
                if (path.IsEmpty())
                    continue;
                const auto key = FolderKey(path);
                directories.emplace(key, path);
                for (const auto& root : roots)
                {
                    if (key.size() <= root.size() || key[root.size()] != L'\0' ||
                        key.compare(0, root.size(), root) != 0)
                        continue;
                    // Insert intermediate directories even when they have no direct hash rows.
                    for (CStringW parent = DirectoryOnly(path); !parent.IsEmpty(); parent = DirectoryOnly(parent))
                    {
                        auto parentKey = FolderKey(parent);
                        if (parentKey.size() <= root.size())
                            break;
                        directories.emplace(std::move(parentKey), parent);
                    }
                    break;
                }
            }

            std::map<std::wstring, int> numbers;
            for (const auto& entry : directories)
            {
                const CStringW shown = suppressUserProfile ? SuppressUserProfileName(entry.second) : entry.second;
                paths.push_back(shown);
                numbers.emplace(entry.first, static_cast<int>(paths.size()));
            }
            for (const auto& item : data)
            {
                const auto number = numbers.find(FolderKey(DirectoryOnly(item.pathname)));
                indicators.push_back(number == numbers.end() ? 0 : number->second);
            }
        }
    };

    std::string PdfDateNow()
    {
        SYSTEMTIME st={0}; ::GetSystemTime(&st);
        char b[64]; sprintf_s(b, "D:%04u%02u%02u%02u%02u%02uZ", st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
        return b;
    }

    const int HEADING_GAP = 2 * LINE_HEIGHT;
    const int SECTION_GAP = 2 * LINE_HEIGHT;

    struct ReportPage
    {
        std::string content;
        bool hasHashes;
    };

    struct ReportFlow
    {
        std::vector<ReportPage> pages;
        std::ostringstream content;
        int y = 369 - LINE_HEIGHT;
        bool hasHashes = false;

        void FinishPage()
        {
            pages.push_back({content.str(), hasHashes});
        }

        void NewPage()
        {
            FinishPage();
            content.str("");
            hasHashes = false;
            TextLine(content, "F2", 11, LEFT, 578, "CyoHash - Forensic Hash Report (continued)");
            y = CONTENT_TOP;
        }

        void RequireSpace(int height)
        {
            if (y - height < TABLE_BOTTOM)
                NewPage();
        }
    };

    std::string DisplayScanPath(const std::wstring& path, bool suppressUserProfile)
    {
        const CStringW name(path.c_str());
        return Narrow(suppressUserProfile ? SuppressUserProfileName(name) : name);
    }

    using ScanField = std::pair<std::string, std::string>;

    std::vector<ScanField> ScanFields(const folders::Summary& scan, const folders::Options& options,
        bool mixedScope = false)
    {
        const auto number = [](unsigned long long value) { return std::to_string(value); };
        std::string included;
        if (options.hidden) included += "hidden, ";
        if (options.system) included += "system, ";
        if (options.emptyFiles) included += "zero-byte, ";
        if (included.empty())
            included = "None";
        else
            included.resize(included.size() - 2);
        return {
            {"Started:", Narrow(FormatLocal(scan.start))},
            {"Ended:", Narrow(FormatLocal(scan.end))},
            {"Scope:", mixedScope ? "Varies by scan" : options.recursive ? "Recursive" : "Top level only"},
            {"Included:", included},
            {"Directories:", number(scan.directories) + " scanned / " + number(scan.emptyDirectories) + " empty"},
            {"Files:", number(scan.files) + " found / " + number(scan.processedFiles) +
                " processed / " + number(scan.files - scan.processedFiles) + " exceptions"},
            {"Exceptions:", number(scan.skipped) + " skipped / " + number(scan.failed) +
                " failed / " + number(scan.warnings) + " warnings"}
        };
    }

    void DrawScanSummary(std::ostringstream& content, const ScanSummaries& scans)
    {
        folders::Summary totals;
        totals.start = scans.front()->start;
        totals.end = scans.front()->end;
        const bool recursive = scans.front()->options.recursive;
        auto options = scans.front()->options;
        bool mixedScope = false;
        for (const auto& scan : scans)
        {
            if (CompareFileTime(&scan->start, &totals.start) < 0)
                totals.start = scan->start;
            if (CompareFileTime(&scan->end, &totals.end) > 0)
                totals.end = scan->end;
            totals.directories += scan->directories;
            totals.emptyDirectories += scan->emptyDirectories;
            totals.files += scan->files;
            totals.processedFiles += scan->processedFiles;
            totals.skipped += scan->skipped;
            totals.failed += scan->failed;
            totals.warnings += scan->warnings;
            mixedScope |= recursive != scan->options.recursive;
            options.hidden |= scan->options.hidden;
            options.system |= scan->options.system;
            options.emptyFiles |= scan->options.emptyFiles;
        }
        const int column = 420;
        TextLine(content, "F2", 13, column, 531, "FOLDER SCAN SUMMARY");
        int y = 513;
        auto fields = ScanFields(totals, options, mixedScope);
        if (scans.size() > 1)
            fields.insert(fields.begin(), {"Scans:", std::to_string(scans.size())});
        for (const auto& field : fields)
        {
            TextLine(content, "F2", 9, column, y, field.first);
            DrawFieldValue(content, column + 96, y, RIGHT - column - 96, field.second);
            y -= 18;
        }
    }

    void DrawReportMetadata( std::ostringstream& content, const std::vector<ForensicHashReportData>& data, const FILETIME& generated,
        const ForensicHashReportData& metadata, const ScanSummaries& scans )
    {
        TextLine(content, "F2", 17, LEFT, 574, "CyoHash - Forensic Hash Report");
        TextLine(content, "F1", 8, LEFT, 559, "CyoHash v2.7.0");
        DrawLine(content, LEFT, 551, RIGHT, 551);

        TextLine(content, "F2", 13, LEFT, 531, "CASE DETAILS");
        TextLine(content, "F2", 9, LEFT, 513, "Case Number/Name:");
        TextLine(content, "F1", 9, 132, 513, Narrow(metadata.caseName));
        TextLine(content, "F2", 9, LEFT, 495, "Examiner:");
        TextLine(content, "F1", 9, 132, 495, Narrow(metadata.examiner));
        TextLine(content, "F2", 9, LEFT, 477, "Evidence/Item:");
        TextLine(content, "F1", 9, 132, 477, metadata.evidenceItem.IsEmpty() ? "N/A" : Narrow(metadata.evidenceItem));

        FILETIME hashStart = {}, hashEnd = {};
        if (!data.empty())
            HashingTimes(data, hashStart, hashEnd);
        TextLine(content, "F2", 9, LEFT, 459, "Hash Start Time:");
        TextLine(content, "F1", 9, 132, 459, data.empty() ? "N/A" : Narrow(FormatLocal(hashStart)));
        TextLine(content, "F2", 9, LEFT, 441, "Hash End Time:");
        TextLine(content, "F1", 9, 132, 441, data.empty() ? "N/A" : Narrow(FormatLocal(hashEnd)));
        TextLine(content, "F2", 9, LEFT, 423, "Report Generated:");
        TextLine(content, "F1", 9, 132, 423, Narrow(FormatLocal(generated)));
        TextLine(content, "F2", 9, LEFT, 405, "Results:");
        TextLine(content, "F1", 9, 132, 405, std::to_string(data.size()));
        if (!scans.empty())
            DrawScanSummary(content, scans);

    }

    void DrawFilePaths(ReportFlow& report, const SourcePaths& sources)
    {
        const auto heading = [&]
        {
            TextLine(report.content, "F2", 13, LEFT, report.y, "FILE PATHS");
            report.y -= HEADING_GAP;
        };
        heading();
        if (sources.paths.empty())
        {
            TextLine(report.content, "F1", 8, LEFT, report.y, "No file paths.");
            report.y -= 11;
        }

        for (size_t i = 0; i < sources.paths.size(); ++i)
        {
            const auto label = "Path " + std::to_string(i + 1) + ":";
            bool showLabel = true;
            for (const auto& line : Wrap(Narrow(sources.paths[i]), 103))
            {
                if (report.y < TABLE_BOTTOM)
                {
                    report.NewPage();
                    heading();
                    showLabel = true;
                }
                if (showLabel)
                    TextLine(report.content, "F2", 8, LEFT, report.y, label);
                TextLine(report.content, "F1", 8, 82, report.y, line);
                showLabel = false;
                report.y -= 11;
            }
        }
        report.y -= SECTION_GAP;
    }

    std::vector<ScanField> IndividualScanFields(const folders::Summary& scan, bool suppressUserProfile)
    {
        auto fields = ScanFields(scan, scan.options);
        std::vector<ScanField> roots;
        for (const auto& root : scan.roots)
            roots.emplace_back(roots.empty() ? "Root:" : "", DisplayScanPath(root, suppressUserProfile));
        fields.insert(fields.begin() + 4, roots.begin(), roots.end());
        return fields;
    }

    void DrawScanResults(ReportFlow& report, const ScanSummaries& scans, bool suppressUserProfile)
    {
        if (scans.size() < 2)
            return;

        report.y -= LINE_HEIGHT;
        const int FIELD_SPACING = 18;
        for (size_t first = 0; first < scans.size(); first += 2)
        {
            const auto left = IndividualScanFields(*scans[first], suppressUserProfile);
            const auto right = first + 1 < scans.size()
                ? IndividualScanFields(*scans[first + 1], suppressUserProfile) : std::vector<ScanField>();
            const auto lines = (std::max)(left.size(), right.size());
            for (size_t offset = 0; offset < lines;)
            {
                report.RequireSpace(HEADING_GAP + 2 * FIELD_SPACING);
                const auto capacity = static_cast<size_t>(
                    (report.y - HEADING_GAP - TABLE_BOTTOM) / FIELD_SPACING + 1);
                const auto count = (std::min)(lines - offset, capacity);
                const auto draw = [&](const std::vector<ScanField>& fields, int column, int edge, size_t scanNumber)
                {
                    if (offset >= fields.size())
                        return;
                    TextLine(report.content, "F2", 13, column, report.y, "FOLDER SCAN " + std::to_string(scanNumber) +
                        (offset ? " (continued)" : ""));
                    for (size_t i = 0; i < count && offset + i < fields.size(); ++i)
                    {
                        const auto& field = fields[offset + i];
                        const int baseline = report.y - HEADING_GAP - static_cast<int>(i) * FIELD_SPACING;
                        if (!field.first.empty())
                            TextLine(report.content, "F2", 9, column, baseline, field.first);
                        DrawFieldValue(report.content, column + 96, baseline, edge - column - 96, field.second);
                    }
                };
                draw(left, LEFT, 410, first + 1);
                draw(right, 420, RIGHT, first + 2);
                offset += count;
                report.y -= HEADING_GAP + static_cast<int>(count) * FIELD_SPACING + SECTION_GAP;
                if (offset < lines)
                    report.NewPage();
            }
        }
    }

    void DrawHashes(ReportFlow& report, const std::vector<ForensicHashReportData>& data,
        const std::vector<int>& matchGroups, const SourcePaths& sources)
    {
        if (data.empty())
            return;

        const int headingHeight = HEADING_GAP + TABLE_HEADER_HEIGHT;
        if (report.pages.empty())
        {
            int spaceForRows = report.y - TABLE_BOTTOM - headingHeight;
            for (const auto& item : data)
            {
                spaceForRows -= RowHeight(item);
                if (spaceForRows < 0)
                {
                    report.NewPage();
                    break;
                }
            }
        }
        report.RequireSpace(headingHeight + RowHeight(data.front()));
        TextLine(report.content, "F2", 13, LEFT, report.y, "FILE HASHES");
        report.y -= HEADING_GAP;

        bool needsHeader = true;
        for (size_t i = 0; i < data.size(); ++i)
        {
            const int height = RowHeight(data[i]);
            if (report.y - height - (needsHeader ? TABLE_HEADER_HEIGHT : 0) < TABLE_BOTTOM)
            {
                report.NewPage();
                needsHeader = true;
            }
            if (needsHeader)
            {
                DrawTableHeader(report.content, report.y);
                report.y -= TABLE_HEADER_HEIGHT;
                needsHeader = false;
            }
            report.hasHashes = true;
            DrawRow(report.content, report.y, height, data[i], matchGroups[i], sources.indicators[i]);
            report.y -= height;
        }
        report.y -= SECTION_GAP;
    }

    const int COL_ISSUE_REASON = 480;
    const int ISSUE_ROW_PADDING = 8;

    void DrawIssueGrid(std::ostringstream& content, int top, int bottom)
    {
        DrawLine(content, LEFT, top, RIGHT, top);
        DrawLine(content, LEFT, bottom, RIGHT, bottom);
        for (int column : {LEFT, COL_ISSUE_REASON, RIGHT})
            DrawLine(content, column, top, column, bottom);
    }

    struct IssueRow
    {
        std::vector<std::string> paths, reasons;

        size_t Lines() const { return (std::max)(paths.size(), reasons.size()); }
        size_t Height() const { return ISSUE_ROW_PADDING + Lines() * LINE_HEIGHT; }
    };

    void DrawExceptions(ReportFlow& report, const ScanSummaries& scans, bool suppressUserProfile)
    {
        const int SECTION_TITLE_HEIGHT = HEADING_GAP;
        const int SCAN_TITLE_HEIGHT = HEADING_GAP;
        const int HEADER_HEIGHT = SCAN_TITLE_HEIGHT + TABLE_HEADER_HEIGHT;
        const int PAGE_BODY_HEIGHT = CONTENT_TOP - TABLE_BOTTOM;
        for (bool skipped : {false, true})
        {
            bool sectionStarted = false;
            for (size_t index = 0; index < scans.size(); ++index)
            {
                std::vector<IssueRow> rows;
                size_t totalHeight = 0;
                for (const auto& issue : scans[index]->issues)
                {
                    if (issue.skipped != skipped)
                        continue;
                    std::string status = Narrow(CStringW(issue.status.c_str()));
                    if (issue.code)
                        status += " (" + std::to_string(issue.code) + ")";
                    rows.push_back({Wrap(DisplayScanPath(issue.path, suppressUserProfile), 88), Wrap(status, 40)});
                    totalHeight += rows.back().Height();
                }
                if (rows.empty())
                    continue;

                const int firstHeaderHeight = HEADER_HEIGHT + (sectionStarted ? 0 : SECTION_TITLE_HEIGHT);
                if (totalHeight <= static_cast<size_t>(PAGE_BODY_HEIGHT - firstHeaderHeight))
                    report.RequireSpace(firstHeaderHeight + static_cast<int>(totalHeight));
                else
                    report.RequireSpace(firstHeaderHeight + static_cast<int>((std::min)(rows.front().Height(),
                        static_cast<size_t>(PAGE_BODY_HEIGHT - firstHeaderHeight))));

                const auto header = [&](bool continued)
                {
                    if (!sectionStarted)
                    {
                        TextLine(report.content, "F2", 13, LEFT, report.y,
                            skipped ? "Skipped Files and Folders" : "Folder Scan Errors and Warnings");
                        report.y -= SECTION_TITLE_HEIGHT;
                        sectionStarted = true;
                    }
                    TextLine(report.content, "F2", 13, LEFT, report.y,
                        "Folder Scan " + std::to_string(index + 1) + (continued ? " (continued)" : ""));
                    report.y -= SCAN_TITLE_HEIGHT;
                    const int bottom = report.y - TABLE_HEADER_HEIGHT;
                    report.content << "0.94 g " << LEFT << " " << bottom << " " << (RIGHT - LEFT)
                        << " " << TABLE_HEADER_HEIGHT << " re f 0 g\n";
                    DrawIssueGrid(report.content, report.y, bottom);
                    TextLine(report.content, "F2", 9, LEFT + 6, bottom + 8, "Path");
                    TextLine(report.content, "F2", 9, COL_ISSUE_REASON + 6, bottom + 8,
                        skipped ? "Reason" : "Status / Windows error");
                    report.y = bottom;
                };
                const auto continueTable = [&]
                {
                    report.NewPage();
                    header(true);
                };
                header(false);
                for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex)
                {
                    const auto& row = rows[rowIndex];
                    // The first header already reserves room for its first row.
                    // A row longer than a page's available space must continue.
                    if (rowIndex != 0 && row.Height() > static_cast<size_t>(report.y - TABLE_BOTTOM) &&
                        row.Height() <= static_cast<size_t>(PAGE_BODY_HEIGHT - HEADER_HEIGHT))
                        continueTable();

                    for (size_t offset = 0; offset < row.Lines();)
                    {
                        if (report.y - ISSUE_ROW_PADDING - LINE_HEIGHT < TABLE_BOTTOM)
                            continueTable();
                        const auto capacity = static_cast<size_t>(
                            (report.y - TABLE_BOTTOM - ISSUE_ROW_PADDING) / LINE_HEIGHT);
                        const auto count = (std::min)(row.Lines() - offset, capacity);
                        const int bottom = report.y - ISSUE_ROW_PADDING - static_cast<int>(count) * LINE_HEIGHT;
                        DrawIssueGrid(report.content, report.y, bottom);
                        for (size_t i = 0; i < count; ++i)
                        {
                            const auto line = offset + i;
                            const int baseline = report.y - 13 - static_cast<int>(i) * LINE_HEIGHT;
                            if (line < row.paths.size())
                                TextLine(report.content, "F3", 8, LEFT + 6, baseline, row.paths[line]);
                            if (line < row.reasons.size())
                                TextLine(report.content, "F1", 8, COL_ISSUE_REASON + 6, baseline, row.reasons[line]);
                        }
                        offset += count;
                        report.y = bottom;
                    }
                }
                report.y -= SECTION_GAP;
            }
        }
    }
}

bool pdfreport::SaveForensicHashReport( LPCWSTR pathname, const ForensicHashReportData& data, CStringW& error )
{
    std::vector<ForensicHashReportData> items;
    items.push_back(data);
    return SaveForensicHashReportBatch(pathname, items, error);
}

bool pdfreport::SaveForensicHashReportBatch(LPCWSTR pathname, const std::vector<ForensicHashReportData>& data,
    CStringW& error, const std::vector<std::shared_ptr<folders::Summary>>& scans,
    const CStringW& caseName, const CStringW& examiner, const CStringW& evidenceItem, bool suppressUserProfile)
{
    try
    {
        if (data.empty() && scans.empty())
        {
            error = L"No completed hash results were supplied for the PDF report.";
            return false;
        }

        FILETIME generated; ::GetSystemTimeAsFileTime(&generated);
        const std::vector<int> matchGroups = BuildMatchGroups(data);
        ForensicHashReportData metadata{};
        if (!data.empty())
            metadata = data.front();
        else
        {
            metadata.caseName = caseName;
            metadata.examiner = examiner;
            metadata.evidenceItem = evidenceItem;
            metadata.suppressUserProfile = suppressUserProfile;
        }
        const SourcePaths sources(data, scans, metadata.suppressUserProfile);
        ReportFlow report;
        DrawReportMetadata(report.content, data, generated, metadata, scans);
        DrawFilePaths(report, sources);
        DrawScanResults(report, scans, metadata.suppressUserProfile);
        DrawHashes(report, data, matchGroups, sources);
        DrawExceptions(report, scans, metadata.suppressUserProfile);
        report.FinishPage();
        const int count = static_cast<int>(report.pages.size());
        const int firstPageObj = 3;
        const int firstContentObj = firstPageObj + count;
        const int font1Obj = firstContentObj + count;
        const int font2Obj = font1Obj + 1;
        const int font3Obj = font2Obj + 1;
        const int infoObj = font3Obj + 1;
        const int objectCount = infoObj;

        std::vector<std::string> obj(objectCount + 1);
        obj[1] = "<< /Type /Catalog /Pages 2 0 R >>";

        std::ostringstream kids;
        kids << "<< /Type /Pages /Kids [";
        for (int i = 0; i < count; ++i)
            kids << (firstPageObj + i) << " 0 R ";
        kids << "] /Count " << count << " >>";
        obj[2] = kids.str();

        for (int i = 0; i < count; ++i)
        {
            const int pageObj = firstPageObj + i;
            const int contentObj = firstContentObj + i;
            std::ostringstream page;
            page << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " << PAGE_WIDTH << " " << PAGE_HEIGHT << "] /Resources << /Font << "
                 << "/F1 " << font1Obj << " 0 R /F2 " << font2Obj << " 0 R /F3 " << font3Obj
                 << " 0 R >> >> /Contents " << contentObj << " 0 R >>";
            obj[pageObj] = page.str();

            const auto& body = report.pages[i];
            std::ostringstream footer;
            if (body.hasHashes)
                TextLine(footer, "F1", 7, LEFT, FOOTER_Y,
                    "Like-colored highlights indicate matching hash values within the same algorithm.");
            TextLine(footer, "F1", 8, 685, FOOTER_Y,
                "Page " + std::to_string(i + 1) + " of " + std::to_string(count));
            const std::string stream = body.content + footer.str();
            std::ostringstream contentObjText;
            contentObjText << "<< /Length " << stream.size() << " >>\nstream\n" << stream << "endstream";
            obj[contentObj] = contentObjText.str();
        }

        obj[font1Obj] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
        obj[font2Obj] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >>";
        obj[font3Obj] = "<< /Type /Font /Subtype /Type1 /BaseFont /Courier >>";
        obj[infoObj] = std::string("<< /Title (CyoHash Forensic Hash Report) /Creator (CyoHash v2.7.0) /CreationDate (") + PdfDateNow() + ") >>";

        std::ofstream file(pathname, std::ios::binary | std::ios::trunc);
        if (!file) { error=L"Unable to create the PDF file."; return false; }
        file << "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
        std::vector<std::streamoff> offsets(objectCount + 1);
        for (int i = 1; i <= objectCount; ++i)
        {
            offsets[i] = file.tellp();
            file << i << " 0 obj\n" << obj[i] << "\nendobj\n";
        }
        std::streamoff xref=file.tellp();
        file << "xref\n0 " << (objectCount + 1) << "\n0000000000 65535 f \n";
        for (int i = 1; i <= objectCount; ++i)
            file << std::setw(10) << std::setfill('0') << (long long)offsets[i] << " 00000 n \n";
        file << "trailer\n<< /Size " << (objectCount + 1) << " /Root 1 0 R /Info " << infoObj << " 0 R >>\nstartxref\n"
             << (long long)xref << "\n%%EOF\n";
        file.close();
        if (!file) { error=L"An error occurred while writing the PDF file."; return false; }
        return true;
    }
    catch (const std::exception& ex)
    {
        CA2W msg(ex.what()); error=msg; return false;
    }
}
