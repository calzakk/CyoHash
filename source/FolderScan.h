#pragma once

#include <functional>

namespace folders
{
    struct Options
    {
        bool recursive = false;
        bool hidden = true;
        bool system = true;
        bool emptyFiles = true;
    };

    struct Issue
    {
        std::wstring path, status;
        DWORD code;
        bool skipped = false;
    };

    struct Summary
    {
        std::vector<std::wstring> roots;
        std::wstring algorithm;
        Options options;
        FILETIME start = {}, end = {};
        unsigned long long directories = 0, emptyDirectories = 0, files = 0;
        unsigned long long finishedFiles = 0, processedFiles = 0;
        unsigned long long successful = 0, bytes = 0, bytesRead = 0, skipped = 0, failed = 0, warnings = 0;
        bool cancelled = false, interrupted = false;
        std::vector<Issue> issues;
    };

    struct FileResult
    {
        std::wstring path, hash, algorithmName;
        bool splitHash = false;
        unsigned long long bytes = 0;
        FILETIME start = {}, end = {};
    };

    std::wstring ExtendedPath(const std::wstring& path);
    void Scan(Summary& summary, const std::function<bool()>& proceed,
        const std::function<void(FileResult&&)>& result,
        const std::function<void(const Summary&, unsigned long long)>& progress);
}
