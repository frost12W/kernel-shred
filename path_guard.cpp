// PATH GUARD: VALIDATE AND CANONICALIZE TARGET PATHS BEFORE ANY DESTRUCTIVE ACTION
#include "path_guard.h"

#include <algorithm>
#include <cwctype>

#include <windows.h>

namespace kshred::path_guard {
namespace {

std::wstring trim_trailing_separators(std::wstring value) {
    while (value.size() > 3 && value.back() == L'\\') {
        value.pop_back();
    }
    return value;
}

std::wstring expand_environment(const std::wstring& input) {
    DWORD size = ExpandEnvironmentStringsW(input.c_str(), nullptr, 0);
    if (size == 0) {
        return input;
    }
    std::wstring result(size, L'\0');
    DWORD written = ExpandEnvironmentStringsW(input.c_str(), result.data(), size);
    if (written == 0 || written > size) {
        return input;
    }
    result.resize(written - 1);
    return result;
}

std::wstring absolute_path(const std::wstring& input) {
    DWORD size = GetFullPathNameW(input.c_str(), 0, nullptr, nullptr);
    if (size == 0) {
        return {};
    }
    std::wstring result(size, L'\0');
    DWORD written = GetFullPathNameW(input.c_str(), size, result.data(), nullptr);
    if (written == 0 || written > size) {
        return {};
    }
    result.resize(written);
    std::replace(result.begin(), result.end(), L'/', L'\\');
    return result;
}

std::wstring add_extended_prefix(const std::wstring& path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) {
        return path;
    }
    if (path.rfind(L"\\\\", 0) == 0) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    return L"\\\\?\\" + path;
}

bool resolve_final_path(const std::wstring& path, std::wstring& result) {
    HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    std::wstring buffer(MAX_PATH, L'\0');
    DWORD length = GetFinalPathNameByHandleW(handle, buffer.data(),
                                             static_cast<DWORD>(buffer.size()),
                                             FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (length > buffer.size()) {
        buffer.resize(length);
        length = GetFinalPathNameByHandleW(handle, buffer.data(),
                                           static_cast<DWORD>(buffer.size()),
                                           FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    }
    CloseHandle(handle);

    if (length == 0 || length > buffer.size()) {
        return false;
    }
    buffer.resize(length);
    result = buffer;
    return true;
}

}  // namespace

std::wstring lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(std::towlower(ch));
    });
    return value;
}

std::wstring strip_device_prefix(std::wstring value) {
    if (value.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        return L"\\\\" + value.substr(8);
    }
    if (value.rfind(L"\\\\?\\", 0) == 0) {
        return value.substr(4);
    }
    if (value.rfind(L"\\\\.\\", 0) == 0) {
        return value.substr(4);
    }
    return value;
}

bool is_protected_text(const std::wstring& value) {
    const std::wstring lowered = lowercase(value);
    if (lowered.rfind(L"\\\\.\\", 0) == 0 ||
        lowered.find(L"globalroot") != std::wstring::npos ||
        lowered.find(L"physicaldrive") != std::wstring::npos) {
        return true;
    }

    const std::wstring path = trim_trailing_separators(strip_device_prefix(lowered));
    if (path.size() == 3 && path[1] == L':' && path[2] == L'\\') {
        return true;
    }
    if (path == L"c:\\windows" || path.rfind(L"c:\\windows\\", 0) == 0) {
        return true;
    }
    return false;
}

bool is_within(const std::wstring& base, const std::wstring& candidate) {
    std::wstring parent = trim_trailing_separators(lowercase(strip_device_prefix(base)));
    std::wstring child = trim_trailing_separators(lowercase(strip_device_prefix(candidate)));
    if (parent.empty() || child.empty()) {
        return false;
    }
    if (parent == child) {
        return true;
    }
    if (parent.size() == 3 && parent[1] == L':' && parent[2] == L'\\') {
        return child.rfind(parent, 0) == 0;
    }
    return child.rfind(parent + L"\\", 0) == 0;
}

PrepareStatus prepare(const std::wstring& input, PathInfo& out, std::wstring& error) {
    if (input.empty()) {
        error = L"Path is empty.";
        return PrepareStatus::Invalid;
    }

    const std::wstring display = absolute_path(expand_environment(input));
    if (display.empty()) {
        error = L"Cannot resolve the path.";
        return PrepareStatus::Invalid;
    }

    if (is_protected_text(display)) {
        error = L"REFUSED: protected system path.";
        out.original = input;
        out.display = display;
        return PrepareStatus::Protected;
    }

    out.original = input;
    out.display = display;
    out.full = add_extended_prefix(display);

    const DWORD attributes = GetFileAttributesW(out.full.c_str());
    out.exists = attributes != INVALID_FILE_ATTRIBUTES;
    if (!out.exists) {
        error = L"Path does not exist.";
        return PrepareStatus::Invalid;
    }
    out.is_directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

    const std::wstring normalized = trim_trailing_separators(display);
    const std::size_t slash = normalized.find_last_of(L"\\/");
    const std::wstring name =
        slash == std::wstring::npos ? normalized : normalized.substr(slash + 1);
    const bool has_space = name.find(L' ') != std::wstring::npos;

    if (!out.is_directory) {
        if (has_space) {
            error = L"ERROR: FILE has spaces in the name. "
                    L"Files are not allowed - only FOLDERS with spaces in the name can be deleted.";
        } else {
            error = L"ERROR: files are not allowed. "
                    L"Only FOLDERS with spaces in the name can be deleted.";
        }
        return PrepareStatus::RuleViolation;
    }
    if (!has_space) {
        error = L"ERROR: FOLDER name has no spaces. "
                L"Only folders with spaces in the name can be deleted.";
        return PrepareStatus::RuleViolation;
    }

    std::wstring final_path;
    if (resolve_final_path(out.full, final_path)) {
        out.canonical = final_path;
        if (is_protected_text(final_path)) {
            error = L"REFUSED: the path resolves to a protected system location.";
            return PrepareStatus::Protected;
        }
    }

    return PrepareStatus::Ok;
}

}  // namespace kshred::path_guard
