#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "updater.hpp"
#include <winhttp.h>
#include <bcrypt.h>
#include <winver.h>
#include <shellapi.h>
#include <shlobj.h>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <cwctype>
#include <limits>
#include <memory>
#include <chrono>
#include <cstdint>
#include <iterator>

namespace updates {
namespace fs=std::filesystem;
namespace {
constexpr wchar_t Repo[]=L"https://github.com/sankvikXD/Planframe/releases/";
constexpr size_t MaxExe=20*1024*1024;
struct InternetHandle{HINTERNET value=nullptr;explicit InternetHandle(HINTERNET p):value(p){}~InternetHandle(){if(value)WinHttpCloseHandle(value);}InternetHandle(const InternetHandle&)=delete;operator HINTERNET() const{return value;}};
struct WinHandle{HANDLE value=nullptr;explicit WinHandle(HANDLE p):value(p){}~WinHandle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}WinHandle(const WinHandle&)=delete;operator HANDLE() const{return value;}};
struct Response{DWORD status=0;std::wstring location;std::vector<BYTE> body;};
bool Parse(const std::wstring& s,Version& v){
    if(s.empty()||s.size()>17)return false;
    size_t i=0;
    for(size_t n=0;n<3;n++){
        const size_t start=i;unsigned part=0;
        while(i<s.size()&&s[i]>=L'0'&&s[i]<=L'9'){part=part*10+(s[i++]-L'0');if(part>65535)return false;}
        if(i==start||(i-start>1&&s[start]==L'0'))return false;v[n]=part;
        if(n<2){if(i>=s.size()||s[i++]!=L'.')return false;}
    }
    return i==s.size();
}
bool Same(const std::wstring& a,const std::wstring& b){return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;}
bool AllowedHost(const std::wstring& h){return Same(h,L"github.com")||Same(h,L"release-assets.githubusercontent.com")||Same(h,L"objects.githubusercontent.com")||Same(h,L"github-releases.githubusercontent.com");}
Response Get(const std::wstring& url,size_t limit){
    URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);
    parts.dwSchemeLength=parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=parts.dwUserNameLength=parts.dwPasswordLength=DWORD(-1);
    if(!WinHttpCrackUrl(url.c_str(),0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||parts.nPort!=443||parts.dwUserNameLength||parts.dwPasswordLength)throw std::runtime_error("Invalid HTTPS update URL");
    std::wstring host(parts.lpszHostName,parts.dwHostNameLength),path(parts.lpszUrlPath,parts.dwUrlPathLength);
    if(parts.dwExtraInfoLength)path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
    if(!AllowedHost(host))throw std::runtime_error("Unexpected update host");
    if(path.empty())path=L"/";
    InternetHandle session(WinHttpOpen(L"Planframe/1.2.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    if(!session.value)throw std::runtime_error("Unable to start update connection");
    WinHttpSetTimeouts(session,5000,5000,10000,15000);
    InternetHandle connection(WinHttpConnect(session,host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0));
    if(!connection.value)throw std::runtime_error("Unable to connect to GitHub");
    InternetHandle request(WinHttpOpenRequest(connection,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    if(!request.value)throw std::runtime_error("Unable to open update request");
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy)))throw std::runtime_error("Unable to set secure redirect policy");
    if(!WinHttpSendRequest(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(request,nullptr))throw std::runtime_error("GitHub update connection failed");
    Response response;DWORD size=sizeof(response.status);
    if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&response.status,&size,WINHTTP_NO_HEADER_INDEX))throw std::runtime_error("GitHub response error");
    if(response.status==301||response.status==302||response.status==303||response.status==307||response.status==308){
        size=0;WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,nullptr,&size,WINHTTP_NO_HEADER_INDEX);
        if(!size||size>32768)throw std::runtime_error("Invalid release redirect");
        std::vector<wchar_t> location(size/sizeof(wchar_t)+1);
        if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,location.data(),&size,WINHTTP_NO_HEADER_INDEX))throw std::runtime_error("Missing release redirect");
        response.location=location.data();if(response.location.rfind(L"/",0)==0&&response.location.rfind(L"//",0)!=0)response.location=L"https://"+host+response.location;
        return response;
    }
    if(response.status!=200||!limit) return response;
    BYTE buffer[32768];
    for(;;){DWORD count=0;if(!WinHttpReadData(request,buffer,sizeof(buffer),&count))throw std::runtime_error("Update download interrupted");
        if(!count)break;if(response.body.size()+count>limit)throw std::runtime_error("Update exceeds size limit");response.body.insert(response.body.end(),buffer,buffer+count);}
    return response;
}
std::vector<BYTE> Download(std::wstring url,size_t limit){
    for(int redirects=0;redirects<6;redirects++){
        const auto response=Get(url,limit);
        if(response.status==200){if(response.body.empty())throw std::runtime_error("Empty release asset");return response.body;}
        if(response.location.empty())throw std::runtime_error("Release asset unavailable");
        url=response.location;
    }
    throw std::runtime_error("Too many release redirects");
}
Release Latest(){
    auto r=Get(std::wstring(Repo)+L"latest",0);
    const std::wstring prefix=std::wstring(Repo)+L"tag/v";
    if(r.location.rfind(prefix,0)!=0)throw std::runtime_error("Unexpected latest release redirect");
    Version v{};const auto text=r.location.substr(prefix.size());if(!Parse(text,v))throw std::runtime_error("Release version not supported");
    return {v,L"v"+Format(v)};
}
bool IsHex(wchar_t c){return (c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F');}
std::wstring Lower(std::wstring s){for(auto& c:s)c=static_cast<wchar_t>(std::towlower(c));return s;}
std::wstring ParseChecksum(const std::vector<BYTE>& bytes){
    std::string text(bytes.begin(),bytes.end());if(text.size()<66||text.size()>2048)throw std::runtime_error("Invalid SHA-256 checksum file");
    while(!text.empty()&&(text.back()=='\r'||text.back()=='\n'))text.pop_back();
    auto name=text.substr(64);while(!name.empty()&&(name.front()==' '||name.front()=='\t'))name.erase(name.begin());if(!name.empty()&&name.front()=='*')name.erase(name.begin());
    if(name!="Planframe.exe")throw std::runtime_error("Checksum filename mismatch");
    std::wstring hash(text.begin(),text.begin()+64);
    if(!std::all_of(hash.begin(),hash.end(),IsHex))throw std::runtime_error("Invalid SHA-256 value");
    return Lower(hash);
}
std::wstring Hash(const std::vector<BYTE>& bytes){
    BCRYPT_ALG_HANDLE alg=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)throw std::runtime_error("SHA-256 unavailable");
    BYTE digest[32]{};
    auto status=BCryptHash(alg,nullptr,0,const_cast<BYTE*>(bytes.data()),static_cast<ULONG>(bytes.size()),digest,sizeof(digest));
    BCryptCloseAlgorithmProvider(alg,0);
    if(status<0)throw std::runtime_error("SHA-256 verification failed");
    constexpr wchar_t hex[]=L"0123456789abcdef";std::wstring out;out.reserve(64);
    for(const BYTE b:digest){out.push_back(hex[b>>4]);out.push_back(hex[b&15]);}return out;
}
std::vector<BYTE> Read(const fs::path& path){
    std::error_code ec;auto size=fs::file_size(path,ec);if(ec||!size||size>MaxExe)throw std::runtime_error("Invalid executable size");
    std::vector<BYTE> bytes(static_cast<size_t>(size));std::ifstream input(path,std::ios::binary);
    input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if(!input)throw std::runtime_error("Unable to read executable");return bytes;
}
bool IsX64(const std::vector<BYTE>& bytes){
    if(bytes.size()<sizeof(IMAGE_DOS_HEADER))return false;
    IMAGE_DOS_HEADER dos{};std::memcpy(&dos,bytes.data(),sizeof(dos));
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||static_cast<size_t>(dos.e_lfanew)>bytes.size()||bytes.size()-static_cast<size_t>(dos.e_lfanew)<sizeof(IMAGE_NT_HEADERS64))return false;
    IMAGE_NT_HEADERS64 nt{};std::memcpy(&nt,bytes.data()+dos.e_lfanew,sizeof(nt));
    return nt.Signature==IMAGE_NT_SIGNATURE&&nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC;
}
bool VersionMatches(const fs::path& path,const Version& v){
    DWORD ignored=0;DWORD size=GetFileVersionInfoSizeW(path.c_str(),&ignored);if(!size)return false;
    std::vector<BYTE> data(size);if(!GetFileVersionInfoW(path.c_str(),0,size,data.data()))return false;
    VS_FIXEDFILEINFO* info=nullptr;UINT length=0;
    if(!VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&info),&length)||length<sizeof(*info)||info->dwSignature!=VS_FFI_SIGNATURE)return false;
    if(Version{HIWORD(info->dwFileVersionMS),LOWORD(info->dwFileVersionMS),HIWORD(info->dwFileVersionLS)}!=v||LOWORD(info->dwFileVersionLS)!=0)return false;
    wchar_t* name=nullptr;
    return VerQueryValueW(data.data(),L"\\StringFileInfo\\040904b0\\ProductName",reinterpret_cast<void**>(&name),&length)&&name&&std::wstring(name)==L"Planframe";
}
bool Verify(const fs::path& path,const Release& release,const std::wstring& sha){
    try{const auto bytes=Read(path);return IsX64(bytes)&&Hash(bytes)==sha&&VersionMatches(path,release.version);}catch(...){return false;}
}
fs::path Self(){
    std::vector<wchar_t> path(32768);DWORD n=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!n||n>=path.size())throw std::runtime_error("Unable to locate Planframe");return fs::path(std::wstring(path.data(),n));
}
fs::path UpdateRoot(){
    PWSTR local=nullptr;if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local)))throw std::runtime_error("Unable to locate update folder");
    fs::path root=fs::path(local)/L"Planframe"/L"Updates";CoTaskMemFree(local);return root;
}
void Write(const fs::path& path,const std::vector<BYTE>& bytes){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));out.close();if(!out)throw std::runtime_error("Unable to write update");
}
fs::path SessionPath(const fs::path& root){
    fs::create_directories(root);
    for(unsigned attempt=0;attempt<20;attempt++){auto p=root/(L"session-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(attempt));std::error_code ec;if(fs::create_directory(p,ec))return p;if(ec&&ec!=std::errc::file_exists)throw std::runtime_error("Unable to create update folder");}
    throw std::runtime_error("Unable to reserve update folder");
}
void RemoveSession(const fs::path& p) {
    // Remove only the updater's own fixed filenames; never recursively delete user paths.
    std::error_code ec;fs::remove(p/L"candidate.exe",ec);fs::remove(p/L"Updater.exe",ec);fs::remove(p,ec);
}
std::wstring Quote(const std::wstring& s){ // Windows paths cannot contain double quotes.
    return L"\""+s+L"\"";
}
bool ReplaceVerified(const fs::path& target,const fs::path& source,const Release& release,const std::wstring& sha){
    if(!Verify(source,release,sha))return false;
    auto temporary=target;temporary+=L".planframe-update-"+std::to_wstring(GetCurrentProcessId())+L".tmp";
    if(!CopyFileW(source.c_str(),temporary.c_str(),TRUE))return false;
    if(!Verify(temporary,release,sha)){DeleteFileW(temporary.c_str());return false;}
    for(int attempt=0;attempt<30;attempt++){
        if(MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        const DWORD error=GetLastError();if(error!=ERROR_SHARING_VIOLATION&&error!=ERROR_ACCESS_DENIED&&error!=ERROR_LOCK_VIOLATION)break;
        Sleep(100);
    }
    DeleteFileW(temporary.c_str());return false;
}
bool Start(const fs::path& path,std::wstring args){
    std::wstring cmd=Quote(path.wstring())+args;
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,path.parent_path().c_str(),&si,&pi))return false;
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return true;
}
Result Error(const std::exception& e){const std::string message=e.what();return {Result::Error,{},{},std::wstring(message.begin(),message.end())};}
}
std::wstring Format(const Version& v){return std::to_wstring(v[0])+L"."+std::to_wstring(v[1])+L"."+std::to_wstring(v[2]);}
Result Check(){try{const auto latest=Latest();return {latest.version>Current?Result::Available:Result::CurrentVersion,latest,{},{}};}catch(const std::exception& e){return Error(e);}}
Result Stage(const Release& release,const fs::path& root){
    fs::path folder;
    try{
        const std::wstring tag=L"v"+Format(release.version);if(release.tag!=tag)throw std::runtime_error("Release version mismatch");
        const auto base=std::wstring(Repo)+L"download/"+tag+L"/";
        const auto sha=ParseChecksum(Download(base+L"SHA256SUMS.txt",2048));
        const auto bytes=Download(base+L"Planframe.exe",MaxExe);
        if(!IsX64(bytes)||Hash(bytes)!=sha)throw std::runtime_error("Downloaded EXE failed SHA-256 or architecture verification");
        folder=SessionPath(root);const auto candidate=folder/L"candidate.exe";
        Write(candidate,bytes);if(!Verify(candidate,release,sha))throw std::runtime_error("Downloaded EXE version or checksum mismatch");
        return {Result::Ready,release,{release,folder,sha},{}};
    }catch(const std::exception& e){if(!folder.empty())RemoveSession(folder);return Error(e);}
}
bool LaunchHelper(const Staged& staged,bool restart){
    try{
        if(staged.release.version<=Current||!Same(staged.folder.parent_path().wstring(),UpdateRoot().wstring()))return false;
        const auto target=Self(),candidate=staged.folder/L"candidate.exe",helper=staged.folder/L"Updater.exe";
        if(!Verify(candidate,staged.release,staged.sha)||!VersionMatches(target,Current))return false;
        if(!CopyFileW(target.c_str(),helper.c_str(),FALSE))return false;
        HANDLE inherited=nullptr;
        if(!DuplicateHandle(GetCurrentProcess(),GetCurrentProcess(),GetCurrentProcess(),&inherited,SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,TRUE,0))return false;
        WinHandle parent(inherited);
        SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);
        std::vector<BYTE> buffer(size);auto list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
        if(!InitializeProcThreadAttributeList(list,1,0,&size))return false;
        if(!UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,&inherited,sizeof(inherited),nullptr,nullptr)){DeleteProcThreadAttributeList(list);return false;}
        STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.lpAttributeList=list;
        std::wstring cmd=Quote(helper.wstring())+L" --apply-update "+std::to_wstring(reinterpret_cast<uintptr_t>(inherited))+L" "+Quote(target.wstring())+L" "+Format(staged.release.version)+L" "+staged.sha+(restart?L" restart":L" exit");
        PROCESS_INFORMATION pi{};
        const BOOL ok=CreateProcessW(helper.c_str(),cmd.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT,nullptr,staged.folder.c_str(),&si.StartupInfo,&pi);
        DeleteProcThreadAttributeList(list);if(ok){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}return ok!=FALSE;
    }catch(...){return false;}
}
int ApplyHelper(int argc,wchar_t** argv){
    if(argc!=7)return 1;
    auto fail=[](){MessageBoxW(nullptr,L"Planframe could not install the update. The previous executable has been kept. You can download the latest version from GitHub Releases.",L"Planframe update",MB_OK|MB_ICONWARNING);return 1;};
    try{
        const auto self=Self(),folder=self.parent_path();
        if(!Same(self.filename().wstring(),L"Updater.exe")||!Same(folder.parent_path().wstring(),UpdateRoot().wstring())||folder.filename().wstring().rfind(L"session-",0)!=0)return 1;
        const std::wstring handleText=argv[2];if(handleText.empty()||handleText.size()>20||!std::all_of(handleText.begin(),handleText.end(),[](wchar_t c){return c>=L'0'&&c<=L'9';}))return 1;
        auto raw=std::stoull(handleText);if(raw>std::numeric_limits<uintptr_t>::max())return 1;WinHandle parent(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(raw)));
        if(!parent.value||parent.value==INVALID_HANDLE_VALUE||!GetProcessId(parent))return 1;
        fs::path target=argv[3];Release release;std::wstring sha=Lower(argv[5]);bool restart=std::wstring(argv[6])==L"restart";
        if(!target.is_absolute()||!Parse(argv[4],release.version)||release.version<=Current||sha.size()!=64||!std::all_of(sha.begin(),sha.end(),IsHex))return 1;
        release.tag=L"v"+Format(release.version);
        // Verify the exact original path against the inherited parent process when Windows still exposes it.
        wchar_t image[32768];DWORD length=static_cast<DWORD>(std::size(image));
        if(QueryFullProcessImageNameW(parent,0,image,&length)&&!Same(std::wstring(image,length),target.wstring()))return 1;
        if(!VersionMatches(target,Current)||!Verify(folder/L"candidate.exe",release,sha))return fail();
        if(WaitForSingleObject(parent,30000)!=WAIT_OBJECT_0)return fail();
        if(!ReplaceVerified(target,folder/L"candidate.exe",release,sha))return fail();
        std::error_code ec;fs::remove(folder/L"candidate.exe",ec);
        if(restart&&!Start(target,L"")){MessageBoxW(nullptr,L"Planframe was updated. Open it again manually.",L"Planframe update",MB_OK|MB_ICONINFORMATION);}
        return 0;
    }catch(...){return fail();}
}
void CleanOldSessions(const fs::path& root){
    std::error_code ec;if(!fs::exists(root,ec))return;
    const auto now=fs::file_time_type::clock::now();
    for(fs::directory_iterator it(root,ec),end;!ec&&it!=end;it.increment(ec)){
        const auto p=it->path();std::error_code attr;
        if(p.filename().wstring().rfind(L"session-",0)!=0||!it->is_directory(attr)||it->is_symlink(attr)||(GetFileAttributesW(p.c_str())&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        const auto modified=fs::last_write_time(p,attr);if(!attr&&now-modified>std::chrono::hours(24))RemoveSession(p);
    }
}
int SelfTest(){
    fs::path folder;
    std::ofstream log;
    try{
        log.open(Self().parent_path()/L"updater-test.log",std::ios::trunc);
        Version v{};if(!Parse(L"1.10.2",v)||v<=Version{1,2,0}||Parse(L"1.2.0-beta",v)||Parse(L"99999999.0.0",v)){log<<"Version parsing failed";return 10;}
        if(Hash({'a','b','c'})!=L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"){log<<"SHA-256 vector failed";return 11;}
        auto latest=Latest();log<<"Release lookup succeeded. Downloading and verifying.\n";log.flush();
        // Exercise the real public download/verification path and atomically replace a disposable copy.
        auto staged=Stage(latest,UpdateRoot());if(staged.kind!=Result::Ready){log<<std::string(staged.error.begin(),staged.error.end());return 12;}folder=staged.staged.folder;
        log<<"Download, SHA-256, x64, and version verification passed.\n";
        auto target=folder/L"test-target.exe";if(!CopyFileW(Self().c_str(),target.c_str(),TRUE)){log<<"Test target copy failed";return 13;}
        const auto bad=std::wstring(64,L'0');if(ReplaceVerified(target,folder/L"candidate.exe",latest,bad)||!VersionMatches(target,Current)){log<<"Invalid checksum refusal failed";return 14;}
        if(!ReplaceVerified(target,folder/L"candidate.exe",latest,staged.staged.sha)||!Verify(target,latest,staged.staged.sha)){log<<"Isolated verified replacement failed";return 15;}
        log<<"Invalid checksum refused; isolated atomic replacement succeeded.\n";
        std::error_code ec;fs::remove(target,ec);RemoveSession(folder);return 0;
    }catch(const std::exception& e){log<<e.what();if(!folder.empty())RemoveSession(folder);return 16;}
}
}
