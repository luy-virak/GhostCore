#include "ui/webview_host.hpp"

#include <ShlObj.h>
#include <nlohmann/json.hpp>
#include <wrl/event.h>

#include <utility>

namespace ghostcore::win32 {

namespace {

struct CoTaskMemFreeGuard {
    void* ptr = nullptr;
    ~CoTaskMemFreeGuard() noexcept {
        if (ptr != nullptr) {
            CoTaskMemFree(ptr);
        }
    }
};

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int len = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string wideToUtf8(const wchar_t* wide) {
    if (wide == nullptr || *wide == L'\0') {
        return {};
    }
    const int wideLen = static_cast<int>(wcslen(wide));
    const int utf8Len = WideCharToMultiByte(
        CP_UTF8, 0, wide, wideLen, nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, wideLen, out.data(), utf8Len, nullptr, nullptr);
    return out;
}

}  // namespace

WebViewHost::~WebViewHost() {
    shutdown();
}

std::filesystem::path WebViewHost::defaultProfilePath() {
    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) &&
        localAppData != nullptr) {
        const CoTaskMemFreeGuard guard{localAppData};
        return std::filesystem::path(localAppData) / L"GhostCore" / L"WebView2Profile";
    }
    return std::filesystem::current_path() / L"WebView2Profile";
}

std::filesystem::path WebViewHost::resolveWebUiDistPath() {
    std::error_code ec;

    // 1) Next to GhostCore.exe (copied by CMake POST_BUILD)
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        const auto nextToExe = std::filesystem::path(exePath).parent_path() / L"web_ui" / L"dist";
        if (std::filesystem::exists(nextToExe / L"index.html", ec)) {
            return nextToExe;
        }
    }

    // 2) Relative to current working directory
    const auto fromCwd = std::filesystem::current_path(ec) / L"web_ui" / L"dist";
    if (std::filesystem::exists(fromCwd / L"index.html", ec)) {
        return fromCwd;
    }

    return {};
}

bool WebViewHost::initialize(
    HWND parentHwnd,
    MessageCallback onMessage,
    ReadyCallback onReady,
    SelectionCallback onSelectionArmed) {
    shutdown();

    parentHwnd_ = parentHwnd;
    onMessage_ = std::move(onMessage);
    onReady_ = std::move(onReady);
    onSelectionArmed_ = std::move(onSelectionArmed);

    const auto distPath = resolveWebUiDistPath();
    if (distPath.empty()) {
        if (onReady_) {
            onReady_(false);
        }
        return false;
    }

    RECT rc{};
    GetClientRect(parentHwnd_, &rc);
    width_ = rc.right - rc.left;
    height_ = rc.bottom - rc.top;

    const auto profilePath = defaultProfilePath();
    std::error_code ec;
    std::filesystem::create_directories(profilePath, ec);

    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        profilePath.c_str(),
        nullptr,
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, distPath](HRESULT envResult, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(envResult) || env == nullptr || parentHwnd_ == nullptr) {
                    if (onReady_) {
                        onReady_(false);
                    }
                    return S_OK;
                }

                environment_ = env;

                environment_->CreateCoreWebView2Controller(
                    parentHwnd_,
                    Microsoft::WRL::Callback<
                        ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this, distPath](
                            HRESULT ctrlResult,
                            ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(ctrlResult) || controller == nullptr) {
                                if (onReady_) {
                                    onReady_(false);
                                }
                                return S_OK;
                            }

                            hudController_ = controller;
                            hudController_->get_CoreWebView2(hudWebView_.put());
                            if (!hudWebView_) {
                                if (onReady_) {
                                    onReady_(false);
                                }
                                return S_OK;
                            }

                            // True transparent WebView2 background ({0, 0, 0, 0})
                            wil::com_ptr<ICoreWebView2Controller2> ctrl2;
                            if (SUCCEEDED(hudController_->QueryInterface(IID_PPV_ARGS(&ctrl2))) &&
                                ctrl2) {
                                const COREWEBVIEW2_COLOR transparent{0, 0, 0, 0};
                                ctrl2->put_DefaultBackgroundColor(transparent);
                            }

                            wil::com_ptr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(hudWebView_->get_Settings(&settings)) && settings) {
                                settings->put_IsStatusBarEnabled(FALSE);
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_IsZoomControlEnabled(FALSE);
                            }

                            // Map https://ghosthud.local -> ./web_ui/dist
                            wil::com_ptr<ICoreWebView2_3> wv3;
                            if (SUCCEEDED(hudWebView_->QueryInterface(IID_PPV_ARGS(&wv3))) &&
                                wv3) {
                                wv3->SetVirtualHostNameToFolderMapping(
                                    L"ghosthud.local",
                                    distPath.c_str(),
                                    COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
                            }

                            hudWebView_->add_WebMessageReceived(
                                Microsoft::WRL::Callback<
                                    ICoreWebView2WebMessageReceivedEventHandler>(
                                    [this](
                                        ICoreWebView2*,
                                        ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        wil::unique_cotaskmem_string msg;
                                        if (SUCCEEDED(args->TryGetWebMessageAsString(&msg)) &&
                                            msg) {
                                            if (onMessage_) {
                                                onMessage_(wideToUtf8(msg.get()));
                                            }
                                        }
                                        return S_OK;
                                    })
                                    .Get(),
                                &webMessageToken_);

                            RECT bounds{0, 0, width_, height_};
                            hudController_->put_Bounds(bounds);
                            hudController_->put_IsVisible(TRUE);
                            visible_ = true;

                            hudWebView_->Navigate(L"https://ghosthud.local/index.html");
                            ready_ = true;
                            if (onReady_) {
                                onReady_(true);
                            }
                            return S_OK;
                        })
                        .Get());

                return S_OK;
            })
            .Get());

    if (FAILED(hr)) {
        if (onReady_) {
            onReady_(false);
        }
        return false;
    }

    return true;
}

void WebViewHost::shutdown() noexcept {
    closeWorkspace();
    if (workspaceController_) {
        workspaceController_->Close();
        workspaceController_.reset();
    }
    workspaceWebView_.reset();
    if (workspaceHostHwnd_ != nullptr && IsWindow(workspaceHostHwnd_)) {
        DestroyWindow(workspaceHostHwnd_);
        workspaceHostHwnd_ = nullptr;
    }

    if (hudWebView_ && webMessageToken_.value != 0) {
        hudWebView_->remove_WebMessageReceived(webMessageToken_);
        webMessageToken_ = {};
    }
    if (hudController_) {
        hudController_->Close();
        hudController_.reset();
    }
    hudWebView_.reset();
    environment_.reset();

    ready_ = false;
    visible_ = false;
    workspaceOpen_ = false;
    parentHwnd_ = nullptr;
}

void WebViewHost::resize(int width, int height) {
    width_ = width;
    height_ = height;
    if (hudController_) {
        RECT bounds{0, 0, width_, height_};
        hudController_->put_Bounds(bounds);
    }
    updateWorkspaceBounds();
}

void WebViewHost::notifyParentWindowPositionChanged() {
    if (hudController_) {
        (void)hudController_->NotifyParentWindowPositionChanged();
    }
    if (workspaceController_) {
        (void)workspaceController_->NotifyParentWindowPositionChanged();
    }
}

void WebViewHost::setVisible(bool visible) {
    visible_ = visible;
    if (hudController_) {
        hudController_->put_IsVisible(visible ? TRUE : FALSE);
    }
    if (workspaceController_) {
        workspaceController_->put_IsVisible((visible && workspaceOpen_) ? TRUE : FALSE);
    }
    if (workspaceHostHwnd_ != nullptr && IsWindow(workspaceHostHwnd_)) {
        ShowWindow(workspaceHostHwnd_, (visible && workspaceOpen_) ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
}

void WebViewHost::postJsonMessage(std::string_view jsonUtf8) {
    if (!ready_ || !hudWebView_) {
        return;
    }
    const std::wstring wide = utf8ToWide(jsonUtf8);
    hudWebView_->PostWebMessageAsString(wide.c_str());
}

void WebViewHost::openWorkspaceUrl(const std::string& url) {
    if (!ready_ || !environment_ || parentHwnd_ == nullptr) {
        return;
    }

    workspaceOpen_ = true;
    pendingWorkspaceUrl_ = url;

    if (workspaceWebView_ && workspaceController_) {
        updateWorkspaceBounds();
        if (workspaceHostHwnd_ != nullptr && IsWindow(workspaceHostHwnd_)) {
            ShowWindow(workspaceHostHwnd_, visible_ ? SW_SHOWNOACTIVATE : SW_HIDE);
        }
        workspaceController_->put_IsVisible(visible_ ? TRUE : FALSE);
        const std::wstring wideUrl = utf8ToWide(url);
        workspaceWebView_->Navigate(wideUrl.c_str());
        return;
    }

    createWorkspaceController(url);
}

void WebViewHost::closeWorkspace() {
    workspaceOpen_ = false;
    if (workspaceController_) {
        workspaceController_->put_IsVisible(FALSE);
    }
    if (workspaceHostHwnd_ != nullptr && IsWindow(workspaceHostHwnd_)) {
        ShowWindow(workspaceHostHwnd_, SW_HIDE);
    }
}

void WebViewHost::armWorkspaceSelection() {
    if (!workspaceOpen_ || !workspaceWebView_) {
        return;
    }

    workspaceWebView_->ExecuteScript(
        L"(function(){ return window.getSelection ? window.getSelection().toString() : ''; })()",
        Microsoft::WRL::Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this](HRESULT hr, LPCWSTR resultJson) -> HRESULT {
                if (FAILED(hr) || resultJson == nullptr) {
                    return S_OK;
                }
                const std::string utf8Json = wideToUtf8(resultJson);
                const auto parsed = nlohmann::json::parse(utf8Json, nullptr, false);
                if (!parsed.is_discarded() && parsed.is_string()) {
                    const std::string selected = parsed.get<std::string>();
                    if (!selected.empty() && onSelectionArmed_) {
                        onSelectionArmed_(selected);
                    }
                }
                return S_OK;
            })
            .Get());
}

void WebViewHost::createWorkspaceController(const std::string& initialUrl) {
    if (!environment_ || parentHwnd_ == nullptr) {
        return;
    }

    if (workspaceHostHwnd_ == nullptr) {
        workspaceHostHwnd_ = CreateWindowExW(
            0,
            L"STATIC",
            L"",
            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
            0,
            0,
            100,
            100,
            parentHwnd_,
            nullptr,
            GetModuleHandleW(nullptr),
            nullptr);
        if (workspaceHostHwnd_ == nullptr) {
            return;
        }
    }

    updateWorkspaceBounds();
    ShowWindow(workspaceHostHwnd_, (visible_ && workspaceOpen_) ? SW_SHOWNOACTIVATE : SW_HIDE);

    environment_->CreateCoreWebView2Controller(
        workspaceHostHwnd_,
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this, initialUrl](HRESULT hr, ICoreWebView2Controller* controller) -> HRESULT {
                if (FAILED(hr) || controller == nullptr) {
                    return S_OK;
                }

                workspaceController_ = controller;
                workspaceController_->get_CoreWebView2(workspaceWebView_.put());
                if (!workspaceWebView_) {
                    return S_OK;
                }

                updateWorkspaceBounds();
                workspaceController_->put_IsVisible((visible_ && workspaceOpen_) ? TRUE : FALSE);
                if (workspaceHostHwnd_ != nullptr) {
                    ShowWindow(
                        workspaceHostHwnd_,
                        (visible_ && workspaceOpen_) ? SW_SHOWNOACTIVATE : SW_HIDE);
                    SetWindowPos(
                        workspaceHostHwnd_,
                        HWND_TOP,
                        0,
                        0,
                        0,
                        0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
                const std::wstring target =
                    utf8ToWide(pendingWorkspaceUrl_.empty() ? initialUrl : pendingWorkspaceUrl_);
                workspaceWebView_->Navigate(target.c_str());
                return S_OK;
            })
            .Get());
}

void WebViewHost::updateWorkspaceBounds() {
    // Leave top 176px visible for the Stitch drag bar, status pills, and Web Workspace tab bar.
    constexpr int kTopOffset = 176;
    constexpr int kInset = 14;
    const int wsW = (width_ > kInset * 2) ? (width_ - kInset * 2) : width_;
    const int wsH = (height_ > kTopOffset + kInset) ? (height_ - kTopOffset - kInset) : 100;

    if (workspaceHostHwnd_ != nullptr && IsWindow(workspaceHostHwnd_)) {
        SetWindowPos(
            workspaceHostHwnd_,
            HWND_TOP,
            kInset,
            kTopOffset,
            wsW,
            wsH,
            SWP_NOACTIVATE);
    }

    if (workspaceController_) {
        RECT localBounds{0, 0, wsW, wsH};
        workspaceController_->put_Bounds(localBounds);
    }
}

}  // namespace ghostcore::win32
