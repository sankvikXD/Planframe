#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <filesystem>
#include <string>
#include <memory>
#include <fstream>
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <cwchar>
#include <thread>
#include <optional>
#include "updater.hpp"
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

namespace {
constexpr wchar_t Origin[] = L"https://planframe.invalid/";
constexpr wchar_t Home[] = L"https://planframe.invalid/index.html";
constexpr wchar_t ClassName[] = L"PlanframeWindow";
constexpr UINT SaveMessage = WM_APP + 1, CloseMessage = WM_APP + 2, UpdateMessage = WM_APP + 3;
HINSTANCE instance;
HWND window;
ComPtr<ICoreWebView2Environment> environment;
ComPtr<ICoreWebView2Controller> controller;
ComPtr<ICoreWebView2> webview;
std::filesystem::path dataPath;
HANDLE singleInstance = nullptr;
bool smoke = false, closing = false, saving = false;
int resultCode = 0;
std::wstring pendingSave;
bool updateInitialized=false,updateBusy=false,autoUpdate=false,manualUpdate=false,restartUpdate=false,savedBeforeClose=false;
std::optional<updates::Release> availableUpdate;
std::optional<updates::Staged> stagedUpdate;
struct Asset { const wchar_t* name; int id; const wchar_t* type; };
const Asset assets[]={
    {L"index.html",101,L"text/html; charset=utf-8"},
    {L"style.css",102,L"text/css; charset=utf-8"},
    {L"app.js",103,L"text/javascript; charset=utf-8"},
    {L"export.js",104,L"text/javascript; charset=utf-8"}
};

void Finish(int code) {
    resultCode=code;
    if(window && IsWindow(window)) PostMessageW(window, CloseMessage, 0, 0);
    else PostQuitMessage(code);
}
void Fail(const wchar_t* message, HRESULT hr) {
    wchar_t error[32]; swprintf_s(error,L"\nError: 0x%08X",static_cast<unsigned>(hr));
    if(!smoke) MessageBoxW(window,(std::wstring(message)+error).c_str(),L"Planframe",MB_OK|MB_ICONERROR);
    Finish(1);
}
void ApplyCaptionTheme(HWND hwnd) {
    // Keep Windows' native caption, snap layouts and caption buttons.
    HIGHCONTRASTW contrast{}; contrast.cbSize=sizeof(contrast);
    const bool highContrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0)
        && (contrast.dwFlags&HCF_HIGHCONTRASTON);
    const BOOL dark=highContrast?FALSE:TRUE;
    // Windows 11 supports 20; older Windows 10 builds used 19.
    if(FAILED(DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark))))
        DwmSetWindowAttribute(hwnd,19,&dark,sizeof(dark));
    // Explicit caption color also works when Windows is set to light mode (Windows 11).
    const COLORREF caption=highContrast?DWMWA_COLOR_DEFAULT:RGB(17,30,51);
    const COLORREF text=highContrast?DWMWA_COLOR_DEFAULT:RGB(229,237,249);
    DwmSetWindowAttribute(hwnd,DWMWA_CAPTION_COLOR,&caption,sizeof(caption));
    DwmSetWindowAttribute(hwnd,DWMWA_TEXT_COLOR,&text,sizeof(text));
}
void Resize() {
    if(controller && window) { RECT rect{}; GetClientRect(window,&rect); controller->put_Bounds(rect); }
}
std::string Utf8(const std::wstring& text) {
    if(text.empty()) return {};
    int len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    if(len<=0) throw std::runtime_error("Invalid UTF-16");
    std::string bytes(len,'\0');
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),bytes.data(),len,nullptr,nullptr)) throw std::runtime_error("UTF-8 conversion failed");
    return bytes;
}
void ReportSave(const wchar_t* state) {
    if(webview) webview->PostWebMessageAsString(state);
}
void SaveFile() {
    if(!saving) return;
    std::wstring message=std::move(pendingSave); pendingSave.clear();
    auto split=message.find(L'\n');
    if(split==std::wstring::npos){saving=false;ReportSave(L"save-error");return;}
    std::wstring filename=message.substr(0,split), content=message.substr(split+1);
    const bool markdown=filename.size()>=3 && filename.substr(filename.size()-3)==L".md";
    const bool plan=filename.size()>=4 && filename.substr(filename.size()-4)==L".pln";
    if((!markdown&&!plan)||filename.size()>120||filename.find_first_of(L"\\/:*?\"<>|\r\n")!=std::wstring::npos) {
        saving=false;ReportSave(L"save-error");return;
    }
    const wchar_t* extension=markdown?L"md":L"pln";
    ComPtr<IFileSaveDialog> dialog;
    HRESULT hr=CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog));
    if(SUCCEEDED(hr)) {
        COMDLG_FILTERSPEC filter{markdown?L"Markdown document":L"Planframe project",markdown?L"*.md":L"*.pln"};
        dialog->SetFileTypes(1,&filter); dialog->SetDefaultExtension(extension);
        dialog->SetFileName(filename.c_str());
        FILEOPENDIALOGOPTIONS options{};
        dialog->GetOptions(&options);
        dialog->SetOptions(options|FOS_FORCEFILESYSTEM|FOS_OVERWRITEPROMPT|FOS_PATHMUSTEXIST);
        hr=dialog->Show(window);
        if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED)){saving=false;ReportSave(L"save-cancel");return;}
        if(SUCCEEDED(hr)) {
            ComPtr<IShellItem> item;
            hr=dialog->GetResult(&item);
            PWSTR path=nullptr;
            if(SUCCEEDED(hr)) hr=item->GetDisplayName(SIGDN_FILESYSPATH,&path);
            if(SUCCEEDED(hr)&&path) {
                try {
                    const auto bytes=Utf8(content);
                    // Write to a temporary file in the same directory, then atomically replace.
                    std::filesystem::path destination(path);
                    auto temp=destination; temp+=L".planframe-tmp-"+std::to_wstring(GetCurrentProcessId());
                    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
                    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));out.close();
                    if(!out||!MoveFileExW(temp.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
                        std::error_code ec;std::filesystem::remove(temp,ec);hr=E_FAIL;
                    }
                } catch(...) {hr=E_FAIL;}
            } else hr=E_FAIL;
            CoTaskMemFree(path);
        }
    }
    saving=false;
    ReportSave(SUCCEEDED(hr)?(markdown?L"saved-md":L"saved-pln"):L"save-error");
}
HRESULT Resource(ICoreWebView2WebResourceRequestedEventArgs* args) {
    ComPtr<ICoreWebView2WebResourceRequest> req;
    if(FAILED(args->get_Request(&req))) return S_OK;
    LPWSTR raw=nullptr; if(FAILED(req->get_Uri(&raw))) return S_OK;
    std::wstring uri(raw); CoTaskMemFree(raw);
    const Asset* asset=nullptr;
    for(const auto& a:assets) if(uri==std::wstring(Origin)+a.name){asset=&a;break;}
    ComPtr<IStream> stream; const wchar_t* status=L"Not Found"; int code=404;
    std::wstring headers=L"Content-Type: text/plain\r\nCache-Control: no-store";
    if(asset) {
        HRSRC res=FindResourceW(instance,MAKEINTRESOURCEW(asset->id),RT_RCDATA);
        if(res) {
            HGLOBAL bytes=LoadResource(instance,res);
            auto buffer=static_cast<const BYTE*>(LockResource(bytes));
            DWORD size=SizeofResource(instance,res);
            if(buffer&&size) {
                stream.Attach(SHCreateMemStream(buffer,size));
                if(stream) {
                    status=L"OK";code=200;
                    headers=std::wstring(L"Content-Type: ")+asset->type+L"\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'none'; object-src 'none'; base-uri 'none'; frame-src 'none'";
                }
            }
        }
    }
    if(!stream) {const BYTE msg[]={'N','o','t',' ','f','o','u','n','d'};stream.Attach(SHCreateMemStream(msg,sizeof(msg)));}
    ComPtr<ICoreWebView2WebResourceResponse> response;
    if(SUCCEEDED(environment->CreateWebResourceResponse(stream.Get(),code,status,headers.c_str(),&response))) args->put_Response(response.Get());
    return S_OK;
}
void UpdateNotice(const wchar_t* state,const std::wstring& detail=L""){
    if(webview)webview->PostWebMessageAsString((std::wstring(L"PLANFRAME_UPDATE\n")+state+L"\n"+detail).c_str());
}
void StartUpdateCheck(){
    if(smoke||closing||updateBusy)return;
    if(stagedUpdate){UpdateNotice(L"ready",updates::Format(stagedUpdate->release.version));return;}
    availableUpdate.reset();updateBusy=true;UpdateNotice(L"checking");const HWND recipient=window;
    try{std::thread([recipient]{auto result=std::make_unique<updates::Result>(updates::Check());if(PostMessageW(recipient,UpdateMessage,0,reinterpret_cast<LPARAM>(result.get())))result.release();}).detach();}
    catch(...){updateBusy=false;UpdateNotice(L"error",L"Unable to start update check.");}
}
void StageUpdate(bool manual){
    if(smoke||closing)return;
    if(manual)manualUpdate=true;
    if(stagedUpdate){UpdateNotice(L"ready",updates::Format(stagedUpdate->release.version));return;}
    if(updateBusy||!availableUpdate)return;
    const auto release=*availableUpdate;
    if(release.version<=updates::Current)return;
    const auto root=dataPath.parent_path()/L"Updates";const HWND recipient=window;
    updateBusy=true;UpdateNotice(L"downloading",updates::Format(release.version));
    try{std::thread([recipient,release,root]{auto result=std::make_unique<updates::Result>(updates::Stage(release,root));if(PostMessageW(recipient,UpdateMessage,0,reinterpret_cast<LPARAM>(result.get())))result.release();}).detach();}
    catch(...){updateBusy=false;UpdateNotice(L"error",L"Unable to start download.");}
}
void HandleUpdate(const std::wstring& message){
    if(smoke||closing)return;
    if(message==L"PLANFRAME_UPDATE_INIT_ON"||message==L"PLANFRAME_UPDATE_INIT_OFF"){
        autoUpdate=message==L"PLANFRAME_UPDATE_INIT_ON";
        if(!updateInitialized){updateInitialized=true;StartUpdateCheck();}
    }else if(message==L"PLANFRAME_UPDATE_CHECK"){StartUpdateCheck();}
    else if(message==L"PLANFRAME_UPDATE_AUTO_ON"||message==L"PLANFRAME_UPDATE_AUTO_OFF"){
        autoUpdate=message==L"PLANFRAME_UPDATE_AUTO_ON";if(autoUpdate&&availableUpdate)StageUpdate(false);
    }else if(message==L"PLANFRAME_UPDATE_INSTALL"){StageUpdate(true);}
    else if(message==L"PLANFRAME_UPDATE_RESTART"&&stagedUpdate){manualUpdate=true;restartUpdate=true;PostMessageW(window,WM_CLOSE,0,0);}
}
void HandleUpdateResult(updates::Result* raw){
    std::unique_ptr<updates::Result> result(raw);
    updateBusy=false;if(!result||closing)return;
    switch(result->kind){
        case updates::Result::CurrentVersion:UpdateNotice(L"current");break;
        case updates::Result::Available:availableUpdate=result->release;UpdateNotice(L"available",updates::Format(result->release.version));if(autoUpdate)StageUpdate(false);break;
        case updates::Result::Ready:stagedUpdate=std::move(result->staged);UpdateNotice(L"ready",updates::Format(stagedUpdate->release.version));break;
        case updates::Result::Error:UpdateNotice(L"error",result->error);break;
    }
}
void CompleteClose(HWND hwnd){
    KillTimer(hwnd,1);
    if(closing&&!smoke&&stagedUpdate&&(autoUpdate||manualUpdate)){
        if(!savedBeforeClose){
            if(restartUpdate){closing=restartUpdate=false;UpdateNotice(L"error",L"Workspace not saved. Export a .pln before restarting.");return;}
        }else if(!updates::LaunchHelper(*stagedUpdate,restartUpdate)){
            if(restartUpdate){closing=restartUpdate=false;UpdateNotice(L"error",L"Unable to start the update. The original EXE is unchanged.");return;}
            MessageBoxW(hwnd,L"Unable to start the Planframe update. The original EXE is unchanged.",L"Planframe update",MB_OK|MB_ICONWARNING);
        }
    }
    DestroyWindow(hwnd);
}
void Setup() {
    EventRegistrationToken token{};
    ComPtr<ICoreWebView2Settings> settings;
    if(SUCCEEDED(webview->get_Settings(&settings))) {
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        ComPtr<ICoreWebView2Settings3> s3;
        if(SUCCEEDED(settings.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    }
    webview->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* arg)->HRESULT{
            LPWSTR uri=nullptr;arg->get_Uri(&uri);
            if(!uri||std::wstring(uri)!=Home) arg->put_Cancel(TRUE);
            CoTaskMemFree(uri); return S_OK;
        }).Get(),&token);
    webview->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* arg)->HRESULT{arg->put_Handled(TRUE);return S_OK;}).Get(),&token);
    webview->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs* arg)->HRESULT{
            // Clipboard copy/paste uses normal user-initiated browser events, not permission APIs.
            arg->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);return S_OK;
        }).Get(),&token);
    HRESULT hr=webview->AddWebResourceRequestedFilter(L"*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    if(FAILED(hr)){Fail(L"Unable to register local assets.",hr);return;}
    hr=webview->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2WebResourceRequestedEventArgs* args)->HRESULT{return Resource(args);}).Get(),&token);
    if(FAILED(hr)){Fail(L"Unable to serve local assets.",hr);return;}
    webview->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* args)->HRESULT{
            LPWSTR source=nullptr;args->get_Source(&source);bool valid=source&&std::wstring(source)==Home;CoTaskMemFree(source);
            if(!valid||saving||closing) return S_OK;
            LPWSTR text=nullptr;if(FAILED(args->TryGetWebMessageAsString(&text))||!text) return S_OK;
            std::wstring message(text);CoTaskMemFree(text);
            if(message.rfind(L"PLANFRAME_UPDATE_",0)==0&&message.size()<100){HandleUpdate(message);}
            else if(message.rfind(L"PLANFRAME_SAVE\n",0)==0&&message.size()<16000000) {
                pendingSave=message.substr(15);saving=true;PostMessageW(window,SaveMessage,0,0);
            }
            return S_OK;
        }).Get(),&token);
    webview->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* args)->HRESULT{
            BOOL ok=FALSE;args->get_IsSuccess(&ok);
            if(!ok){Fail(L"Unable to load Planframe.",E_FAIL);return S_OK;}
            if(smoke) {
                const wchar_t* test=L"(() => { try { const e=document.getElementById('marquee'); if(!e||typeof validate!=='function'||typeof buildAiExport!=='function')return false; const p=blankProject(); p.nodes.push({id:'a',title:'Test',note:'',status:'todo',x:0,y:0}); if(validate(JSON.parse(JSON.stringify(p))).nodes.length!==1||!buildAiExport(p).includes('Test'))return false; window.dispatchEvent(new KeyboardEvent('keydown',{key:'Shift',code:'ShiftLeft',shiftKey:true,bubbles:true})); if(e.getAttribute('aria-pressed')!=='true')return false; window.dispatchEvent(new KeyboardEvent('keyup',{key:'Shift',code:'ShiftLeft',bubbles:true})); return document.getElementById('selectMode').getAttribute('aria-pressed')==='true' && !document.getElementById('updateWrap').hidden && localStorage.getItem('planframe.workspace.v1')===null; }catch(e){return false;} })()";
                webview->ExecuteScript(test,Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                    [](HRESULT status,LPCWSTR json)->HRESULT {Finish(SUCCEEDED(status)&&json&&std::wstring(json)==L"true"?0:2);return S_OK;}).Get());
            }
            return S_OK;
        }).Get(),&token);
    Resize();
    controller->put_IsVisible(TRUE);
    hr=webview->Navigate(Home);
    if(FAILED(hr)) Fail(L"Unable to navigate to Planframe.",hr);
}
void Start() {
    HRESULT hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,dataPath.c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT status,ICoreWebView2Environment* env)->HRESULT {
                if(FAILED(status)||!env){Fail(L"Microsoft Edge WebView2 Runtime is missing or could not start. Install the Evergreen Runtime from Microsoft and try again.",status);return S_OK;}
                environment=env;
                HRESULT hr=environment->CreateCoreWebView2Controller(window,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [](HRESULT status,ICoreWebView2Controller* value)->HRESULT {
                            if(FAILED(status)||!value){Fail(L"Unable to create the Planframe window.",status);return S_OK;}
                            controller=value;
                            HRESULT hr=controller->get_CoreWebView2(&webview);
                            if(FAILED(hr)){Fail(L"Unable to initialize Planframe.",hr);return S_OK;}
                            Setup();return S_OK;
                        }).Get());
                if(FAILED(hr))Fail(L"Unable to create WebView2 controller.",hr);
                return S_OK;
            }).Get());
    if(FAILED(hr))Fail(L"Microsoft Edge WebView2 Runtime is required. Install it from Microsoft and try again.",hr);
}
LRESULT CALLBACK WindowProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
        case WM_SIZE:Resize();return 0;
        case WM_SETTINGCHANGE:ApplyCaptionTheme(hwnd);break;
        case WM_GETMINMAXINFO:{auto p=reinterpret_cast<MINMAXINFO*>(lp);p->ptMinTrackSize={640,420};return 0;}
        case WM_SETFOCUS:if(controller)controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);return 0;
        case SaveMessage:SaveFile();return 0;
        case UpdateMessage:HandleUpdateResult(reinterpret_cast<updates::Result*>(lp));return 0;
        case WM_CLOSE:
            if(saving||closing)return 0;
            closing=true;savedBeforeClose=false;
            if(webview&&!smoke){
                SetTimer(hwnd,1,1500,nullptr);
                HRESULT hr=webview->ExecuteScript(L"typeof save === 'function' && save()",Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                    [](HRESULT status,LPCWSTR json)->HRESULT{if(!closing)return S_OK;savedBeforeClose=SUCCEEDED(status)&&json&&std::wstring(json)==L"true";PostMessageW(window,CloseMessage,0,0);return S_OK;}).Get());
                if(SUCCEEDED(hr))return 0;
            }
            CompleteClose(hwnd);return 0;
        case WM_TIMER:if(wp==1){CompleteClose(hwnd);return 0;}break;
        case CloseMessage:CompleteClose(hwnd);return 0;
        case WM_DESTROY:KillTimer(hwnd,1);if(controller)controller->Close();webview.Reset();controller.Reset();environment.Reset();PostQuitMessage(resultCode);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR command,int show) {
    instance=h;
    int argc=0;LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(argv&&argc>=2&&std::wstring(argv[1])==L"--apply-update"){int result=updates::ApplyHelper(argc,argv);LocalFree(argv);return result;}
    if(argv&&argc==2&&std::wstring(argv[1])==L"--updater-self-test"){LocalFree(argv);return updates::SelfTest();}
    if(argv)LocalFree(argv);
    smoke=std::wstring(command).find(L"--smoke-test")!=std::wstring::npos;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(!smoke){
        singleInstance=CreateMutexW(nullptr,FALSE,L"Local\\Planframe_1_Workspace");
        if(!singleInstance||GetLastError()==ERROR_ALREADY_EXISTS){
            if(HWND existing=FindWindowW(ClassName,nullptr)){ShowWindow(existing,SW_RESTORE);SetForegroundWindow(existing);}
            if(singleInstance)CloseHandle(singleInstance);CoUninitialize();return 0;
        }
    }
    try{
        PWSTR local=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local)))throw std::runtime_error("Cannot locate LocalAppData");
        dataPath=std::filesystem::path(local)/L"Planframe"/(smoke?L"SmokeTest-"+std::to_wstring(GetCurrentProcessId()):L"WebView2");
        CoTaskMemFree(local);
        std::filesystem::create_directories(dataPath);
        if(!smoke)updates::CleanOldSessions(dataPath.parent_path()/L"Updates");
    }catch(...){if(!smoke)MessageBoxW(nullptr,L"Unable to create the local workspace.",L"Planframe",MB_OK|MB_ICONERROR);CoUninitialize();return 1;}
    WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=WindowProc;wc.hInstance=h;wc.lpszClassName=ClassName;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(h,MAKEINTRESOURCEW(201));wc.hIconSm=wc.hIcon;
    wc.hbrBackground=CreateSolidBrush(RGB(11,20,37));
    if(!RegisterClassExW(&wc)){CoUninitialize();return 1;}
    window=CreateWindowExW(0,ClassName,L"Planframe",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1280,800,nullptr,nullptr,h,nullptr);
    if(!window){CoUninitialize();return 1;}
    ApplyCaptionTheme(window);
    ShowWindow(window,smoke?SW_SHOWNOACTIVATE:show);UpdateWindow(window);Start();
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(singleInstance)CloseHandle(singleInstance);
    CoUninitialize();
    if(smoke){std::error_code ec;std::filesystem::remove_all(dataPath,ec);}
    return resultCode;
}
