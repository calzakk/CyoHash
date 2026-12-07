#include "stdafx.h"
#include "FolderScan.h"
#include "Hasher.h"
#include "Utils.h"
#include <algorithm>

namespace folders
{
    std::wstring ExtendedPath(const std::wstring& path)
    {
        if (path.compare(0, 4, L"\\\\?\\") == 0)
            return path;
        const DWORD size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
        std::vector<wchar_t> full(size);
        const DWORD length = size ? GetFullPathNameW(path.c_str(), size, full.data(), nullptr) : 0;
        if (!length || length >= size)
            return path;
        if (full[0] == L'\\' && full[1] == L'\\')
            return L"\\\\?\\UNC\\" + std::wstring(full.data() + 2);
        return L"\\\\?\\" + std::wstring(full.data());
    }

    namespace
    {
        std::wstring Child(const std::wstring& parent, const wchar_t* name)
        {
            return parent + (parent.back() == L'\\' ? L"" : L"\\") + name;
        }

        unsigned long long Size(DWORD high, DWORD low)
        {
            return (static_cast<unsigned long long>(high) << 32) | low;
        }

        class ScanRun
        {
        public:
            Summary& summary;
            const std::function<bool()>& proceed;
            const std::function<void(FileResult&&)>& result;
            const std::function<void(const Summary&, unsigned long long)>& progress;
            std::vector<BYTE> buffer = std::vector<BYTE>(1024 * 1024);

            void Record(const std::wstring& path, const wchar_t* status, DWORD code, bool skip = false)
            {
                if (skip)
                    ++summary.skipped;
                else if (code)
                    ++summary.failed;
                else
                    ++summary.warnings;
                summary.issues.push_back({path, status, code, skip});
            }

            bool Skip(const std::wstring& path, DWORD attributes)
            {
                if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
                    Record(path, L"Skipped reparse point", 0, true);
                else if (!summary.options.hidden && (attributes & FILE_ATTRIBUTE_HIDDEN))
                    Record(path, L"Skipped hidden entry", 0, true);
                else if (!summary.options.system && (attributes & FILE_ATTRIBUTE_SYSTEM))
                    Record(path, L"Skipped system entry", 0, true);
                else
                    return false;
                return true;
            }

            bool Hash(const std::wstring& path, const std::wstring& nativePath, const WIN32_FIND_DATAW& entry)
            {
                FileResult file;
                file.path = path;
                GetSystemTimeAsFileTime(&file.start);
                HANDLE handle = CreateFileW(nativePath.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                    OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
                if (handle == INVALID_HANDLE_VALUE)
                {
                    Record(path, L"Open failed", GetLastError());
                    return true;
                }
                utils::AutoCloseHandle close(handle);
                BY_HANDLE_FILE_INFORMATION before = {}, after = {};
                if (!GetFileInformationByHandle(handle, &before))
                {
                    Record(path, L"Initial metadata failed", GetLastError());
                    return true;
                }
                if (Skip(path, before.dwFileAttributes))
                    return true;
                if (!summary.options.emptyFiles && Size(before.nFileSizeHigh, before.nFileSizeLow) == 0)
                {
                    Record(path, L"Skipped zero-byte file", 0, true);
                    return true;
                }

                bool modified = false;
                try
                {
                    auto hasher = CreateHasher(summary.algorithm.c_str());
                    hasher->Init();
                    // Bound the read to the initial length even if another process keeps appending.
                    const auto initialSize = Size(before.nFileSizeHigh, before.nFileSizeLow);
                    while (file.bytes < initialSize)
                    {
                        if (!proceed())
                            return false;
                        const DWORD requested = static_cast<DWORD>(
                            (std::min)(initialSize - file.bytes, static_cast<unsigned long long>(buffer.size())));
                        DWORD count = 0;
                        if (!ReadFile(handle, buffer.data(), requested, &count, nullptr))
                        {
                            Record(path, L"Read failed", GetLastError());
                            return true;
                        }
                        if (count == 0)
                            break;
                        hasher->HashBlock(buffer.data(), count);
                        file.bytes += count;
                        summary.bytesRead += count;
                        progress(summary, file.bytes);
                    }
                    if (!proceed())
                        return false;
                    if (!GetFileInformationByHandle(handle, &after))
                    {
                        Record(path, L"Final metadata failed", GetLastError());
                        return true;
                    }
                    modified = file.bytes != initialSize ||
                        initialSize != Size(entry.nFileSizeHigh, entry.nFileSizeLow) ||
                        initialSize != Size(after.nFileSizeHigh, after.nFileSizeLow) ||
                        CompareFileTime(&entry.ftLastWriteTime, &before.ftLastWriteTime) ||
                        CompareFileTime(&before.ftLastWriteTime, &after.ftLastWriteTime);
                    hasher->Stop();
                    file.hash = static_cast<LPCWSTR>(CA2W(hasher->GetHash()));
                    file.algorithmName = hasher->GetName();
                    file.splitHash = hasher->GetAlgorithm() == sha384hash || hasher->GetAlgorithm() == sha512hash;
                }
                catch (const std::exception&)
                {
                    Record(path, L"Hash calculation failed", ERROR_GEN_FAILURE);
                    return true;
                }

                GetSystemTimeAsFileTime(&file.end);
                if (modified)
                    Record(path, L"Warning: file changed during scan; hash covers bytes read", 0);
                else
                    ++summary.processedFiles;
                ++summary.successful;
                summary.bytes += file.bytes;
                result(std::move(file));
                return true;
            }

            struct Directory
            {
                std::wstring path, nativePath;
                HANDLE directory = INVALID_HANDLE_VALUE;
                HANDLE search = INVALID_HANDLE_VALUE;
                WIN32_FIND_DATAW entry = {};
                bool first = true, empty = true;

                Directory(const std::wstring& name, const std::wstring& nativeName)
                    : path(name), nativePath(nativeName) {}
                ~Directory()
                {
                    if (search != INVALID_HANDLE_VALUE)
                        FindClose(search);
                    if (directory != INVALID_HANDLE_VALUE)
                        CloseHandle(directory);
                }
            };

            bool OpenDirectory(Directory& frame)
            {
                const auto& extended = frame.nativePath;
                const DWORD attributes = GetFileAttributesW(extended.c_str());
                if (attributes == INVALID_FILE_ATTRIBUTES)
                {
                    Record(frame.path, L"Directory attributes failed", GetLastError());
                    return false;
                }
                if (Skip(frame.path, attributes))
                    return false;
                // Pin the opened directory while visiting children, and inspect
                // reparse attributes on the handle before enumerating its path.
                frame.directory = CreateFileW(extended.c_str(), FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                if (frame.directory == INVALID_HANDLE_VALUE)
                {
                    Record(frame.path, L"Directory open failed", GetLastError());
                    return false;
                }
                BY_HANDLE_FILE_INFORMATION info = {};
                if (!GetFileInformationByHandle(frame.directory, &info))
                {
                    Record(frame.path, L"Directory metadata failed", GetLastError());
                    return false;
                }
                if (Skip(frame.path, info.dwFileAttributes))
                    return false;
                if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                {
                    Record(frame.path, L"Expected a directory", ERROR_DIRECTORY);
                    return false;
                }
                frame.search = FindFirstFileW(Child(extended, L"*").c_str(), &frame.entry);
                if (frame.search != INVALID_HANDLE_VALUE)
                {
                    ++summary.directories;
                    return true;
                }

                const DWORD error = GetLastError();
                if (error == ERROR_FILE_NOT_FOUND)
                {
                    ++summary.directories;
                    ++summary.emptyDirectories;
                }
                else
                    Record(frame.path, L"Enumeration failed", error);
                return false;
            }

            void Walk(const std::wstring& path)
            {
                std::vector<std::unique_ptr<Directory>> stack;
                const auto enter = [&](const std::wstring& folder, const std::wstring& nativeFolder)
                {
                    auto frame = std::make_unique<Directory>(folder, nativeFolder);
                    if (OpenDirectory(*frame))
                        stack.push_back(std::move(frame));
                };
                enter(path, ExtendedPath(path));

                while (!stack.empty() && proceed())
                {
                    auto& directory = *stack.back();
                    auto& entry = directory.entry;
                    if (!directory.first && !FindNextFileW(directory.search, &entry))
                    {
                        const DWORD error = GetLastError();
                        if (error != ERROR_NO_MORE_FILES)
                            Record(directory.path, L"Enumeration interrupted", error);
                        else if (directory.empty)
                            ++summary.emptyDirectories;
                        stack.pop_back();
                        continue;
                    }
                    directory.first = false;
                    if (wcscmp(entry.cFileName, L".") == 0 || wcscmp(entry.cFileName, L"..") == 0)
                        continue;

                    directory.empty = false;
                    const auto child = Child(directory.path, entry.cFileName);
                    const auto nativeChild = Child(directory.nativePath, entry.cFileName);
                    const auto attributes = entry.dwFileAttributes;
                    if (attributes & FILE_ATTRIBUTE_DIRECTORY)
                    {
                        if (!Skip(child, attributes))
                        {
                            if (summary.options.recursive)
                                enter(child, nativeChild);
                            else
                                Record(child, L"Skipped subfolder: recursion disabled", 0, true);
                        }
                    }
                    else
                    {
                        ++summary.files;
                        if (!Skip(child, attributes) && !Hash(child, nativeChild, entry))
                        {
                            Record(child, L"Skipped file: scan cancelled before hashing finished", 0, true);
                            ++summary.finishedFiles;
                            return;
                        }
                        ++summary.finishedFiles;
                    }
                    progress(summary, 0);
                }
            }
        };
    }

    void Scan(Summary& summary, const std::function<bool()>& proceed,
        const std::function<void(FileResult&&)>& result,
        const std::function<void(const Summary&, unsigned long long)>& progress)
    {
        GetSystemTimeAsFileTime(&summary.start);
        ScanRun run{summary, proceed, result, progress};
        for (const auto& root : summary.roots)
        {
            if (!proceed())
                break;
            run.Walk(root);
            progress(summary, 0);
        }
        summary.cancelled = !proceed();
        GetSystemTimeAsFileTime(&summary.end);
    }
}
