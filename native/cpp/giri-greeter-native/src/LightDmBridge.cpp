#include "LightDmBridge.hpp"

#include <filesystem>
#include <set>
#include <unistd.h>

extern "C" {
#include "giriaccounts/giriaccounts.h"
}

#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
#include <lightdm.h>
#endif

namespace girigreeter {

#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
namespace {

void onShowPrompt(LightDMGreeter*, const gchar* text, LightDMPromptType type, gpointer userData) {
    auto* self = static_cast<LightDmBridge*>(userData);
    if (self && self->callbacks().onPrompt) {
        self->callbacks().onPrompt(text ? text : "", type == LIGHTDM_PROMPT_TYPE_SECRET);
    }
}

void onShowMessage(LightDMGreeter*, const gchar* text, LightDMMessageType type, gpointer userData) {
    auto* self = static_cast<LightDmBridge*>(userData);
    if (self && self->callbacks().onMessage) {
        self->callbacks().onMessage(text ? text : "", type == LIGHTDM_MESSAGE_TYPE_ERROR);
    }
}

void onAuthenticationComplete(LightDMGreeter* greeter, gpointer userData) {
    auto* self = static_cast<LightDmBridge*>(userData);
    if (self && self->callbacks().onAuthComplete) {
        self->callbacks().onAuthComplete(lightdm_greeter_get_is_authenticated(greeter) != FALSE);
    }
}

void onUsersChanged(LightDMUserList*, LightDMUser*, gpointer userData) {
    auto* self = static_cast<LightDmBridge*>(userData);
    if (self && self->callbacks().onUsersChanged) {
        self->callbacks().onUsersChanged();
    }
}

} // namespace
#endif

LightDmBridge::LightDmBridge() = default;

LightDmBridge::~LightDmBridge() {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_userList) {
        g_signal_handlers_disconnect_by_data(m_userList, this);
        m_userList = nullptr;
    }
    if (m_greeter) {
        g_signal_handlers_disconnect_by_data(m_greeter, this);
        g_object_unref(G_OBJECT(m_greeter));
        m_greeter = nullptr;
    }
#endif
}

bool LightDmBridge::hasLiveBackend() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    return true;
#else
    return false;
#endif
}

bool LightDmBridge::connect(BridgeCallbacks callbacks, std::string& outError) {
    m_callbacks = std::move(callbacks);
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_connected) {
        return true;
    }
    LightDMGreeter* greeter = lightdm_greeter_new();
    if (!greeter) {
        outError = "Failed to initialize LightDMGreeter.";
        return false;
    }
    g_signal_connect(greeter, "show-prompt", G_CALLBACK(onShowPrompt), this);
    g_signal_connect(greeter, "show-message", G_CALLBACK(onShowMessage), this);
    g_signal_connect(greeter, "authentication-complete", G_CALLBACK(onAuthenticationComplete), this);

    GError* gerr = nullptr;
    if (!lightdm_greeter_connect_to_daemon_sync(greeter, &gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Unable to connect to LightDM daemon.";
        if (gerr) {
            g_error_free(gerr);
        }
        g_object_unref(G_OBJECT(greeter));
        return false;
    }
    m_greeter = greeter;
    m_userList = lightdm_user_list_get_instance();
    if (m_userList) {
        g_signal_connect(m_userList, "user-added", G_CALLBACK(onUsersChanged), this);
        g_signal_connect(m_userList, "user-removed", G_CALLBACK(onUsersChanged), this);
    }
    m_connected = true;
    return true;
#else
    outError = "Built without liblightdm-gobject-1 support.";
    return false;
#endif
}

bool LightDmBridge::isLockHint() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_greeter) {
        return lightdm_greeter_get_lock_hint(static_cast<LightDMGreeter*>(m_greeter)) != FALSE;
    }
#endif
    return false;
}

std::string LightDmBridge::hostname() const {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_connected) {
        const gchar* h = lightdm_get_hostname();
        if (h && *h != '\0') {
            return std::string(h);
        }
    }
#endif
    char buf[128] = {0};
    if (::gethostname(buf, sizeof(buf) - 1) == 0 && buf[0] != '\0') {
        return std::string(buf);
    }
    return "giri-os";
}

std::string LightDmBridge::defaultSessionKey() const {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_greeter) {
        const gchar* s = lightdm_greeter_get_default_session_hint(static_cast<LightDMGreeter*>(m_greeter));
        if (s && *s != '\0') {
            return std::string(s);
        }
    }
#endif
    return "giri-space-classic";
}

std::vector<SessionOption> LightDmBridge::sessions() const {
    std::vector<SessionOption> out;
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    std::vector<SessionOption> raw;
    GList* list = lightdm_get_sessions();
    for (GList* item = list; item != nullptr; item = item->next) {
        auto* sess = static_cast<LightDMSession*>(item->data);
        if (!sess) {
            continue;
        }
        const gchar* key = lightdm_session_get_key(sess);
        const gchar* name = lightdm_session_get_name(sess);
        if (key && *key != '\0') {
            raw.push_back({key, (name && *name != '\0') ? name : key});
        }
    }
    // Deduplicate symlink aliases (e.g. default.desktop -> giri-space-classic.desktop)
    // while preferring explicit session keys over "default".
    std::set<std::string> seenCanon;
    std::set<std::string> seenNames;
    auto pushUnique = [&](const SessionOption& opt) {
        std::error_code ec;
        std::filesystem::path desktopPath = std::filesystem::path("/usr/share/xsessions") / (opt.key + ".desktop");
        std::string canon;
        if (std::filesystem::exists(desktopPath, ec)) {
            canon = std::filesystem::canonical(desktopPath, ec).string();
        }
        if (!canon.empty() && seenCanon.count(canon) > 0) {
            return;
        }
        if (seenNames.count(opt.name) > 0) {
            return;
        }
        if (!canon.empty()) {
            seenCanon.insert(canon);
        }
        seenNames.insert(opt.name);
        out.push_back(opt);
    };
    for (const auto& opt : raw) {
        if (opt.key != "default") {
            pushUnique(opt);
        }
    }
    for (const auto& opt : raw) {
        if (opt.key == "default") {
            pushUnique(opt);
        }
    }
#endif
    if (out.empty()) {
        out.push_back({"giri-space-classic", "Giri Horizon (Classic)"});
        out.push_back({"giri-space-modern", "Giri Horizon (Modern)"});
    }
    return out;
}

std::vector<girishell::MultiUserAccount> LightDmBridge::users() const {
    std::vector<girishell::MultiUserAccount> out;
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_userList) {
        GList* list = lightdm_user_list_get_users(static_cast<LightDMUserList*>(m_userList));
        for (GList* item = list; item != nullptr; item = item->next) {
            auto* u = static_cast<LightDMUser*>(item->data);
            if (!u) {
                continue;
            }
            const gchar* uname = lightdm_user_get_name(u);
            if (!uname || !giri_accounts_is_safe_username(uname)) {
                continue;
            }
            girishell::MultiUserAccount acc;
            acc.username = uname;
            const gchar* dname = lightdm_user_get_display_name(u);
            acc.displayName = (dname && *dname != '\0') ? dname : uname;
            const gchar* img = lightdm_user_get_image(u);
            if (img && *img != '\0') {
                acc.avatarPath = img;
            }
            acc.uid = static_cast<std::uint32_t>(lightdm_user_get_uid(u));
            acc.hasActiveSession = (lightdm_user_get_logged_in(u) != FALSE);
            acc.sessionLocked = acc.hasActiveSession;
            out.push_back(std::move(acc));
        }
    }
#endif
    // Fallback read-only discovery via POSIX getpwent() (never reads /etc/shadow)
    if (out.empty()) {
        giri_accounts_list_t list{};
        if (giri_accounts_discover(nullptr, &list) == GIRI_ACCOUNTS_OK) {
            for (std::size_t i = 0; i < list.count; ++i) {
                const auto& e = list.entries[i];
                girishell::MultiUserAccount acc;
                acc.username = e.username;
                acc.displayName = e.display_name;
                acc.avatarPath = e.avatar_path;
                acc.uid = e.uid;
                acc.accountDisabled = (e.locked_known && e.locked);
                out.push_back(std::move(acc));
            }
        }
    }
    return out;
}

bool LightDmBridge::authenticate(const std::string& username, std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!m_greeter || !m_connected) {
        outError = "Not connected to LightDM daemon.";
        return false;
    }
    if (!giri_accounts_is_safe_username(username.c_str())) {
        outError = "Invalid account identifier.";
        return false;
    }
    GError* gerr = nullptr;
    if (!lightdm_greeter_authenticate(static_cast<LightDMGreeter*>(m_greeter), username.c_str(), &gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Unable to start PAM authentication.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    (void)username;
    outError = "Authentication backend unavailable (no liblightdm-gobject-1).";
    return false;
#endif
}

bool LightDmBridge::respond(const char* secretUtf8, std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!m_greeter || !m_connected || !secretUtf8) {
        outError = "Authentication conversation not active.";
        return false;
    }
    GError* gerr = nullptr;
    if (!lightdm_greeter_respond(static_cast<LightDMGreeter*>(m_greeter), secretUtf8, &gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Failed to submit credentials to PAM.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    (void)secretUtf8;
    outError = "Authentication backend unavailable.";
    return false;
#endif
}

void LightDmBridge::cancelAuthentication() {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_greeter && m_connected) {
        GError* gerr = nullptr;
        (void)lightdm_greeter_cancel_authentication(static_cast<LightDMGreeter*>(m_greeter), &gerr);
        if (gerr) {
            g_error_free(gerr);
        }
    }
#endif
}

bool LightDmBridge::isAuthenticated() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (m_greeter && m_connected) {
        return lightdm_greeter_get_is_authenticated(static_cast<LightDMGreeter*>(m_greeter)) != FALSE;
    }
#endif
    return false;
}

bool LightDmBridge::startSession(const std::string& sessionKey, std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!m_greeter || !m_connected || !isAuthenticated()) {
        outError = "Refusing to start session before PAM authentication completes.";
        return false;
    }
    GError* gerr = nullptr;
    const gchar* key = sessionKey.empty() ? nullptr : sessionKey.c_str();
    if (!lightdm_greeter_start_session_sync(static_cast<LightDMGreeter*>(m_greeter), key, &gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Failed to start desktop session.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    (void)sessionKey;
    outError = "Session start unavailable without LightDM.";
    return false;
#endif
}

bool LightDmBridge::canSuspend() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    return m_connected && (lightdm_get_can_suspend() != FALSE);
#else
    return false;
#endif
}

bool LightDmBridge::canRestart() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    return m_connected && (lightdm_get_can_restart() != FALSE);
#else
    return false;
#endif
}

bool LightDmBridge::canShutdown() const noexcept {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    return m_connected && (lightdm_get_can_shutdown() != FALSE);
#else
    return false;
#endif
}

bool LightDmBridge::suspend(std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!canSuspend()) {
        outError = "Suspend is not permitted or supported in this environment.";
        return false;
    }
    GError* gerr = nullptr;
    if (!lightdm_suspend(&gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Suspend failed.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    outError = "Suspend unavailable without LightDM.";
    return false;
#endif
}

bool LightDmBridge::restart(std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!canRestart()) {
        outError = "Restart is not permitted in this environment.";
        return false;
    }
    GError* gerr = nullptr;
    if (!lightdm_restart(&gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Restart failed.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    outError = "Restart unavailable without LightDM.";
    return false;
#endif
}

bool LightDmBridge::shutdown(std::string& outError) {
#if defined(GIRI_HAVE_LIGHTDM_GOBJECT)
    if (!canShutdown()) {
        outError = "Shut down is not permitted in this environment.";
        return false;
    }
    GError* gerr = nullptr;
    if (!lightdm_shutdown(&gerr)) {
        outError = (gerr && gerr->message) ? gerr->message : "Shut down failed.";
        if (gerr) {
            g_error_free(gerr);
        }
        return false;
    }
    return true;
#else
    outError = "Shut down unavailable without LightDM.";
    return false;
#endif
}

} // namespace girigreeter
