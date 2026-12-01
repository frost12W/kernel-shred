// ELEVATION: BEST-EFFORT UAC SELF-ELEVATION AND ESC EXIT HANDLING
#pragma once

#include <string>

namespace kshred::elevation {

bool is_elevated();
bool has_flag(int argc, wchar_t** argv, const wchar_t* flag);
bool is_internal_flag(const std::wstring& argument);
std::wstring build_parameters(int argc, wchar_t** argv);
bool elevate(int argc, wchar_t** argv);
bool should_wait(int argc, wchar_t** argv);
void wait_for_exit_key();

}  // namespace kshred::elevation
