// ELEVATION: BEST-EFFORT UAC SELF-ELEVATION AND ESC EXIT HANDLING
#include "elevation.h"

#include <conio.h>
#include <fcntl.h>
#include <io.h>

#include <iostream>

#include <windows.h>
#include <shellapi.h>

namespace kshred::elevation {
namespace {

std::wstring quote_argument(const std::wstring& argument) {
    if (argument.find_first_of(L" \t\"") == std::wstring::npos) {
        return argument;
    }
    std::wstring quoted = L"\"";
    for (const wchar_t ch : argument) {
        if (ch == L'"') {
            quoted += L"\"\"";
        } else {
            quoted += ch;
        }
    }
    quoted += L'"';
    return quoted;
}

std::wstring own_executable_path() {
    std::wstring path(MAX_PATH, L'\0');
    DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    while (size == path.size()) {
        path.resize(path.size() * 2);
        size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    }
    path.resize(size);
    return path;
}

}  // namespace

bool is_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }

    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, size, &size);
    CloseHandle(token);
    return ok != FALSE && elevation.TokenIsElevated != 0;
}

bool is_internal_flag(const std::wstring& argument) {
    return argument == L"--elevated" || argument == L"--no-wait" ||
           argument == L"--take-ownership";
}

bool has_flag(int argc, wchar_t** argv, const wchar_t* flag) {
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) == flag) {
            return true;
        }
    }
    return false;
}

std::wstring build_parameters(int argc, wchar_t** argv) {
    std::wstring parameters;
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) == L"--elevated") {
            continue;
        }
        if (!parameters.empty()) {
            parameters += L" ";
        }
        parameters += quote_argument(argv[i]);
    }
    return parameters;
}

bool elevate(int argc, wchar_t** argv) {
    const std::wstring executable = own_executable_path();
    const std::wstring parameters = build_parameters(argc, argv) + L" --elevated";

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool com_initialized = SUCCEEDED(com);

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    info.lpParameters = parameters.c_str();
    info.nShow = SW_SHOWNORMAL;

    const bool launched = ShellExecuteExW(&info) != FALSE;
    if (info.hProcess != nullptr) {
        CloseHandle(info.hProcess);
    }
    if (com_initialized) {
        CoUninitialize();
    }
    return launched;
}

bool should_wait(int argc, wchar_t** argv) {
    if (has_flag(argc, argv, L"--no-wait")) {
        return false;
    }
    return _isatty(_fileno(stdin)) != 0;
}

void wait_for_exit_key() {
    std::wcout << L"\nPress ESC to exit...\n";
    for (;;) {
        const int ch = _getch();
        if (ch == 27 || ch == EOF) {
            return;
        }
        if (ch == 0 || ch == 224) {
            (void)_getch();
        }
    }
}

}  // namespace kshred::elevation
