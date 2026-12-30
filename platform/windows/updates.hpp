#pragma once
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include "settings.hpp"
#include "formats.hpp"
#include <string>
#include <memory>
#include <thread>
#include <atomic>
#include <functional>
#include <bcrypt.h>
#include <roapi.h>
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

namespace sk_win {
inline constexpr UINT update_result=WM_APP+10;
inline constexpr UINT update_progress=WM_APP+11;
inline constexpr UINT update_permission=WM_APP+12;
inline constexpr wchar_t releases_url[]=L"https://github.com/vuhoanglam/skey/releases";

inline bool releaseAssetURL(const std::wstring &url,const std::wstring &tag,const std::wstring &name) {
    std::wstring host,target;
    return githubURL(url,host,target) && target.find(L'?')==std::wstring::npos &&
        target.substr(target.rfind(L'/')+1)==name &&
        (host!=L"github.com" || target==L"/vuhoanglam/skey/releases/download/"+tag+L"/"+name);
}

// Use the Windows JSON parser so release notes and nested objects cannot
// supply fields. Only the selected asset's browser_download_url is usable.
inline ReleaseInfo parseRelease(const std::string &json) {
    namespace jsonABI=ABI::Windows::Data::Json;
    using Microsoft::WRL::ComPtr;
    using Microsoft::WRL::Wrappers::HString;
    using Microsoft::WRL::Wrappers::HStringReference;
    if (json.empty() || json.size()>metadata_limit || json.find('\0')!=std::string::npos) return {};
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return {};
    struct Apartment { ~Apartment() { RoUninitialize(); } } apartment;
    std::wstring input(json.size(),0);
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,json.data(),static_cast<int>(json.size()),
                                  input.data(),static_cast<int>(input.size()));
    if (!count) return {};
    input.resize(count);
    ComPtr<jsonABI::IJsonValueStatics> parser;
    ComPtr<jsonABI::IJsonValue> value;
    ComPtr<jsonABI::IJsonObject> root;
    if (FAILED(RoGetActivationFactory(HStringReference(L"Windows.Data.Json.JsonValue").Get(),
                                      IID_PPV_ARGS(parser.GetAddressOf()))) ||
        FAILED(parser->Parse(HStringReference(input.c_str(),count).Get(),value.GetAddressOf())) ||
        FAILED(value->GetObject(root.GetAddressOf()))) return {};
    auto field=[](jsonABI::IJsonObject *object,const wchar_t *key) {
        HString result;
        if (FAILED(object->GetNamedString(HStringReference(key).Get(),result.GetAddressOf())))
            return std::wstring{};
        unsigned length=0;
        auto data=result.GetRawBuffer(&length);
        return std::wstring(data,length);
    };
    for (auto key:{L"draft",L"prerelease"}) {
        ComPtr<jsonABI::IJsonValue> flag;
        boolean on=false;
        if (SUCCEEDED(root->GetNamedValue(HStringReference(key).Get(),flag.GetAddressOf())) &&
            (FAILED(flag->GetBoolean(&on)) || on)) return {};
    }
    const auto tag=field(root.Get(),L"tag_name");
    if (tag.find_first_not_of(L"v0123456789.")!=std::wstring::npos) return {};
    ReleaseInfo info;
    std::string ascii;
    for (wchar_t c:tag) ascii.push_back(static_cast<char>(c));
    info.status=versionStatus(ascii);
    if (info.status!=UpdateStatus::NewVersion) return info;
    if (tag.front()!=L'v') return {};
    info.version=ascii.substr(1);
    ComPtr<jsonABI::IJsonArray> assets;
    if (FAILED(root->GetNamedArray(HStringReference(L"assets").Get(),assets.GetAddressOf()))) return info;
    const auto file=info.filename();
    const std::wstring installer(file.begin(),file.end());
    for (UINT32 i=0;i<1024;++i) {
        ComPtr<jsonABI::IJsonObject> asset;
        HRESULT hr=assets->GetObjectAt(i,asset.GetAddressOf());
        if (hr==E_BOUNDS) return info;
        if (FAILED(hr)) return {};
        auto name=field(asset.Get(),L"name");
        if (name!=installer && name!=L"SHA256SUMS.txt") continue;
        auto &url=name==installer?info.installer:info.sums;
        if (!url.empty()) return {};
        ComPtr<jsonABI::IJsonValue> size;
        double bytes=0;
        if (SUCCEEDED(asset->GetNamedValue(HStringReference(L"size").Get(),size.GetAddressOf())) &&
            (FAILED(size->GetNumber(&bytes)) || bytes<=0 ||
             bytes>(name==installer?installer_limit:metadata_limit))) return {};
        url=field(asset.Get(),L"browser_download_url");
        if (!releaseAssetURL(url,tag,name)) return {};
    }
    return {};
}

using WriteChunk=std::function<bool(const char *,DWORD,size_t,DWORD)>;
inline DWORD download(std::wstring url,size_t limit,const WriteChunk &write) {
    using Handle=std::unique_ptr<void,decltype(&WinHttpCloseHandle)>;
    Handle session(WinHttpOpen(L"SKey",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0),WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(),4000,5000,5000,15000)) return 0;
    for (int hop=0;hop<=5;++hop) {
        std::wstring host,target;
        if (!githubURL(url,host,target)) return 0;
        Handle connection(WinHttpConnect(session.get(),host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0),
                          WinHttpCloseHandle);
        if (!connection) return 0;
        Handle request(WinHttpOpenRequest(connection.get(),L"GET",target.c_str(),nullptr,
                WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE),WinHttpCloseHandle);
        DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
        if (!request ||
            !WinHttpSetOption(request.get(),WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled)) ||
            !WinHttpSendRequest(request.get(),WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0) ||
            !WinHttpReceiveResponse(request.get(),nullptr)) return 0;
        auto header=[&](DWORD key,void *data,DWORD bytes) {
            return WinHttpQueryHeaders(request.get(),key,WINHTTP_HEADER_NAME_BY_INDEX,
                                       data,&bytes,WINHTTP_NO_HEADER_INDEX);
        };
        DWORD status=0;
        if (!header(WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,&status,sizeof(status))) return 0;
        if (status==301 || status==302 || status==303 || status==307 || status==308) {
            wchar_t location[16384]{};
            if (!header(WINHTTP_QUERY_LOCATION,location,sizeof(location))) return 0;
            url=location;
            continue;
        }
        if (status!=200) return status;
        DWORD length=0;
        if (header(WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,&length,sizeof(length)) &&
            length>limit) return 0;
        char buffer[65536];
        size_t total=0;
        for (;;) {
            DWORD n=0;
            if (!WinHttpReadData(request.get(),buffer,sizeof(buffer),&n)) return 0;
            if (!n) return total && (!length || total==length)?200:0;
            total+=n;
            if (total>limit || (length && total>length) || !write(buffer,n,total,length)) return 0;
        }
    }
    return 0;
}

inline DWORD metadata(const std::wstring &url,std::string &text) {
    return download(url,metadata_limit,[&](const char *data,DWORD n,size_t,DWORD) {
        text.append(data,n);
        return true;
    });
}

inline ReleaseInfo queryRelease() {
    std::string json;
    DWORD status=metadata(L"https://api.github.com/repos/vuhoanglam/skey/releases/latest",json);
    return status==200 ? parseRelease(json) : ReleaseInfo{};
}

// Tags and validated asset URLs are ASCII, a strict subset of UTF-8.
inline std::string updateLine(const ReleaseInfo &info) {
    if (info.status==UpdateStatus::Current) return "CURRENT\n";
    if (info.status!=UpdateStatus::NewVersion) return "NONE\n";
    std::string line="NEW\t"+info.version+"\tv"+info.version;
    for (const auto *url:{&info.installer,&info.sums}) {
        line+='\t';
        for (wchar_t c:*url) line+=static_cast<char>(c);
    }
    return line+'\n';
}

inline ReleaseInfo parseUpdateLine(const std::string &line) {
    ReleaseInfo info;
    if (line=="CURRENT\n") {
        info.status=UpdateStatus::Current;
        return info;
    }
    if (line.compare(0,4,"NEW\t") || line.back()!='\n') return {};
    auto versionEnd=line.find('\t',4);
    if (versionEnd==std::string::npos) return {};
    info.version=line.substr(4,versionEnd-4);
    const auto tag="v"+info.version;
    info.status=versionStatus(tag);
    if (info.status!=UpdateStatus::NewVersion || line.compare(versionEnd+1,tag.size()+1,tag+"\t"))
        return {};
    auto start=versionEnd+tag.size()+2;
    auto split=line.find('\t',start);
    if (split==std::string::npos) return {};
    info.installer.assign(line.begin()+start,line.begin()+split);
    info.sums.assign(line.begin()+split+1,line.end()-1);
    const std::wstring wideTag(tag.begin(),tag.end());
    const auto file=info.filename();
    if ((!info.installer.empty() && !releaseAssetURL(info.installer,wideTag,{file.begin(),file.end()})) ||
        (!info.sums.empty() && !releaseAssetURL(info.sums,wideTag,L"SHA256SUMS.txt"))) return {};
    return info;
}

inline int writeUpdateResult(const ReleaseInfo &info) {
    const auto line=updateLine(info);
    DWORD written=0;
    return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line.data(),static_cast<DWORD>(line.size()),
                     &written,nullptr) && written==line.size()?0:1;
}

inline ReleaseInfo checkInChild(const std::wstring &exe) {
    if (exe.empty()) return {};
    using Handle=std::unique_ptr<void,decltype(&CloseHandle)>;
    // Fit both 16 KiB URLs and the bounded version fields in a single write.
    constexpr DWORD capacity=2*16384+128;
    HANDLE in,out;
    if (!CreatePipe(&in,&out,nullptr,capacity)) return {};
    Handle reader(in,CloseHandle),writer(out,CloseHandle);
    if (!SetHandleInformation(out,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT)) return {};

    // Inherit only stdout, even if another thread holds inheritable handles.
    auto args=L"\""+exe+L"\" --check-update";
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb=sizeof(startup);
    startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput=out;
    SIZE_T size=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    auto storage=std::make_unique<BYTE[]>(size);
    auto list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
    if (!InitializeProcThreadAttributeList(list,1,0,&size)) return {};
    startup.lpAttributeList=list;
    PROCESS_INFORMATION child{};
    const bool started=UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                 &out,sizeof(out),nullptr,nullptr) &&
        CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,TRUE,
                       CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,
                       &startup.StartupInfo,&child);
    DeleteProcThreadAttributeList(list);
    if (!started) return {};
    CloseHandle(child.hThread);
    Handle process(child.hProcess,CloseHandle);
    writer.reset();
    if (WaitForSingleObject(process.get(),60000)!=WAIT_OBJECT_0) {
        TerminateProcess(process.get(),1);
        return {};
    }
    DWORD code=0,bytes=0;
    if (!GetExitCodeProcess(process.get(),&code) || code ||
        !PeekNamedPipe(in,nullptr,0,nullptr,&bytes,nullptr) || !bytes || bytes>capacity) return {};
    std::string line(bytes,0);
    DWORD read=0;
    if (!ReadFile(in,line.data(),bytes,&read,nullptr) || read!=bytes) return {};
    return parseUpdateLine(line);
}

inline bool verifyInstaller(HANDLE file,const std::string &expected) {
    if (expected.size()!=64) return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) return false;
    BCRYPT_HASH_HANDLE hash=nullptr;
    bool ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
    BYTE buffer[65536],digest[32];
    size_t total=0;
    while (ok) {
        DWORD n=0;
        ok=ReadFile(file,buffer,sizeof(buffer),&n,nullptr)!=FALSE;
        if (!n) break;
        total+=n;
        ok=ok && total<=installer_limit && BCryptHashData(hash,buffer,n,0)>=0;
    }
    ok=ok && total && BCryptFinishHash(hash,digest,sizeof(digest),0)>=0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    if (!ok) return false;
    constexpr char hex[]="0123456789abcdef";
    for (size_t i=0;i<sizeof(digest);++i)
        if (expected[i*2]!=hex[digest[i]>>4] || expected[i*2+1]!=hex[digest[i]&15]) return false;
    return true;
}

// CREATE_NEW never truncates a pre-existing file or follows its links.
// Reopen, hash the actual file and deny writes/deletes through UAC launch.
class Installer {
    std::wstring directory,path;
    HANDLE parent=INVALID_HANDLE_VALUE;
    HANDLE locked=INVALID_HANDLE_VALUE;
    bool owned=false,verified=false;
public:
    Installer()=default;
    Installer(const Installer &)=delete;
    Installer &operator=(const Installer &)=delete;
    ~Installer() {
        if (locked!=INVALID_HANDLE_VALUE) CloseHandle(locked);
        if (owned) DeleteFileW(path.c_str());
        if (parent!=INVALID_HANDLE_VALUE) CloseHandle(parent);
        if (!directory.empty()) RemoveDirectoryW(directory.c_str());
    }
    bool ready() const { return verified; }
    bool fetch(const ReleaseInfo &info,HWND window) {
        std::string sums;
        if (!info.installable() || metadata(info.sums,sums)!=200) return false;
        auto expected=expectedSHA256(sums,info.filename());
        if (expected.empty()) return false;
        if (!prepareDirectory() || !createFile()) return false;
        unsigned last=0;
        if (download(info.installer,installer_limit,[&](const char *buf,DWORD n,size_t total,DWORD length) {
            if (!append(buf,n)) return false;
            if (length) {
                const auto percent=static_cast<unsigned>(total*100/length);
                if (percent!=last) PostMessageW(window,update_progress,percent,0);
                last=percent;
            }
            return true;
        })!=200) return false;
        return verify(expected);
    }

    const std::wstring &filename() const { return path; }
    bool prepareDirectory() {
        if (!directory.empty()) return false;
        wchar_t temp[MAX_PATH];
        DWORD len=GetTempPathW(MAX_PATH,temp);
        BYTE nonce[16];
        if (!len || len>=MAX_PATH ||
            BCryptGenRandom(nullptr,nonce,sizeof(nonce),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0) return false;
        std::wstring name=std::wstring(temp,len)+L"SKey-Update-";
        constexpr wchar_t hex[]=L"0123456789abcdef";
        for (BYTE byte:nonce) {
            name+=hex[byte>>4];
            name+=hex[byte&15];
        }
        if (!CreateDirectoryW(name.c_str(),nullptr)) return false;
        directory.swap(name);
        // Pin the parent against rename or replacement through UAC launch.
        // Attribute-only handles do not participate in sharing checks.
        parent=CreateFileW(directory.c_str(),FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,
                           nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (parent==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(parent,&info) ||
            !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        path=directory+L"\\setup.exe";
        return true;
    }
    bool createFile() {
        if (owned || path.empty()) return false;
        locked=CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (locked==INVALID_HANDLE_VALUE) return false;
        owned=true;
        // A quit during download must not strand a partial executable.
        FILE_DISPOSITION_INFO discard{TRUE};
        return SetFileInformationByHandle(locked,FileDispositionInfo,&discard,sizeof(discard))!=FALSE;
    }
    bool append(const char *buf,DWORD n) {
        DWORD written=0;
        return WriteFile(locked,buf,n,&written,nullptr) && written==n;
    }
    bool verify(const std::string &expected) {
        FILE_DISPOSITION_INFO keep{FALSE};
        if (!FlushFileBuffers(locked) ||
            !SetFileInformationByHandle(locked,FileDispositionInfo,&keep,sizeof(keep))) return false;
        CloseHandle(locked);
        locked=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        BY_HANDLE_FILE_INFORMATION file{};
        verified=locked!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(locked,&file) &&
               !(file.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && file.nNumberOfLinks==1 &&
               verifyInstaller(locked,expected);
        return verified;
    }
    // Only the UAC prompt is left to answer. It blinks in the taskbar unless
    // the window that asked is in front.
    DWORD launch(HWND w) {
        if (!verified) return ERROR_INVALID_STATE;
        SetForegroundWindow(w);
        SHELLEXECUTEINFOW exec{};
        exec.cbSize=sizeof(exec);
        exec.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
        exec.hwnd=w;
        exec.lpVerb=L"runas";
        exec.lpFile=path.c_str();
        exec.lpParameters=L"/S";
        exec.nShow=SW_SHOWNORMAL;
        if (!ShellExecuteExW(&exec)) return GetLastError();
        owned=false;
        return ERROR_SUCCESS;
    }
};

enum class UpdateAction { Background, Manual, Install };
struct UpdateJob {
    HWND window;
    UpdateAction action;
    ReleaseInfo release;
    Installer installer;
    DWORD launched=ERROR_INVALID_STATE;
    std::atomic<bool> done{false};
    static std::shared_ptr<UpdateJob> start(HWND w,UpdateAction action,std::wstring exe,
                                            const ReleaseInfo *update=nullptr) {
        auto job=std::make_shared<UpdateJob>();
        job->window=w;
        job->action=action;
        if (update) job->release=*update;
        std::thread(&UpdateJob::run,job,std::move(exe)).detach();
        return job;
    }
    void run(const std::wstring &exe) {
        try {
            // Launch here, not on the thread of the keyboard hook: Windows waits
            // for that one on every key while the UAC prompt is open.
            if (action!=UpdateAction::Install) release=checkInChild(exe);
            else if (installer.fetch(release,window) && expectUpdate(release.label())) {
                // Present the permission prompt state before entering the secure desktop.
                SendMessageW(window,update_permission,0,0);
                launched=installer.launch(window);
                if (launched!=ERROR_SUCCESS) takeExpectedUpdate();
            }
        } catch (...) { /* Report unavailable or unverified. */ }
        done=true;
        PostMessageW(window,update_result,0,0);
    }
};
}
