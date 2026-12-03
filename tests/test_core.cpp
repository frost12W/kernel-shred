// TEST CORE: PURE VALIDATION AND PROTECTION RULES
#include <cassert>
#include <cstdio>
#include <string>

#include "../elevation.h"
#include "../path_guard.h"
#include "../process_killer.h"

using kshred::path_guard::is_protected_text;
using kshred::path_guard::is_within;
using kshred::path_guard::lowercase;
using kshred::path_guard::prepare;
using kshred::path_guard::PrepareStatus;
using kshred::path_guard::strip_device_prefix;

int wmain(int argc, wchar_t** argv) {
    assert(lowercase(L"C:\\Windows\\SYSTEM32") == L"c:\\windows\\system32");

    assert(strip_device_prefix(L"\\\\?\\C:\\Temp\\a.txt") == L"C:\\Temp\\a.txt");
    assert(strip_device_prefix(L"\\\\?\\UNC\\server\\share\\a.txt") == L"\\\\server\\share\\a.txt");

    assert(is_protected_text(L"C:\\Windows"));
    assert(is_protected_text(L"C:\\windows\\System32\\drivers"));
    assert(is_protected_text(L"\\\\?\\C:\\WINDOWS\\System32"));
    assert(is_protected_text(L"C:\\"));
    assert(is_protected_text(L"D:\\"));
    assert(is_protected_text(L"\\\\?\\GLOBALROOT\\Device\\HarddiskVolume1"));
    assert(is_protected_text(L"\\\\.\\PhysicalDrive0"));
    assert(!is_protected_text(L"C:\\Users\\test\\Desktop"));
    assert(!is_protected_text(L"C:\\WindowsBackup"));
    assert(!is_protected_text(L"D:\\Projects\\Laboratory\\kshred"));

    assert(is_within(L"D:\\Projects\\Laboratory", L"D:\\Projects\\Laboratory\\kshred"));
    assert(is_within(L"d:\\projects\\laboratory\\", L"D:\\Projects\\Laboratory\\a.txt"));
    assert(!is_within(L"D:\\Projects\\Lab", L"D:\\Projects\\Laboratory"));
    assert(!is_within(L"D:\\Projects\\Laboratory", L"D:\\Other"));

    kshred::process_killer::ProcessInfo system_process;
    system_process.pid = 4;
    system_process.image_path = L"";
    assert(kshred::process_killer::is_protected(system_process));

    kshred::process_killer::ProcessInfo windows_process;
    windows_process.pid = 1234;
    windows_process.name = L"explorer.exe";
    windows_process.image_path = L"C:\\Windows\\explorer.exe";
    assert(kshred::process_killer::is_protected(windows_process));

    kshred::process_killer::ProcessInfo critical;
    critical.pid = 2345;
    critical.name = L"cowork-svc.exe";
    critical.image_path = L"D:\\Apps\\cowork-svc.exe";
    critical.restart_manager_critical = true;
    assert(kshred::process_killer::is_protected(critical));

    kshred::process_killer::ProcessInfo user_process;
    user_process.pid = 3456;
    user_process.name = L"cowork-svc.exe";
    user_process.image_path = L"D:\\Apps\\cowork-svc.exe";
    assert(!kshred::process_killer::is_protected(user_process));

    std::wstring error;
    kshred::path_guard::PathInfo info;
    assert(prepare(L"C:\\Windows\\System32", info, error) == PrepareStatus::Protected);

    wchar_t elevatedFlag[] = L"--elevated";
    wchar_t spacedPath[] = L"D:\\My Folder\\file.txt";
    wchar_t noWaitFlag[] = L"--no-wait";
    wchar_t takeOwnershipFlag[] = L"--take-ownership";
    wchar_t* fakeArgv[] = {nullptr, elevatedFlag, takeOwnershipFlag, spacedPath, noWaitFlag};

    assert(kshred::elevation::has_flag(5, fakeArgv, L"--elevated"));
    assert(kshred::elevation::has_flag(5, fakeArgv, L"--take-ownership"));
    assert(kshred::elevation::is_internal_flag(L"--no-wait"));
    assert(kshred::elevation::is_internal_flag(L"--take-ownership"));
    assert(!kshred::elevation::is_internal_flag(L"D:\\My Folder\\file.txt"));
    assert(kshred::elevation::build_parameters(5, fakeArgv) ==
           L"--take-ownership \"D:\\My Folder\\file.txt\" --no-wait");
    assert(!kshred::elevation::should_wait(5, fakeArgv));
    (void)kshred::elevation::is_elevated();

    if (argc > 1) {
        assert(prepare(argv[1], info, error) == PrepareStatus::Ok);
        assert(info.exists);
        assert(info.is_directory);
        assert(info.full.rfind(L"\\\\?\\", 0) == 0);
    }
    if (argc > 2) {
        assert(prepare(argv[2], info, error) == PrepareStatus::Ok);
        assert(info.exists);
        assert(!info.is_directory);
    }
    if (argc > 3) {
        assert(prepare(argv[3], info, error) == PrepareStatus::Ok);
        assert(info.exists);
        assert(info.is_directory);
    }
    if (argc > 4) {
        assert(prepare(argv[4], info, error) == PrepareStatus::Ok);
        assert(info.exists);
        assert(!info.is_directory);
    }

    std::puts("core tests: OK");
    return 0;
}
