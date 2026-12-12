// Windows-only ACL helpers.
//
// Packaged apps (Photos, Media Player, ... any MSIX) run inside an AppContainer
// and only open files whose ACL grants one of the APPLICATION PACKAGES SIDs.
// A file written by an ordinary desktop process inherits only the desktop
// token's ACEs, so "open with the associated app" launches the app but it then
// fails with "Windows 无法访问指定设备、路径或文件".
//
// Adding an inheritable read+execute ACE for those SIDs makes every temporary
// file the backend decrypts openable by those apps.
#pragma once

#include <filesystem>

#ifdef _WIN32

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include <cwchar>
#include <string>

namespace shinkuro {

inline void win_allow_app_container_read(const std::filesystem::path& dir) {
  // S-1-15-2-1: ALL APPLICATION PACKAGES, S-1-15-2-2: ALL RESTRICTED APPLICATION PACKAGES.
  static const wchar_t* kSids[] = {L"S-1-15-2-1", L"S-1-15-2-2"};

  PACL old_acl = nullptr;
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (GetNamedSecurityInfoW(dir.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                            nullptr, &old_acl, nullptr, &sd) != ERROR_SUCCESS)
    return;

  EXPLICIT_ACCESSW ea[2]{};
  PSID sids[2] = {nullptr, nullptr};
  size_t count = 0;
  for (const wchar_t* s : kSids) {
    PSID sid = nullptr;
    if (!ConvertStringSidToSidW(s, &sid)) continue;
    EXPLICIT_ACCESSW& a = ea[count];
    a.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    a.grfAccessMode = GRANT_ACCESS;
    a.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    a.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    a.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    a.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);
    sids[count++] = sid;
  }

  if (count > 0) {
    // One merge for both SIDs: merging one at a time would drop the previously
    // added ACE, because each round would start again from the original DACL.
    PACL merged = nullptr;
    if (SetEntriesInAclW(static_cast<ULONG>(count), ea, old_acl, &merged) == ERROR_SUCCESS) {
      SetNamedSecurityInfoW(const_cast<LPWSTR>(dir.c_str()), SE_FILE_OBJECT,
                            DACL_SECURITY_INFORMATION, nullptr, nullptr, merged, nullptr);
      if (merged) LocalFree(merged);
    }
  }
  for (PSID sid : sids)
    if (sid) LocalFree(sid);
  LocalFree(sd);
}

}  // namespace shinkuro

#else

namespace shinkuro {

// Desktops outside Windows enforce their own sharing model; nothing to do.
inline void win_allow_app_container_read(const std::filesystem::path&) {}

}  // namespace shinkuro

#endif  // _WIN32
