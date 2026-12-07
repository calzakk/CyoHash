#include "stdafx.h"
#include "CyoHashDlg2.h"

namespace
{
    const wchar_t* const Algorithms[] = {
        L"MD5", L"SHA1", L"SHA1-base32", L"SHA256", L"SHA384", L"SHA512", L"CRC32"
    };

    class FolderOptionsDialog : public CDialogImpl<FolderOptionsDialog>
    {
    public:
        enum { IDD = IDD_FOLDER_OPTIONS };
        folders::Options options;
        CStringW algorithm;

        BEGIN_MSG_MAP(FolderOptionsDialog)
            MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
            COMMAND_ID_HANDLER(IDOK, OnClose)
            COMMAND_ID_HANDLER(IDCANCEL, OnClose)
        END_MSG_MAP()

        LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
        {
            const HWND combo = GetDlgItem(IDC_ALGORITHM);
            int selection = 3;
            for (int i = 0; i < ARRAYSIZE(Algorithms); ++i)
            {
                ::SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Algorithms[i]));
                if (algorithm.CompareNoCase(Algorithms[i]) == 0)
                    selection = i;
            }
            ::SendMessageW(combo, CB_SETCURSEL, selection, 0);
            CheckDlgButton(IDC_FOLDER_RECURSIVE, options.recursive ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(IDC_FOLDER_HIDDEN, BST_CHECKED);
            CheckDlgButton(IDC_FOLDER_SYSTEM, BST_CHECKED);
            CheckDlgButton(IDC_FOLDER_EMPTY, BST_CHECKED);
            CenterWindow();
            return TRUE;
        }

        LRESULT OnClose(WORD, WORD id, HWND, BOOL&)
        {
            if (id == IDOK)
            {
                const auto selection = GetDlgItem(IDC_ALGORITHM).SendMessage(CB_GETCURSEL);
                if (selection == CB_ERR)
                    return 0;
                algorithm = Algorithms[selection];
                options.recursive = IsDlgButtonChecked(IDC_FOLDER_RECURSIVE) == BST_CHECKED;
                options.hidden = IsDlgButtonChecked(IDC_FOLDER_HIDDEN) == BST_CHECKED;
                options.system = IsDlgButtonChecked(IDC_FOLDER_SYSTEM) == BST_CHECKED;
                options.emptyFiles = IsDlgButtonChecked(IDC_FOLDER_EMPTY) == BST_CHECKED;
            }
            EndDialog(id);
            return 0;
        }
    };

    class FolderDetailsDialog : public CDialogImpl<FolderDetailsDialog>
    {
    public:
        enum { IDD = IDD_FOLDER_DETAILS };
        const folders::Summary& scan;

        explicit FolderDetailsDialog(const folders::Summary& summary) : scan(summary) {}

        BEGIN_MSG_MAP(FolderDetailsDialog)
            MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
            COMMAND_ID_HANDLER(IDOK, OnClose)
            COMMAND_ID_HANDLER(IDCANCEL, OnClose)
        END_MSG_MAP()

        LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
        {
            std::wostringstream details;
            details << L"Skipped entries: " << scan.skipped << L"   Errors: " << scan.failed
                << L"   Warnings: " << scan.warnings << L"\r\n\r\n";
            if (scan.issues.empty())
                details << L"No skipped entries, errors, or warnings were recorded.";
            for (const auto& issue : scan.issues)
            {
                details << issue.status;
                if (issue.code)
                    details << L" (Windows error " << issue.code << L")";
                details << L"\r\n" << issue.path << L"\r\n\r\n";
            }
            CWindow entries = GetDlgItem(IDC_FOLDER_ISSUES);
            entries.SendMessage(EM_SETLIMITTEXT, 0x7ffffffe);
            entries.SetWindowText(details.str().c_str());
            CenterWindow();
            return TRUE;
        }

        LRESULT OnClose(WORD, WORD id, HWND, BOOL&)
        {
            EndDialog(id);
            return 0;
        }
    };

    CStringW ScanStatus(const folders::Summary& scan, LPCWSTR state)
    {
        CStringW status;
        status.Format(L"%s  |  Discovered: %llu  Completed: %llu  Remaining: %llu\n"
            L"Errors: %llu  Warnings: %llu  Skipped: %llu  Bytes: %llu",
            state, scan.files, scan.finishedFiles, scan.files - scan.finishedFiles,
            scan.failed, scan.warnings, scan.skipped, scan.bytesRead);
        return status;
    }
}

LRESULT CyoHashDlg2::OnMenuHashFolder(WORD, WORD, HWND, BOOL&)
{
    CComPtr<IFileOpenDialog> picker;
    DWORD options = 0;
    if (FAILED(picker.CoCreateInstance(CLSID_FileOpenDialog)) ||
        FAILED(picker->GetOptions(&options)) ||
        FAILED(picker->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT)))
    {
        MessageBox(L"Unable to open the folder picker.", L"CyoHash", MB_ICONERROR);
        return 0;
    }
    if (FAILED(picker->Show(m_hWnd)))
        return 0;
    CComPtr<IShellItemArray> items;
    DWORD count = 0;
    if (FAILED(picker->GetResults(&items)) || FAILED(items->GetCount(&count)))
        return 0;
    std::vector<std::wstring> roots;
    for (DWORD i = 0; i < count; ++i)
    {
        CComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            MessageBox(L"Unable to get a selected folder's path.", L"CyoHash", MB_ICONERROR);
            return 0;
        }
        roots.emplace_back(path);
        CoTaskMemFree(path);
    }
    if (!roots.empty())
        StartFolderScan(std::move(roots), L"SHA256", false);
    return 0;
}

bool CyoHashDlg2::StartFolderScan(std::vector<std::wstring> roots, LPCWSTR algorithm, bool recursive)
{
    if (m_scanWorker.joinable())
    {
        MessageBox(L"Finish or cancel the current folder scan before starting another.", L"CyoHash", MB_ICONINFORMATION);
        return false;
    }
    FolderOptionsDialog dialog;
    dialog.algorithm = algorithm;
    dialog.options.recursive = recursive;
    if (dialog.DoModal(m_hWnd) != IDOK || m_scanWorker.joinable())
        return false;

    auto scan = std::make_shared<folders::Summary>();
    scan->roots = std::move(roots);
    scan->algorithm = dialog.algorithm.GetString();
    scan->options = dialog.options;
    m_scanPaused = m_scanCancelled = m_scanDone = false;
    m_scanStatus = ScanStatus(*scan, L"Scanning");
    try
    {
        m_scanWorker = std::thread([this, scan]
        {
            const auto proceed = [this]
            {
                std::unique_lock<std::mutex> lock(m_scanMutex);
                m_scanChanged.wait(lock, [this] { return !m_scanPaused || m_scanCancelled; });
                return !m_scanCancelled;
            };
            const auto publish = [this](folders::FileResult&& file)
            {
                std::unique_lock<std::mutex> lock(m_scanMutex);
                // Only one result can be pending outside this fixed-size queue.
                m_scanChanged.wait(lock, [this] { return m_scanResults.size() < 64 || m_scanCancelled; });
                m_scanResults.push_back(std::move(file));
            };
            ULONGLONG lastUpdate = 0;
            const auto progress = [this, &lastUpdate](const folders::Summary& summary, unsigned long long)
            {
                const ULONGLONG now = GetTickCount64();
                if (now - lastUpdate < 100)
                    return;
                lastUpdate = now;
                std::lock_guard<std::mutex> lock(m_scanMutex);
                m_scanStatus = ScanStatus(summary, L"Scanning");
            };
            try
            {
                folders::Scan(*scan, proceed, publish, progress);
            }
            catch (const std::exception&)
            {
                scan->interrupted = true;
                ++scan->failed;
                scan->issues.push_back({L"", L"Scan stopped unexpectedly", ERROR_GEN_FAILURE});
                GetSystemTimeAsFileTime(&scan->end);
            }
            std::lock_guard<std::mutex> lock(m_scanMutex);
            m_scanDone = true;
            m_scanStatus = ScanStatus(*scan, scan->cancelled ? L"Cancelled" : scan->interrupted ? L"Scan interrupted" : L"Scan finished");
        });
    }
    catch (const std::system_error&)
    {
        MessageBox(L"Unable to start the folder scan.", L"CyoHash", MB_ICONERROR);
        return false;
    }
    m_scan = scan;
    m_scanDetailsButton.ShowWindow(SW_HIDE);
    m_scanPauseButton.SetWindowText(L"Pause");
    m_scanPauseButton.EnableWindow(TRUE);
    m_scanCancelButton.EnableWindow(TRUE);
    m_scanPauseButton.ShowWindow(SW_SHOW);
    m_scanCancelButton.ShowWindow(SW_SHOW);
    ResizeList();
    SetTimer(2, 100);
    UpdateFolderScan();
    return true;
}

void CyoHashDlg2::UpdateFolderScan()
{
    std::deque<folders::FileResult> results;
    CStringW status;
    bool done;
    {
        std::lock_guard<std::mutex> lock(m_scanMutex);
        results.swap(m_scanResults);
        status = m_scanStatus;
        done = m_scanDone;
        if (!done && m_scanCancelled)
            status = L"Cancelling scan...\n" + status;
        else if (!done && m_scanPaused)
            status = L"Paused\n" + status;
    }
    m_scanChanged.notify_all();
    m_scanLabel.SetWindowText(status);
    if (!results.empty())
    {
        m_listWnd.SetRedraw(FALSE);
        for (const auto& file : results)
        {
            const int key = m_nextKey++;
            HashData& row = m_hashData[key];
            row = HashData{};
            row.pathname = file.path.c_str();
            row.algorithm = m_scan->algorithm.c_str();
            row.algorithmLong = file.algorithmName.c_str();
            row.hash = file.hash.c_str();
            row.fileSize = file.bytes;
            row.hashStartedUtc = file.start;
            row.hashedUtc = file.end;
            row.splitHash = file.splitHash;
            row.completed = true;
            row.scan = m_scan;

            LVITEMW item = {};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = INT_MAX;
            item.pszText = const_cast<LPWSTR>(row.pathname.GetString());
            item.lParam = key;
            const int index = ListView_InsertItem(m_listWnd, &item);
            ListView_SetItemText(m_listWnd, index, 1, const_cast<LPWSTR>(row.algorithm.GetString()));
            ListView_SetItemText(m_listWnd, index, 2, const_cast<LPWSTR>(row.hash.GetString()));
        }
        m_listWnd.SetRedraw(TRUE);
        m_listWnd.Invalidate(FALSE);
    }
    if (done)
    {
        m_scanWorker.join();
        m_finishedScans.push_back(m_scan);
        if (m_sortBy != SortBy::Unsorted)
            SortList();
        KillTimer(2);
        m_scanPauseButton.ShowWindow(SW_HIDE);
        m_scanCancelButton.ShowWindow(SW_HIDE);
        m_scanDetailsButton.ShowWindow(SW_SHOW);
        SetTimer(1, 150);
    }
}

LRESULT CyoHashDlg2::OnFolderControl(WORD, WORD id, HWND, BOOL&)
{
    {
        std::lock_guard<std::mutex> lock(m_scanMutex);
        if (m_scanDone)
            return 0;
        if (id == IDC_FOLDER_CANCEL)
        {
            m_scanCancelled = true;
            m_scanPauseButton.EnableWindow(FALSE);
            m_scanCancelButton.EnableWindow(FALSE);
        }
        else
        {
            m_scanPaused = !m_scanPaused;
            m_scanPauseButton.SetWindowText(m_scanPaused ? L"Resume" : L"Pause");
        }
    }
    m_scanChanged.notify_all();
    return 0;
}

LRESULT CyoHashDlg2::OnFolderDetails(WORD, WORD, HWND, BOOL&)
{
    if (m_scan && !m_scanWorker.joinable())
    {
        const auto scan = m_scan;
        FolderDetailsDialog dialog(*scan);
        dialog.DoModal(m_hWnd);
    }
    return 0;
}

void CyoHashDlg2::StopFolderScan()
{
    {
        std::lock_guard<std::mutex> lock(m_scanMutex);
        m_scanCancelled = true;
    }
    m_scanChanged.notify_all();
    if (m_scanWorker.joinable())
        m_scanWorker.join();
}
