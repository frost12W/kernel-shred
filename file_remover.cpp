// FILE REMOVER: PERMANENT RECURSIVE DELETION WITHOUT THE RECYCLE BIN
#include "file_remover.h"

#include <windows.h>

#include "ownership.h"

namespace kshred::file_remover {
namespace {

constexpr int kMaxDepth = 64;

void add_failure(Result& result, const std::wstring& path, const wchar_t* operation) {
    const DWORD error = GetLastError();
    result.failures.push_back({path, std::wstring(operation) + L" (err " +
                                        std::to_wstring(error) + L")"});
}

bool posix_delete(const std::wstring& full_path, bool is_directory) {
    const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS |
                        (is_directory ? FILE_FLAG_OPEN_REPARSE_POINT : 0);
    HANDLE handle = CreateFileW(full_path.c_str(), DELETE | SYNCHRONIZE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, flags, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    FILE_DISPOSITION_INFO_EX info{};
    info.Flags = FILE_DISPOSITION_FLAG_DELETE |
                 FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                 FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE;
    const BOOL ok = SetFileInformationByHandle(handle, FileDispositionInfoEx, &info, sizeof(info));
    CloseHandle(handle);
    return ok != FALSE;
}

bool delete_entry(const std::wstring& full_path, bool is_directory) {
    DWORD attributes = GetFileAttributesW(full_path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if ((attributes & FILE_ATTRIBUTE_READONLY) != 0) {
        SetFileAttributesW(full_path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
        attributes = GetFileAttributesW(full_path.c_str());
    }

    if (is_directory) {
        if (RemoveDirectoryW(full_path.c_str())) {
            return true;
        }
        return posix_delete(full_path, true);
    }

    if (DeleteFileW(full_path.c_str())) {
        return true;
    }
    return posix_delete(full_path, false);
}

}  // namespace

bool remove(const std::wstring& full_path, Result& result, bool take_ownership, int depth) {
    if (depth > kMaxDepth) {
        add_failure(result, full_path, L"recursion limit");
        return false;
    }

    const DWORD attributes = GetFileAttributesW(full_path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;
    }

    const bool is_reparse_point = (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    const bool is_directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && !is_reparse_point;
    bool ok = true;
    bool ownership_applied = false;

    auto ensure_ownership = [&]() {
        if (!take_ownership || ownership_applied) {
            return ownership_applied;
        }
        if (kshred::ownership::take(full_path, is_directory)) {
            ownership_applied = true;
            ++result.ownership_taken;
        }
        return ownership_applied;
    };

    if (is_directory) {
        WIN32_FIND_DATAW entry{};
        HANDLE search = FindFirstFileW((full_path + L"\\*").c_str(), &entry);
        DWORD enumerate_error = search == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        if (search == INVALID_HANDLE_VALUE && ensure_ownership()) {
            search = FindFirstFileW((full_path + L"\\*").c_str(), &entry);
            enumerate_error = search == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        }
        if (search == INVALID_HANDLE_VALUE) {
            SetLastError(enumerate_error);
            add_failure(result, full_path, L"enumerate");
            ok = false;
        } else {
            do {
                const std::wstring name = entry.cFileName;
                if (name == L"." || name == L"..") {
                    continue;
                }
                if (!remove(full_path + L"\\" + name, result, take_ownership, depth + 1)) {
                    ok = false;
                }
            } while (FindNextFileW(search, &entry));
            FindClose(search);
        }
    }

    bool deleted = delete_entry(full_path, is_directory);
    DWORD delete_error = deleted ? ERROR_SUCCESS : GetLastError();
    if (!deleted && ensure_ownership()) {
        deleted = delete_entry(full_path, is_directory);
        if (!deleted) {
            delete_error = GetLastError();
        }
    }

    if (!deleted) {
        SetLastError(delete_error);
        add_failure(result, full_path, is_directory ? L"remove directory" : L"delete file");
        ok = false;
    } else if (is_directory) {
        ++result.directories;
    } else {
        ++result.files;
    }

    return ok;
}

void retry_failures(Result& result, bool take_ownership) {
    std::vector<std::wstring> pending;
    pending.reserve(result.failures.size());
    for (const auto& failure : result.failures) {
        pending.push_back(failure.path);
    }
    result.failures.clear();
    for (const auto& path : pending) {
        remove(path, result, take_ownership);
    }
}

}  // namespace kshred::file_remover
