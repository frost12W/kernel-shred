// OWNERSHIP: TAKE OWNERSHIP AND GRANT FULL CONTROL FOR PROTECTED TARGETS
#include "ownership.h"

#include <vector>

#include <windows.h>
#include <aclapi.h>

namespace kshred::ownership {
namespace {

bool enable_privilege(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        return false;
    }

    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, name, &luid)) {
        CloseHandle(token);
        return false;
    }

    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Luid = luid;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    SetLastError(ERROR_SUCCESS);
    const BOOL ok = AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges),
                                          nullptr, nullptr);
    const DWORD error = GetLastError();
    CloseHandle(token);
    return ok != FALSE && error == ERROR_SUCCESS;
}

void enable_privileges() {
    // Best effort: the current owner can usually change the DACL without these.
    enable_privilege(L"SeTakeOwnershipPrivilege");
    enable_privilege(L"SeRestorePrivilege");
}

std::vector<BYTE> current_user_sid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return {};
    }

    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        CloseHandle(token);
        return {};
    }

    std::vector<BYTE> buffer(size);
    const BOOL ok = GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
    CloseHandle(token);
    if (ok == FALSE) {
        return {};
    }
    return buffer;
}

}  // namespace

bool take(const std::wstring& path, bool is_directory) {
    enable_privileges();

    const std::vector<BYTE> user = current_user_sid();
    if (user.empty()) {
        return false;
    }
    PSID user_sid = reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid;
    LPWSTR object_name = const_cast<LPWSTR>(path.c_str());

    // Setting the owner to the current user requires SeTakeOwnershipPrivilege.
    // If it fails, continue: the owner may already be the current user.
    const DWORD owner_result = SetNamedSecurityInfoW(object_name, SE_FILE_OBJECT,
                                                      OWNER_SECURITY_INFORMATION, user_sid,
                                                      nullptr, nullptr, nullptr);

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    PACL old_dacl = nullptr;
    const DWORD get_result = GetNamedSecurityInfoW(object_name, SE_FILE_OBJECT,
                                                    DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                                    &old_dacl, nullptr, &descriptor);

    EXPLICIT_ACCESSW revoke{};
    revoke.grfAccessPermissions = 0;
    revoke.grfAccessMode = REVOKE_ACCESS;
    revoke.grfInheritance = NO_INHERITANCE;
    revoke.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    revoke.Trustee.TrusteeType = TRUSTEE_IS_USER;
    revoke.Trustee.ptstrName = reinterpret_cast<LPWSTR>(user_sid);

    PACL revoked = nullptr;
    const PACL revoke_base = get_result == ERROR_SUCCESS ? old_dacl : nullptr;
    const DWORD revoke_result = SetEntriesInAclW(1, &revoke, revoke_base, &revoked);

    EXPLICIT_ACCESSW grant{};
    grant.grfAccessPermissions = GENERIC_ALL;
    grant.grfAccessMode = SET_ACCESS;
    grant.grfInheritance = is_directory
                               ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)
                               : NO_INHERITANCE;
    grant.Trustee = revoke.Trustee;

    PACL granted = nullptr;
    const PACL grant_base = revoke_result == ERROR_SUCCESS ? revoked : revoke_base;
    const DWORD grant_result = SetEntriesInAclW(1, &grant, grant_base, &granted);

    DWORD set_result = ERROR_INVALID_ACL;
    if (grant_result == ERROR_SUCCESS) {
        set_result = SetNamedSecurityInfoW(object_name, SE_FILE_OBJECT,
                                           DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                           granted, nullptr);
    }

    if (granted != nullptr) {
        LocalFree(granted);
    }
    if (revoked != nullptr) {
        LocalFree(revoked);
    }
    if (descriptor != nullptr) {
        LocalFree(descriptor);
    }

    SetLastError(set_result != ERROR_SUCCESS ? set_result : owner_result);
    return set_result == ERROR_SUCCESS;
}

}  // namespace kshred::ownership
