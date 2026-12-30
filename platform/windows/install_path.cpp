// Installer-only, also embedded in the uninstaller. Never load code from a
// proposed destination to establish whether that destination can be trusted.
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>

namespace {
enum Result { Safe, Invalid, Untrusted, Occupied, Failed };

// Grant inheritance on the data files, never inherit from a data drive.
constexpr wchar_t security[]=
    L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"
    L"(A;OICI;GRGX;;;BU)(A;OICI;GRGX;;;AC)(A;OICI;GRGX;;;S-1-15-2-2)";
PSID installer;

bool trusted(PSID sid) {
    return sid && (IsWellKnownSid(sid,WinLocalSystemSid) ||
                   IsWellKnownSid(sid,WinBuiltinAdministratorsSid) || EqualSid(sid,installer));
}

bool grantsSafe(PACL acl,DWORD unsafe,bool children) {
    if (!acl) return false;
    for (DWORD i=0;i<acl->AceCount;++i) {
        void *data=nullptr;
        if (!GetAce(acl,i,&data)) return false;
        auto *ace=static_cast<ACCESS_ALLOWED_ACE *>(data);
        if (((ace->Header.AceFlags&INHERIT_ONLY_ACE) && !children) ||
            ace->Header.AceType==ACCESS_DENIED_ACE_TYPE) continue;
        // Fail closed on unfamiliar grant types, including conditional ACEs.
        if (ace->Header.AceType!=ACCESS_ALLOWED_ACE_TYPE ||
            ((ace->Mask&unsafe) && !trusted(&ace->SidStart))) return false;
    }
    return true;
}

// Check from root to leaf. A child can be renamed with DELETE on itself
// or FILE_DELETE_CHILD on its parent. Any write access turns an empty folder
// into a junction. A volume root can become neither. What the leaf hands down
// matters as well: an upgrade creates new files there.
bool protectedPath(const wchar_t *path,bool root,bool leaf,bool file=false) {
    HANDLE h=CreateFileW(path,READ_CONTROL|FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (h==INVALID_HANDLE_VALUE) return file && GetLastError()==ERROR_FILE_NOT_FOUND;
    BY_HANDLE_FILE_INFORMATION info{};
    PSECURITY_DESCRIPTOR sd=nullptr;
    PSID owner=nullptr;
    PACL acl=nullptr;
    DWORD unsafe=GENERIC_ALL|WRITE_DAC|WRITE_OWNER|FILE_DELETE_CHILD;
    if (!root) unsafe|=DELETE|GENERIC_WRITE|FILE_WRITE_DATA|FILE_APPEND_DATA|FILE_WRITE_ATTRIBUTES|FILE_WRITE_EA;
    bool ok=GetFileInformationByHandle(h,&info) &&
        !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) &&
        (file?!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && info.nNumberOfLinks==1:
              (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0) &&
        GetSecurityInfo(h,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION,
                        &owner,nullptr,&acl,nullptr,&sd)==ERROR_SUCCESS &&
        trusted(owner) && grantsSafe(acl,unsafe,leaf);
    LocalFree(sd);
    CloseHandle(h);
    return ok;
}

bool volume(wchar_t *path) {
    wchar_t drive[]={path[0],L':',0},root[]={path[0],L':',L'\\',0};
    wchar_t device[512],fs[32];
    // Reject SUBST aliases: their target would bypass the ancestor walk.
    if (GetDriveTypeW(root)!=DRIVE_FIXED || !QueryDosDeviceW(drive,device,512) ||
        CompareStringOrdinal(device,8,L"\\Device\\",8,FALSE)!=CSTR_EQUAL) return false;
    for (auto p=device+8;*p;++p) if (*p==L'\\') return false;
    return GetVolumeInformationW(root,nullptr,0,nullptr,nullptr,nullptr,fs,32) &&
           !lstrcmpiW(fs,L"NTFS");
}

bool empty(const wchar_t *path) {
    wchar_t pattern[MAX_PATH];
    lstrcatW(lstrcpyW(pattern,path),L"\\*");
    WIN32_FIND_DATAW item;
    HANDLE search=FindFirstFileW(pattern,&item);
    if (search==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    bool ok=false;
    do {
        if (lstrcmpW(item.cFileName,L".") && lstrcmpW(item.cFileName,L"..")) break;
        if (!FindNextFileW(search,&item)) {
            ok=GetLastError()==ERROR_NO_MORE_FILES;
            break;
        }
    } while (true);
    FindClose(search);
    return ok;
}

Result check(wchar_t *path,wchar_t mode) {
    const int n=lstrlenW(path);
    if (n<7 || n>MAX_PATH-32 || !((path[0]>=L'A' && path[0]<=L'Z') ||
        (path[0]>=L'a' && path[0]<=L'z')) || path[1]!=L':' || path[2]!=L'\\' ||
        CompareStringOrdinal(path+n-5,5,L"\\SKey",5,TRUE)!=CSTR_EQUAL || !volume(path))
        return Invalid;
    for (int i=2;i<n;++i) {
        if (path[i]<32) return Invalid;
        for (auto c:L":/*?\"<>|") if (path[i]==c) return Invalid;
        if (path[i]!=L'\\') continue;
        if (i>2 && (path[i-1]==L'\\' || path[i-1]==L'.' || path[i-1]==L' ')) return Invalid;
        const int end=i==2?3:i;
        wchar_t save=path[end];
        path[end]=0;
        const bool ok=protectedPath(path,i==2,false);
        path[end]=save;
        if (!ok) return Untrusted;
    }
    if (mode==L'=') {
        if (!protectedPath(path,false,true)) return Untrusted;
        const wchar_t *files[]={L"\\SKey.exe",L"\\skey_tsf.dll",L"\\Uninstall.exe",L"\\SKey.next",L"\\tsf.next"};
        for (const auto *file:files) {
            wchar_t item[MAX_PATH];
            lstrcatW(lstrcpyW(item,path),file);
            if (!protectedPath(item,false,true,true)) return Untrusted;
        }
        return Safe;
    }
    const DWORD attr=GetFileAttributesW(path);
    if (attr!=INVALID_FILE_ATTRIBUTES) {
        if ((attr&FILE_ATTRIBUTE_REPARSE_POINT) || !(attr&FILE_ATTRIBUTE_DIRECTORY))
            return Untrusted;
        if (!empty(path)) return Occupied;
        if (mode==L'+' && !RemoveDirectoryW(path)) return Failed;
    } else if (GetLastError()!=ERROR_FILE_NOT_FOUND) return Failed;
    if (mode==L'?') return Safe;
    if (mode!=L'+') return Invalid;
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,FALSE};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(security,SDDL_REVISION_1,
                                                              &sa.lpSecurityDescriptor,nullptr)) return Failed;
    // Create atomically; a competing creator causes an error, never adoption.
    bool made=CreateDirectoryW(path,&sa)!=FALSE;
    LocalFree(sa.lpSecurityDescriptor);
    return made && protectedPath(path,false,true)?Safe:Failed;
}
}

// This short-lived packaging tool uses only Windows APIs. Keep both copies
// (installer and uninstaller) independent of any installed VC runtime.
extern "C" void WINAPI checkLocation() {
#ifdef _MSC_VER
    __security_init_cookie();
#endif
    int argc=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!args || argc!=3 || lstrlenW(args[1])!=1 || !ConvertStringSidToSidW(
        L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464",&installer)) ExitProcess(Failed);
    ExitProcess(check(args[2],args[1][0]));
}
