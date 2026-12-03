// KSHRED ENTRY POINT: ONE CONFIRMATION, TERMINATE BLOCKERS, DELETE PERMANENTLY
#include <fcntl.h>
#include <io.h>

#include <iostream>
#include <string>
#include <vector>

#include <windows.h>

#include "elevation.h"
#include "file_remover.h"
#include "path_guard.h"
#include "process_killer.h"

namespace {

const wchar_t* kBanner = LR"(
  ██████╗ ██╗  ██╗██████╗ ██╗████████╗
  ██╔════╝ ██║  ██║██╔══██╗██║╚══██╔══╝
  ███████╗ ███████║██████╔╝██║   ██║
  ██╔═══██╗╚════██║██╔══██╗██║   ██║
  ╚██████╔╝     ██║██████╔╝██║   ██║
   ╚═════╝      ╚═╝╚═════╝ ╚═╝   ╚═╝

 ██████╗ ███████╗███████╗████████╗██████╗  ██████╗ ██╗   ██╗███████╗██████╗
 ██╔══██╗██╔════╝██╔════╝╚══██╔══╝██╔══██╗██╔═══██╗╚██╗ ██╔╝██╔════╝██╔══██╗
 ██║  ██║█████╗  ███████╗   ██║   ██████╔╝██║   ██║ ╚████╔╝ █████╗  ██████╔╝
 ██║  ██║██╔══╝  ╚════██║   ██║   ██╔══██╗██║   ██║  ╚██╔╝  ██╔══╝  ██╔══██╗
 ██████╔╝███████╗███████║   ██║   ██║  ██║╚██████╔╝   ██║   ███████╗██║  ██║
 ╚═════╝ ╚══════╝╚══════╝   ╚═╝   ╚═╝  ╚═╝ ╚═════╝    ╚═╝   ╚══════╝╚═╝  ╚═╝
)";

void print_blockers(const std::vector<kshred::process_killer::ProcessInfo>& blockers) {
    if (blockers.empty()) {
        std::wcout << L"Blocking processes: none detected.\n";
        return;
    }

    int killable = 0;
    for (const auto& process : blockers) {
        if (!kshred::process_killer::is_protected(process)) {
            ++killable;
        }
    }
    std::wcout << L"Blocking processes: " << blockers.size() << L" found, "
               << killable << L" will be terminated.\n";

    for (std::size_t i = 0; i < blockers.size() && i < 12; ++i) {
        const auto& process = blockers[i];
        std::wcout << L"  " << (kshred::process_killer::is_protected(process) ? L"[keep] " : L"[kill] ")
                   << process.name << L" (pid " << process.pid << L")\n";
    }
    if (blockers.size() > 12) {
        std::wcout << L"  ... and " << (blockers.size() - 12) << L" more\n";
    }
}

void print_failures(const kshred::file_remover::Result& result) {
    if (result.failures.empty()) {
        return;
    }
    std::wcout << L"\nFailed " << result.failures.size() << L" item(s):\n";
    for (std::size_t i = 0; i < result.failures.size() && i < 20; ++i) {
        std::wcout << L"  " << result.failures[i].path << L" - "
                   << result.failures[i].message << L"\n";
    }
}

void terminate_for_failures(const kshred::file_remover::Result& result) {
    for (const auto& failure : result.failures) {
        const DWORD attributes = GetFileAttributesW(failure.path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            continue;
        }
        const bool is_directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        auto blockers = kshred::process_killer::find_blockers(failure.path, is_directory);
        std::vector<std::wstring> log;
        kshred::process_killer::terminate_all(blockers, log);
        for (const auto& line : log) {
            std::wcout << L"  " << line << L"\n";
        }
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_U8TEXT);
    _setmode(_fileno(stdin), _O_U8TEXT);

    std::wcout << kBanner << L"\n";
    std::wcout << L"Press ESC to exit.\n\n";

    auto finish = [argc, argv](int code) -> int {
        if (kshred::elevation::should_wait(argc, argv)) {
            kshred::elevation::wait_for_exit_key();
        }
        return code;
    };

    std::wstring input;
    if (argc > 1) {
        for (int i = 1; i < argc; ++i) {
            if (kshred::elevation::is_internal_flag(argv[i])) {
                continue;
            }
            if (!input.empty()) {
                input += L" ";
            }
            input += argv[i];
        }
    } else {
        std::wcout << L"Write file/folder path for delete them.\nPath: ";
        std::getline(std::wcin, input);
    }

    kshred::path_guard::PathInfo info;
    std::wstring error;
    const auto status = kshred::path_guard::prepare(input, info, error);
    if (status == kshred::path_guard::PrepareStatus::Protected) {
        std::wcout << error << L"\n";
        return finish(3);
    }
    if (status != kshred::path_guard::PrepareStatus::Ok) {
        std::wcout << L"Invalid: " << error << L"\n";
        return finish(2);
    }

    if (!kshred::elevation::is_elevated() &&
        !kshred::elevation::has_flag(argc, argv, L"--elevated")) {
        std::wcout << L"Requesting administrator rights...\n";
        if (kshred::elevation::elevate(argc, argv)) {
            std::wcout << L"Elevated instance started; this one will close.\n";
            return 0;
        }
        std::wcout << L"Warning: no elevation; continuing.\n";
    }

    const bool take_ownership = kshred::elevation::has_flag(argc, argv, L"--take-ownership");
    std::wcout << L"Target: " << info.display << L"\n";
    if (take_ownership) {
        std::wcout << L"Take ownership enabled: ACLs of the target will be changed.\n";
    }
    const auto blockers = kshred::process_killer::find_blockers(info.full, info.is_directory);
    print_blockers(blockers);

    std::wcout << L"\nPermanently delete [" << info.display << L"]?\n";
    std::wcout << L"Y (yes) / N (no)\n\n";
    std::wstring answer;
    std::getline(std::wcin, answer);
    if (answer != L"Y" && answer != L"y") {
        std::wcout << L"Delete canceled.\n";
        return finish(4);
    }

    std::vector<std::wstring> log;
    kshred::process_killer::terminate_all(blockers, log);
    for (const auto& line : log) {
        std::wcout << L"  " << line << L"\n";
    }

    kshred::file_remover::Result result;
    kshred::file_remover::remove(info.full, result, take_ownership);
    if (!result.failures.empty()) {
        terminate_for_failures(result);
        kshred::file_remover::retry_failures(result, take_ownership);
    }

    std::wcout << L"\nDeleted: " << result.files << L" file(s), "
               << result.directories << L" folder(s).\n";
    if (result.ownership_taken > 0) {
        std::wcout << L"Ownership taken: " << result.ownership_taken << L" item(s).\n";
    }
    print_failures(result);

    if (!result.failures.empty()) {
        std::wcout << L"Incomplete. Run as admin.\n";
        return finish(1);
    }
    std::wcout << L"Deleted complete!\n";
    return finish(0);
}
