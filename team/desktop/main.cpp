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
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

namespace {
constexpr wchar_t Home[] = L"https://sankvikxd.github.io/Planframe/team/";
constexpr wchar_t ClassName[] = L"PlanframeTeamWindow";
constexpr UINT SaveMessage = WM_APP + 1, CloseMessage = WM_APP + 2;
HINSTANCE instance;
HWND window;
ComPtr<ICoreWebView2Environment> environment;
ComPtr<ICoreWebView2Controller> controller;
ComPtr<ICoreWebView2> webview;
std::filesystem::path dataPath;
HANDLE singleInstance = nullptr;
bool smoke = false, closing = false, saving = false, savedBeforeClose = false, finalizing = false;
int resultCode = 0;
std::wstring pendingSave;
bool TeamPage(const wchar_t* uri){
    if(!uri)return false;std::wstring value(uri);const std::wstring home(Home);
    return value==home||value.rfind(home+L"#",0)==0||value==home+L"index.html"||value.rfind(home+L"index.html#",0)==0;
}

void Finish(int code) {
    resultCode=code;
    if(window && IsWindow(window)) PostMessageW(window, CloseMessage, 0, 0);
    else PostQuitMessage(code);
}
void Fail(const wchar_t* message, HRESULT hr) {
    wchar_t error[32]; swprintf_s(error,L"\nError: 0x%08X",static_cast<unsigned>(hr));
    if(!smoke) MessageBoxW(window,(std::wstring(message)+error).c_str(),L"Planframe Team",MB_OK|MB_ICONERROR);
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
            if(!TeamPage(uri)) arg->put_Cancel(TRUE);
            CoTaskMemFree(uri); return S_OK;
        }).Get(),&token);
    webview->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* arg)->HRESULT{arg->put_Handled(TRUE);return S_OK;}).Get(),&token);
    webview->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2PermissionRequestedEventArgs* arg)->HRESULT{
            // Clipboard copy/paste uses normal user-initiated browser events, not permission APIs.
            arg->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);return S_OK;
        }).Get(),&token);
    HRESULT hr=S_OK;
    webview->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* args)->HRESULT{
            LPWSTR source=nullptr;args->get_Source(&source);bool valid=TeamPage(source);CoTaskMemFree(source);
            if(!valid||saving||closing) return S_OK;
            LPWSTR text=nullptr;if(FAILED(args->TryGetWebMessageAsString(&text))||!text) return S_OK;
            std::wstring message(text);CoTaskMemFree(text);
            if(message.rfind(L"PLANFRAME_SAVE\n",0)==0&&message.size()<16000000) {
                pendingSave=message.substr(15);saving=true;PostMessageW(window,SaveMessage,0,0);
            }
            return S_OK;
        }).Get(),&token);
    webview->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* args)->HRESULT{
            BOOL ok=FALSE;args->get_IsSuccess(&ok);
            if(!ok){Fail(L"Unable to load Planframe Team. Check your internet connection.",E_FAIL);return S_OK;}
            if(smoke) {
                const wchar_t* test=L"(() => { try {return document.title.includes('Planframe Team')&&!!document.getElementById('teamLobby')&&!document.getElementById('teamLobby').hidden&&typeof TeamCore.normalize==='function'&&typeof TeamBackup.save==='function'&&typeof buildAiExport==='function'&&typeof window.teamSave==='function';}catch(e){return false;} })()";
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
void FinalizeClose(HWND hwnd){
    if(finalizing)return;finalizing=true;
    KillTimer(hwnd,1);
    if(closing&&!smoke&&!savedBeforeClose){
        const int choice=MessageBoxW(hwnd,L"Planframe Team could not confirm a local recovery copy. Export a .pln if you have unsynced changes. Close anyway?",L"Planframe Team",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2);
        if(choice!=IDYES){closing=false;finalizing=false;return;}
    }
    DestroyWindow(hwnd);
}
LRESULT CALLBACK WindowProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
        case WM_SIZE:Resize();return 0;
        case WM_SETTINGCHANGE:ApplyCaptionTheme(hwnd);break;
        case WM_GETMINMAXINFO:{auto p=reinterpret_cast<MINMAXINFO*>(lp);p->ptMinTrackSize={640,420};return 0;}
        case WM_SETFOCUS:if(controller)controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);return 0;
        case SaveMessage:SaveFile();return 0;
        case WM_CLOSE:
            if(saving||closing)return 0;
            closing=true;savedBeforeClose=false;
            if(webview&&!smoke){
                SetTimer(hwnd,1,1500,nullptr);
                HRESULT hr=webview->ExecuteScript(L"typeof save === 'function' && save()",Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                    [](HRESULT status,LPCWSTR json)->HRESULT{if(!closing||finalizing)return S_OK;savedBeforeClose=SUCCEEDED(status)&&json&&std::wstring(json)==L"true";PostMessageW(window,CloseMessage,0,0);return S_OK;}).Get());
                if(SUCCEEDED(hr))return 0;
            }
            FinalizeClose(hwnd);return 0;
        case WM_TIMER:if(wp==1){FinalizeClose(hwnd);return 0;}break;
        case CloseMessage:FinalizeClose(hwnd);return 0;
        case WM_DESTROY:KillTimer(hwnd,1);if(controller)controller->Close();webview.Reset();controller.Reset();environment.Reset();PostQuitMessage(resultCode);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR command,int show) {
    instance=h;smoke=std::wstring(command).find(L"--smoke-test")!=std::wstring::npos;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(!smoke){
        singleInstance=CreateMutexW(nullptr,FALSE,L"Local\\Planframe_Team_Workspace");
        if(!singleInstance||GetLastError()==ERROR_ALREADY_EXISTS){
            if(HWND existing=FindWindowW(ClassName,nullptr)){ShowWindow(existing,SW_RESTORE);SetForegroundWindow(existing);}
            if(singleInstance)CloseHandle(singleInstance);CoUninitialize();return 0;
        }
    }
    try{
        PWSTR local=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local)))throw std::runtime_error("Cannot locate LocalAppData");
        dataPath=std::filesystem::path(local)/L"Planframe Team"/(smoke?L"SmokeTest-"+std::to_wstring(GetCurrentProcessId()):L"WebView2");
        CoTaskMemFree(local);
        std::filesystem::create_directories(dataPath);
    }catch(...){if(!smoke)MessageBoxW(nullptr,L"Unable to create the local workspace.",L"Planframe Team",MB_OK|MB_ICONERROR);CoUninitialize();return 1;}
    WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=WindowProc;wc.hInstance=h;wc.lpszClassName=ClassName;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(h,MAKEINTRESOURCEW(201));wc.hIconSm=wc.hIcon;
    wc.hbrBackground=CreateSolidBrush(RGB(11,20,37));
    if(!RegisterClassExW(&wc)){CoUninitialize();return 1;}
    window=CreateWindowExW(0,ClassName,L"Planframe Team",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1280,800,nullptr,nullptr,h,nullptr);
    if(!window){CoUninitialize();return 1;}
    ApplyCaptionTheme(window);
    ShowWindow(window,smoke?SW_SHOWNOACTIVATE:show);UpdateWindow(window);Start();
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(singleInstance)CloseHandle(singleInstance);
    CoUninitialize();
    if(smoke){std::error_code ec;std::filesystem::remove_all(dataPath,ec);}
    return resultCode;
}
