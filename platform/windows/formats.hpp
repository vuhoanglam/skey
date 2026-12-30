#pragma once
#include <array>
#include <map>
#include <string>
#include <utility>
#include "skey.h"

// Value-only settings logic, shared with portable regression tests.
namespace sk_win {
inline std::wstring lowercase(std::wstring s) {
    for (auto &c:s) if (c>=L'A' && c<=L'Z') c+=L'a'-L'A';
    return s;
}

inline std::wstring baseName(const std::wstring &path) {
    auto sep=path.find_last_of(L"\\/");
    return lowercase(sep==std::wstring::npos?path:path.substr(sep+1));
}

inline bool game(const std::wstring &exe,const std::wstring &path) {
    if (exe.empty()) return false;
    for (const wchar_t *known : {L"league of legends.exe",L"valorant-win64-shipping.exe",
        L"cs2.exe",L"dota2.exe",L"gta5.exe",L"wow.exe",L"wowclassic.exe",L"genshinimpact.exe",
        L"overwatch.exe",L"eldenring.exe",L"minecraft.windows.exe",L"robloxplayerbeta.exe"})
        if (exe==known) return true;
    constexpr wchar_t suffix[]=L"-win64-shipping.exe";
    constexpr size_t n=sizeof(suffix)/sizeof(*suffix)-1;
    if (exe.size()>n && exe.compare(exe.size()-n,n,suffix)==0) return true;
    return baseName(path)==exe && (path.find(L"\\steamapps\\common\\")!=std::wstring::npos ||
                                   path.find(L"\\xboxgames\\")!=std::wstring::npos);
}

using Macros = std::map<std::wstring,std::wstring>;
inline constexpr size_t max_macros = 4096;
inline bool validMacro(const std::wstring &key,const std::wstring &body) {
    if (key.empty() || key.size()>SK_CAPACITY || body.empty() || body.size()>1024 ||
        body.find(L'\0')!=std::wstring::npos) return false;
    for (wchar_t c:key) if (!((c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') ||
                              (c>=L'0' && c<=L'9'))) return false;
    size_t units=0;
    for (size_t i=0;i<body.size();++i) {
        const auto c=static_cast<uint32_t>(body[i]);
        if (c>0x10ffff || (c>=0xdc00 && c<=0xdfff)) return false;
        if (c>=0xd800 && c<=0xdbff) {
            if (++i==body.size() || body[i]<0xdc00 || body[i]>0xdfff) return false;
            ++units;
        }
        units+=c>0xffff ? 2 : 1;
    }
    return units<=1024;
}

inline std::wstring trim(std::wstring s) {
    auto first=s.find_first_not_of(L" \t\r\n");
    if (first==std::wstring::npos) return {};
    return s.substr(first,s.find_last_not_of(L" \t\r\n")-first+1);
}

// Imports are all-or-nothing. Preserve literal whitespace in replacements.
inline bool parseMacros(const std::wstring &text,Macros &out,size_t &line) {
    Macros staged;
    line=0;
    size_t offset=!text.empty() && text.front()==0xfeff ? 1 : 0;
    while (offset<text.size()) {
        ++line;
        auto end=text.find(L'\n',offset);
        auto row=text.substr(offset,end-offset);
        offset=end==std::wstring::npos?text.size():end+1;
        if (!row.empty() && row.back()==L'\r') row.pop_back();
        auto stripped=trim(row);
        if (stripped.empty() || stripped[0]==L';' || stripped[0]==L'#' ||
            (stripped[0]==L'[' && stripped.back()==L']')) continue;
        row.erase(0,row.find_first_not_of(L" \t"));
        auto delim=row.find_first_of(L":\t=");
        if (delim==std::wstring::npos) return false;
        auto key=lowercase(trim(row.substr(0,delim)));
        std::wstring body;
        for (size_t i=delim+1;i<row.size();++i) {
            if (row[i]==L'\\' && i+1<row.size()) {
                if (row[i+1]==L'n') { body+=L'\n'; ++i; continue; }
                if (row[i+1]==L'\\') { body+=L'\\'; ++i; continue; }
            }
            body+=row[i];
        }
        if (!validMacro(key,body)) return false;
        staged[key]=std::move(body);
        if (staged.size()>max_macros) return false;
    }
    if (staged.empty()) return false;
    out=std::move(staged);
    return true;
}

inline std::wstring exportMacros(const Macros &entries) {
    std::wstring out;
    for (const auto &entry:entries) {
        out+=entry.first;
        out+=L':';
        for (wchar_t c:entry.second) {
            if (c==L'\r') continue; // native multiline editor uses CRLF
            if (c==L'\n') out+=L"\\n";
            else {
                if (c==L'\\') out+=L'\\';
                out+=c;
            }
        }
        out+=L'\n';
    }
    return out;
}

enum class UpdateStatus { Unavailable, Current, NewVersion };
inline constexpr std::array<unsigned,3> current_version{0,6,2};

inline UpdateStatus versionStatus(const std::string &tag) {
    size_t pos=!tag.empty() && tag.front()=='v' ? 1 : 0;
    std::array<unsigned,3> parts{};
    for (unsigned i=0;i<3;++i) {
        if (i && (pos==tag.size() || tag[pos++]!='.')) return UpdateStatus::Unavailable;
        auto start=pos;
        while (pos<tag.size() && tag[pos]>='0' && tag[pos]<='9') {
            if (pos-start>=6) return UpdateStatus::Unavailable;
            parts[i]=parts[i]*10+(tag[pos++]-'0');
        }
        if (start==pos || (pos-start>1 && tag[start]=='0')) return UpdateStatus::Unavailable;
    }
    if (pos!=tag.size()) return UpdateStatus::Unavailable;
    return parts>current_version?UpdateStatus::NewVersion:UpdateStatus::Current;
}

inline constexpr size_t installer_limit=128*1024*1024, metadata_limit=512*1024;
struct ReleaseInfo {
    UpdateStatus status=UpdateStatus::Unavailable;
    std::string version;
    std::wstring installer,sums;
    std::string filename() const { return "SKey-"+version+"-Windows-x64.exe"; }
    std::wstring label() const { return L"SKey v"+std::wstring(version.begin(),version.end()); }
    bool installable() const {
        return status==UpdateStatus::NewVersion && !installer.empty() && !sums.empty();
    }
};

// Split the literal authority ourselves. WinHTTP receives only the checked
// host and origin-form target; signed redirect queries are kept verbatim.
inline bool githubURL(const std::wstring &url,std::wstring &host,std::wstring &target) {
    if (url.compare(0,8,L"https://") || url.size()>16384) return false;
    for (auto c:url) if (c<=32 || c>=127 || c==L'\\' || c==L'#') return false;
    auto slash=url.find(L'/',8);
    if (slash==std::wstring::npos) return false;
    host=url.substr(8,slash-8);
    if (host!=L"github.com" && host!=L"objects.githubusercontent.com" &&
        host!=L"release-assets.githubusercontent.com" && host!=L"api.github.com") return false;
    target=url.substr(slash);
    auto path=target.substr(0,target.find(L'?'));
    return path.size()>1 && path.find(L"//")==std::wstring::npos &&
        path.find(L'%')==std::wstring::npos && (path+L"/").find(L"/../")==std::wstring::npos &&
        (path+L"/").find(L"/./")==std::wstring::npos;
}

// sha256sum emits two spaces (text) or " *" (binary). Require one exact
// filename, never a substring, path suffix or ambiguous second digest.
inline std::string expectedSHA256(const std::string &sums,const std::string &filename) {
    std::string digest;
    for (size_t start=0;start<sums.size();) {
        auto end=sums.find('\n',start);
        auto line=sums.substr(start,end-start);
        start=end==std::string::npos?sums.size():end+1;
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.size()!=66+filename.size() || line.compare(66,filename.size(),filename) ||
            line[64]!=' ' || (line[65]!=' ' && line[65]!='*')) continue;
        if (!digest.empty()) return {};
        digest=line.substr(0,64);
        for (char &c:digest) {
            if (c>='A' && c<='F') c+='a'-'A';
            if (!(c>='0' && c<='9') && !(c>='a' && c<='f')) return {};
        }
    }
    return digest;
}
}
