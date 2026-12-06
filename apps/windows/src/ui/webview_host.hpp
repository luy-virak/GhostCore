#pragma once

#include <Windows.h>
#include <objbase.h>
#include <WebView2.h>
#include <wil/com.h>

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace ghostcore::win32 {

// Embedded Microsoft Edge WebView2 host for the Google Stitch UI (https://ghosthud.local)
// and secondary Web Workspace tabs (ChatGPT, Gemini, Claude, Custom URL) with 1-click
// "Arm Selection" extraction. Gracefully falls back to Dear ImGui when WebView2 Runtime
// is unavailable or suspended on an isolated desktop.
class WebViewHost final {
public:
    using MessageCallback = std::function<void(const std::string& jsonUtf8)>;
    using ReadyCallback = std::function<void(bool ready)>;
    using SelectionCallback = std::function<void(const std::string& selectedUtf8)>;

    WebViewHost() = default;
    ~WebViewHost();

    WebViewHost(const WebViewHost&) = delete;
    WebViewHost& operator=(const WebViewHost&) = delete;

    // Initializes WebView2 asynchronously inside `parentHwnd`.
    // Returns false immediately if WebView2 Runtime is missing or dist folder not found.
    [[nodiscard]] bool initialize(
        HWND parentHwnd,
        MessageCallback onMessage,
        ReadyCallback onReady,
        SelectionCallback onSelectionArmed);

    void shutdown() noexcept;

    void resize(int width, int height);
    void notifyParentWindowPositionChanged();
    void setVisible(bool visible);
    void postJsonMessage(std::string_view jsonUtf8);

    // Secondary Web Workspace pane (ChatGPT, Gemini, Claude, Custom URL)
    void openWorkspaceUrl(const std::string& url);
    void closeWorkspace();
    void armWorkspaceSelection();

    [[nodiscard]] bool isReady() const noexcept { return ready_; }
    [[nodiscard]] bool isWorkspaceOpen() const noexcept { return workspaceOpen_; }
    [[nodiscard]] static std::filesystem::path resolveWebUiDistPath();
    [[nodiscard]] static std::filesystem::path defaultProfilePath();

private:
    void updateWorkspaceBounds();
    void createWorkspaceController(const std::string& initialUrl);

    HWND parentHwnd_ = nullptr;
    HWND workspaceHostHwnd_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool ready_ = false;
    bool visible_ = false;
    bool workspaceOpen_ = false;
    std::string pendingWorkspaceUrl_;

    MessageCallback onMessage_;
    ReadyCallback onReady_;
    SelectionCallback onSelectionArmed_;

    wil::com_ptr<ICoreWebView2Environment> environment_;
    wil::com_ptr<ICoreWebView2Controller> hudController_;
    wil::com_ptr<ICoreWebView2> hudWebView_;
    EventRegistrationToken webMessageToken_{};

    wil::com_ptr<ICoreWebView2Controller> workspaceController_;
    wil::com_ptr<ICoreWebView2> workspaceWebView_;
};

}  // namespace ghostcore::win32
