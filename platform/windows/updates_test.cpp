#include "updates.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>

using namespace sk_win;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
const std::string abc="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const std::string file="SKey-0.10.1-Windows-x64.exe";
const std::string base="https://github.com/vuhoanglam/skey/releases/download/v0.10.1/";

static ReleaseInfo release(std::string prefix=base,std::string name=file,std::string size="3") {
    return parseRelease(R"({"author":{"tag_name":"v1.0.0"},"tag_name":"v0.10.1","assets":[)"
        R"({"name":"other"},{"name":"SHA256SUMS.txt","browser_download_url":")"+base+
        R"(SHA256SUMS.txt"},{"name":")"+name+R"(","size":)"+size+
        R"(,"browser_download_url":")"+prefix+file+R"("}]})");
}

int main(int argc,char **argv) {
    if (argc!=2) return 2;
    std::string test=argv[1];
    if (test=="--check-update") return writeUpdateResult(release());
    if (test=="release") {
        auto info=release();
        CHECK(info.installable() && info.version=="0.10.1" && info.filename()==file);
        CHECK(info.installer==L"https://github.com/vuhoanglam/skey/releases/download/v0.10.1/SKey-0.10.1-Windows-x64.exe");
        CHECK(info.sums==L"https://github.com/vuhoanglam/skey/releases/download/v0.10.1/SHA256SUMS.txt");
        CHECK(!release(base,"../"+file).installable());
        CHECK(!release(base,"SKey-1.0.0-Windows-x64.exe").installable());
        CHECK(!release(base,file,"134217729").installable());
        auto tag=std::string(R"({"tag_name":"v0.7.0"})");
        tag.resize(metadata_limit,' ');
        CHECK(parseRelease(tag).status==UpdateStatus::NewVersion);
        CHECK(parseRelease(tag+" ").status==UpdateStatus::Unavailable);
        CHECK(parseRelease(R"({"tag_name":"v1.2.3","draft":true})").status==UpdateStatus::Unavailable);
        CHECK(parseRelease(R"({"tag_name":"v0.06.0"})").status==UpdateStatus::Unavailable);
        CHECK(parseRelease(R"({"tag_name":"v0.4.20"})").status==UpdateStatus::Current);
        CHECK(parseRelease(R"({"tag_name":"v0.6.1"})").status==UpdateStatus::Current);
        CHECK(parseRelease(R"({"tag_name":"v0.7.0"})").status==UpdateStatus::NewVersion);
        CHECK(parseRelease(R"({"tag_name":"v0.7.0","prerelease":true})").status==UpdateStatus::Unavailable);
        CHECK(parseRelease(R"({"tag_name":"v0.7.0-rc"})").status==UpdateStatus::Unavailable);
        CHECK(parseRelease(R"({"message":"Not Found"})").status==UpdateStatus::Unavailable);
    } else if (test=="child") {
        const auto header=std::string("NEW\t0.10.1\tv0.10.1\t");
        const auto assets=base+file+"\t"+base+"SHA256SUMS.txt\n";
        CHECK(updateLine(release())==header+assets);
        CHECK(updateLine({})=="NONE\n");
        CHECK(parseUpdateLine("NONE\n").status==UpdateStatus::Unavailable);
        CHECK(parseUpdateLine("CURRENT\n").status==UpdateStatus::Current);
        CHECK(updateLine(parseUpdateLine("CURRENT\n"))=="CURRENT\n");
        auto missing=parseUpdateLine(header+"\t\n");
        CHECK(missing.status==UpdateStatus::NewVersion && missing.version=="0.10.1" && !missing.installable());
        for (auto line:{header+assets+"NONE\n",header+assets.substr(0,assets.size()-1),
                        header+"https://example.org/"+file+"\t\n",header+base+"wrong.exe\t\n",
                        "NEW\t0.10.1\tv0.10.2\t"+assets,"NEW\t0.1.0\tv0.1.0\t"+assets,
                        header+base+file+"\t"+base+"SHA256SUMS.txt\t\n"})
            CHECK(parseUpdateLine(line).status==UpdateStatus::Unavailable);
        UpdateJob job{};
        job.action=UpdateAction::Background;
        job.run(std::filesystem::absolute(argv[0]).wstring());
        const auto &info=job.release;
        CHECK(job.done && info.installable() && info.version=="0.10.1");
        CHECK(info.installer==release().installer && info.sums==release().sums);
    } else if (test=="urls") {
        CHECK(!release("http://github.com/").installable());
        CHECK(!release("https://github.com.evil.test/").installable());
        CHECK(!release(base+"../").installable());
        std::wstring host,target;
        CHECK(githubURL(L"https://release-assets.githubusercontent.com/asset?sig=a%2Fb",host,target));
        CHECK(host==L"release-assets.githubusercontent.com" && target==L"/asset?sig=a%2Fb");
        for (auto url:{L"http://github.com/x",L"https://github.com:80/x",L"https://github.com@evil.test/x",
                       L"https://github.com/%2E%2e/x",L"https://github.com/../x",L"https://github.com\\@evil.test/x"})
            CHECK(!githubURL(url,host,target));
    } else if (test=="checksum") {
        auto line=abc+"  "+file+"\r\n";
        CHECK(expectedSHA256(abc+"  other\n"+line,file)==abc);
        CHECK(expectedSHA256(abc+" *"+file,file)==abc);
        CHECK(expectedSHA256("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  "+file,file)==abc);
        CHECK(expectedSHA256(line+line,file).empty());
        CHECK(expectedSHA256(line,file.substr(1)).empty());
        CHECK(expectedSHA256("g"+line.substr(1),file).empty());
        CHECK(expectedSHA256(line.substr(1),file).empty());
    } else if (test=="cng") {
        namespace fs=std::filesystem;
        fs::path stale,path,retry;
        {
            Installer collision;
            CHECK(collision.prepareDirectory());
            stale=collision.filename();
            CHECK(fs::equivalent(stale.parent_path().parent_path(),fs::temp_directory_path()));
            CHECK(stale.parent_path().filename().wstring().find(L"SKey-Update-")==0);
            auto dir=stale.parent_path();
            auto moved=dir.wstring()+L"-moved";
            CHECK(!MoveFileW(dir.c_str(),moved.c_str()));
            HANDLE existing=CreateFileW(stale.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
            CHECK(existing!=INVALID_HANDLE_VALUE && CloseHandle(existing));
            CHECK(!collision.createFile());
        }
        CHECK(fs::exists(stale)); // a file we did not create must survive
        {
            Installer installer;
            CHECK(installer.prepareDirectory() && installer.createFile() && installer.append("abc",3));
            path=installer.filename();
            CHECK(path.parent_path()!=stale.parent_path());
            CHECK(installer.verify(abc) && installer.ready());
            CHECK(!DeleteFileW(path.c_str())); // pinned until launch or cancellation
            CHECK(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr)==INVALID_HANDLE_VALUE);
            Installer wrong;
            CHECK(wrong.prepareDirectory() && wrong.createFile() && wrong.append("abd",3));
            retry=wrong.filename();
            CHECK(retry.parent_path()!=path.parent_path());
            CHECK(!wrong.verify(abc) && !wrong.ready());
        }
        CHECK(!fs::exists(path.parent_path()) && !fs::exists(retry.parent_path()));
        {
            Installer interrupted;
            CHECK(interrupted.prepareDirectory() && interrupted.createFile() && interrupted.append("ab",2));
            path=interrupted.filename();
        }
        CHECK(!fs::exists(path.parent_path()));
        CHECK(fs::remove(stale) && fs::remove(stale.parent_path()));
    } else return 2;
}
