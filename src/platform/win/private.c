// Folders and files that only this user may open. Windows has no numbers for that: each has a list of who may do what, and without one of its own it
// takes that of the folder it is in.
#include "vein_win.h"
#include <aclapi.h>
#include <sddl.h>
#include <stdlib.h>

// The user this program runs as, to be freed.
static TOKEN_USER *who(void) {
    HANDLE token = NULL;
    DWORD size = 0;
    TOKEN_USER *user = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return NULL;
    GetTokenInformation(token, TokenUser, NULL, 0, &size);
    if (size > 0) user = (TOKEN_USER *)malloc(size);
    if (user && !GetTokenInformation(token, TokenUser, user, size, &size)) { free(user); user = NULL; }
    CloseHandle(token);
    return user;
}

// Whether the disk keeps rights at all. Memory sticks mostly do not, and Windows then says yes to every wish and does nothing.
static int keeps_rights(const WCHAR *path) {
    WCHAR root[MAX_PATH + 1];
    DWORD about = 0;
    return GetVolumePathNameW(path, root, MAX_PATH + 1) && GetVolumeInformationW(root, NULL, 0, NULL, NULL, &about, NULL, 0) && (about & FILE_PERSISTENT_ACLS);
}

int32_t vein_own_folder(const uint8_t *s, size_t n, uint32_t hidden) {
    WCHAR *path = vein_long_name(vein_utf8_to_wide(s, n));
    TOKEN_USER *user = path ? who() : NULL;
    int32_t ok = 0;
    if (user) {
        EXPLICIT_ACCESSW entry = { 0 };
        entry.grfAccessPermissions = FILE_ALL_ACCESS;
        entry.grfAccessMode = SET_ACCESS;
        entry.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entry.Trustee.TrusteeType = TRUSTEE_IS_USER;
        entry.Trustee.ptstrName = (LPWSTR)user->User.Sid;
        PACL list = NULL;
        if (SetEntriesInAclW(1, &entry, NULL, &list) == ERROR_SUCCESS) {
            ok = SetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, list, NULL) == ERROR_SUCCESS;
            LocalFree(list);
        }
        if (ok && hidden) {
            DWORD about = GetFileAttributesW(path);
            if (about != INVALID_FILE_ATTRIBUTES) SetFileAttributesW(path, about | FILE_ATTRIBUTE_HIDDEN);
        }
        if (ok && !keeps_rights(path)) ok = 2;
    }
    free(user);
    free(path);
    return ok;
}

// What was made in such a folder and moved out takes the rights of its new place, as if it had been made there.
void vein_inherit_rights(WCHAR *path) {
    ACL none;
    if (InitializeAcl(&none, sizeof none, ACL_REVISION))
        SetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL, &none, NULL);
}
