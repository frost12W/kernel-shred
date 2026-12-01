// PROCESS KILLER: FIND AND TERMINATE PROCESSES THAT BLOCK THE TARGET
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kshred::process_killer {

struct ProcessInfo {
    uint32_t pid = 0;
    std::wstring image_path;
    std::wstring name;
    bool restart_manager_critical = false;
};

std::vector<ProcessInfo> find_blockers(const std::wstring& full_path, bool is_directory);
bool is_protected(const ProcessInfo& process);
uint32_t terminate_all(const std::vector<ProcessInfo>& processes,
                       std::vector<std::wstring>& log);

}  // namespace kshred::process_killer
