#pragma once

#include "girishell/MultiUserStateMachine.hpp"

#include <functional>
#include <string>
#include <vector>

namespace girigreeter {

struct SessionOption {
    std::string key;
    std::string name;
};

struct BridgeCallbacks {
    std::function<void(const std::string& text, bool isSecret)> onPrompt;
    std::function<void(const std::string& text, bool isError)> onMessage;
    std::function<void(bool authenticated)> onAuthComplete;
    std::function<void()> onUsersChanged;
};

// Pure C++20 boundary isolating GLib/liblightdm-gobject-1 from Qt6 headers.
class LightDmBridge final {
public:
    LightDmBridge();
    ~LightDmBridge();

    LightDmBridge(const LightDmBridge&) = delete;
    LightDmBridge& operator=(const LightDmBridge&) = delete;

    bool connect(BridgeCallbacks callbacks, std::string& outError);
    bool isConnected() const noexcept { return m_connected; }
    bool hasLiveBackend() const noexcept;
    bool isLockHint() const noexcept;
    std::string hostname() const;
    std::string defaultSessionKey() const;
    std::vector<SessionOption> sessions() const;
    std::vector<girishell::MultiUserAccount> users() const;

    bool authenticate(const std::string& username, std::string& outError);
    bool respond(const char* secretUtf8, std::string& outError);
    void cancelAuthentication();
    bool isAuthenticated() const noexcept;
    bool startSession(const std::string& sessionKey, std::string& outError);

    bool canSuspend() const noexcept;
    bool canRestart() const noexcept;
    bool canShutdown() const noexcept;
    bool suspend(std::string& outError);
    bool restart(std::string& outError);
    bool shutdown(std::string& outError);

    // Exposed internally for C signal trampolines when liblightdm-gobject-1 is active.
    BridgeCallbacks& callbacks() noexcept { return m_callbacks; }

private:
    bool m_connected{false};
    void* m_greeter{nullptr};
    void* m_userList{nullptr};
    BridgeCallbacks m_callbacks;
};

} // namespace girigreeter
