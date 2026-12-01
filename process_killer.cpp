// PROCESS KILLER: FIND AND TERMINATE PROCESSES THAT BLOCK THE TARGET
#include "process_killer.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <map>
#include <unordered_set>

#include <windows.h>
#include <restartmanager.h>
#include <tlhelp32.h>

#include "path_guard.h"

namespace kshred::process_killer {
namespace {

using path_guard::is_within;
using path_guard::lowercase;
using path_guard::strip_device_prefix;

std::wstring query_image_path(uint32_t pid) {
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (handle == nullptr) {
        return {};
    }

    std::wstring buffer(MAX_PATH, L'\0');
    DWORD size = static_cast<DWORD>(buffer.size());
    BOOL ok = QueryFullProcessImageNameW(handle, 0, buffer.data(), &size);
    CloseHandle(handle);

    if (!ok || size == 0 || size > buffer.size()) {
        return {};
    }
    buffer.resize(size);
    return buffer;
}

bool same_creation_time(HANDLE process, const FILETIME& expected) {
    FILETIME creation{};
    FILETIME exit{};
    FILETIME kernel{};
    FILETIME user{};
    if (!GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
        return false;
    }
    return CompareFileTime(&creation, &expected) == 0;
}

std::wstring base_name(const std::wstring& path) {
    const std::size_t position = path.find_last_of(L"\\/");
    return position == std::wstring::npos ? path : path.substr(position + 1);
}

void add_unique(std::map<uint32_t, ProcessInfo>& result, const ProcessInfo& candidate) {
    if (candidate.pid == 0 || candidate.pid == GetCurrentProcessId()) {
        return;
    }
    result.emplace(candidate.pid, candidate);
}

std::vector<ProcessInfo> from_restart_manager(const std::wstring& path) {
    std::vector<ProcessInfo> result;

    DWORD session = 0;
    WCHAR session_key[CCH_RM_SESSION_KEY + 1] = {};
    if (RmStartSession(&session, 0, session_key) != ERROR_SUCCESS) {
        return result;
    }

    LPCWSTR resources[] = {path.c_str()};
    if (RmRegisterResources(session, 1, resources, 0, nullptr, 0, nullptr) != ERROR_SUCCESS) {
        RmEndSession(session);
        return result;
    }

    UINT needed = 0;
    UINT count = 0;
    DWORD reasons = 0;
    RmGetList(session, &needed, &count, nullptr, &reasons);
    if (needed > 0) {
        std::vector<RM_PROCESS_INFO> infos(needed);
        count = needed;
        if (RmGetList(session, &needed, &count, infos.data(), &reasons) == ERROR_SUCCESS) {
            for (UINT i = 0; i < count; ++i) {
                const DWORD pid = infos[i].Process.dwProcessId;
                if (pid == 0 || pid == GetCurrentProcessId()) {
                    continue;
                }

                HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (handle != nullptr) {
                    const bool still_same = same_creation_time(handle, infos[i].Process.ProcessStartTime);
                    CloseHandle(handle);
                    if (!still_same) {
                        continue;
                    }
                }

                ProcessInfo info;
                info.pid = pid;
                info.image_path = query_image_path(pid);
                info.name = info.image_path.empty() ? L"<unknown>" : base_name(info.image_path);
                info.restart_manager_critical = infos[i].ApplicationType == RmCritical;
                result.push_back(info);
            }
        }
    }

    RmEndSession(session);
    return result;
}

std::vector<ProcessInfo> from_process_snapshot(const std::wstring& full_path, bool is_directory) {
    std::vector<ProcessInfo> result;
    const std::wstring target = lowercase(strip_device_prefix(full_path));

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return result;
    }

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        const DWORD pid = entry.th32ProcessID;
        if (pid == 0 || pid == GetCurrentProcessId()) {
            continue;
        }

        const std::wstring image = query_image_path(pid);
        if (image.empty()) {
            continue;
        }
        const std::wstring image_lower = lowercase(strip_device_prefix(image));
        const bool matches = is_directory ? is_within(target, image_lower) : image_lower == target;
        if (!matches) {
            continue;
        }

        ProcessInfo info;
        info.pid = pid;
        info.image_path = image;
        info.name = base_name(image);
        result.push_back(info);
    }

    CloseHandle(snapshot);
    return result;
}

}  // namespace

std::vector<ProcessInfo> find_blockers(const std::wstring& full_path, bool is_directory) {
    std::map<uint32_t, ProcessInfo> unique;

    if (!is_directory) {
        for (const auto& info : from_restart_manager(strip_device_prefix(full_path))) {
            add_unique(unique, info);
        }
    }
    for (const auto& info : from_process_snapshot(full_path, is_directory)) {
        add_unique(unique, info);
    }

    std::vector<ProcessInfo> result;
    result.reserve(unique.size());
    for (auto& [pid, info] : unique) {
        result.push_back(info);
    }
    return result;
}

bool is_protected(const ProcessInfo& process) {
    if (process.pid <= 4 || process.pid == GetCurrentProcessId()) {
        return true;
    }
    if (process.restart_manager_critical) {
        return true;
    }
    if (process.image_path.empty()) {
        return true;
    }

    static const std::unordered_set<std::wstring> critical_names = {
        L"system", L"smss.exe", L"csrss.exe", L"wininit.exe", L"winlogon.exe",
        L"services.exe", L"lsass.exe", L"svchost.exe", L"registry",
    };

    const std::wstring path = lowercase(strip_device_prefix(process.image_path));
    if (path == L"c:\\windows" || path.rfind(L"c:\\windows\\", 0) == 0) {
        return true;
    }
    return critical_names.count(lowercase(process.name)) != 0;
}

uint32_t terminate_all(const std::vector<ProcessInfo>& processes,
                       std::vector<std::wstring>& log) {
    uint32_t terminated = 0;
    for (const auto& process : processes) {
        if (is_protected(process)) {
            log.push_back(L"PROTECTED  " + process.name + L" (pid " +
                          std::to_wstring(process.pid) + L") - skipped");
            continue;
        }

        HANDLE handle = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                                    FALSE, process.pid);
        if (handle == nullptr) {
            log.push_back(L"DENIED     " + process.name + L" (pid " +
                          std::to_wstring(process.pid) + L") - err " +
                          std::to_wstring(GetLastError()));
            continue;
        }

        if (TerminateProcess(handle, 1)) {
            WaitForSingleObject(handle, 5000);
            ++terminated;
            log.push_back(L"TERMINATED " + process.name + L" (pid " +
                          std::to_wstring(process.pid) + L")");
        } else {
            log.push_back(L"FAILED     " + process.name + L" (pid " +
                          std::to_wstring(process.pid) + L") - err " +
                          std::to_wstring(GetLastError()));
        }
        CloseHandle(handle);
    }
    return terminated;
}

}  // namespace kshred::process_killer
