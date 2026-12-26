#include "girishell/MultiUserStateMachine.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace girishell {
namespace {

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

} // namespace

const char* MultiUserStateMachine::stateName(MultiUserState s) noexcept {
    switch (s) {
        case MultiUserState::GreeterAccountSelect: return "GreeterAccountSelect";
        case MultiUserState::GreeterPasswordEntry: return "GreeterPasswordEntry";
        case MultiUserState::AuthInProgress: return "AuthInProgress";
        case MultiUserState::AuthFailed: return "AuthFailed";
        case MultiUserState::DesktopActive: return "DesktopActive";
        case MultiUserState::LockedCurrent: return "LockedCurrent";
        case MultiUserState::LockedSwitchUser: return "LockedSwitchUser";
        case MultiUserState::StartingNewSession: return "StartingNewSession";
        case MultiUserState::ExistingSessionAvailable: return "ExistingSessionAvailable";
        case MultiUserState::SwitchingSession: return "SwitchingSession";
        case MultiUserState::SessionEnding: return "SessionEnding";
    }
    return "Unknown";
}

bool MultiUserStateMachine::isSafeUsername(const std::string& username) noexcept {
    if (username.empty() || username.size() > 32U) {
        return false;
    }
    const auto first = static_cast<unsigned char>(username[0]);
    if (!((first >= 'a' && first <= 'z') || first == '_')) {
        return false;
    }
    for (std::size_t i = 1; i < username.size(); ++i) {
        const auto c = static_cast<unsigned char>(username[i]);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string MultiUserStateMachine::truncateDisplayName(const std::string& name, std::size_t maxChars) {
    if (name.empty() || maxChars < 4U) {
        return name;
    }
    // Count UTF-8 codepoint starts safely so multi-byte characters are never split.
    std::size_t chars = 0;
    std::size_t cutByte = name.size();
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto b = static_cast<unsigned char>(name[i]);
        if ((b & 0xC0U) != 0x80U) {
            if (chars == maxChars - 1U) {
                cutByte = i;
            }
            ++chars;
        }
    }
    if (chars <= maxChars) {
        return name;
    }
    return name.substr(0, cutByte) + "\xE2\x80\xA6";
}

std::string MultiUserStateMachine::formatInitial(const std::string& displayName, const std::string& username) {
    const std::string& src = !displayName.empty() ? displayName : username;
    if (src.empty()) {
        return "U";
    }
    const auto c = static_cast<unsigned char>(src[0]);
    if (c < 0x80U && std::isalnum(c)) {
        return std::string(1, static_cast<char>(std::toupper(c)));
    }
    // Extract first full UTF-8 character safely
    std::size_t n = 1;
    while (n < src.size() && (static_cast<unsigned char>(src[n]) & 0xC0U) == 0x80U) {
        ++n;
    }
    return src.substr(0, n);
}

MultiUserStateMachine::MultiUserStateMachine(bool lockHint, std::string lockedUsername)
    : m_lockHint(lockHint) {
    if (m_lockHint && isSafeUsername(lockedUsername)) {
        m_activeSessionUsername = lockedUsername;
        m_selectedUsername = lockedUsername;
        m_state = MultiUserState::LockedCurrent;
    } else {
        m_state = MultiUserState::GreeterAccountSelect;
    }
}

void MultiUserStateMachine::setAccounts(std::vector<MultiUserAccount> accounts) {
    std::vector<MultiUserAccount> filtered;
    filtered.reserve(accounts.size());
    std::map<std::string, std::size_t> nameCounts;

    for (auto& acc : accounts) {
        if (!isSafeUsername(acc.username)) {
            continue;
        }
        // Deduplicate by immutable POSIX username
        const bool dupUser = std::any_of(filtered.begin(), filtered.end(), [&](const MultiUserAccount& e) {
            return e.username == acc.username;
        });
        if (dupUser) {
            continue;
        }
        if (acc.displayName.empty()) {
            acc.displayName = acc.username;
        }
        acc.disambiguateUsername = false;
        ++nameCounts[toLowerCopy(acc.displayName)];
        filtered.push_back(std::move(acc));
    }

    for (auto& acc : filtered) {
        if (nameCounts[toLowerCopy(acc.displayName)] > 1U) {
            acc.disambiguateUsername = true;
        }
    }

    m_accounts = std::move(filtered);

    // If lock hint was set without explicit user and exactly one active session exists, pre-select it.
    if (m_lockHint && m_activeSessionUsername.empty()) {
        std::vector<const MultiUserAccount*> active;
        for (const auto& a : m_accounts) {
            if (a.hasActiveSession && !a.accountDisabled) {
                active.push_back(&a);
            }
        }
        if (active.size() == 1U) {
            m_activeSessionUsername = active[0]->username;
            m_selectedUsername = active[0]->username;
            m_state = MultiUserState::LockedCurrent;
        }
    }

    // Handle deleted account safely
    if (!m_selectedUsername.empty() && findAccount(m_selectedUsername) == nullptr) {
        m_selectedUsername.clear();
        m_lastError = "The previously selected account is no longer available.";
        if (m_state != MultiUserState::DesktopActive && m_state != MultiUserState::SessionEnding) {
            m_state = MultiUserState::GreeterAccountSelect;
        }
    }

    // Single-account startup convenience: keep account pre-selected for password-only login
    if (m_accounts.size() == 1U && !m_accounts[0].accountDisabled && m_selectedUsername.empty()) {
        if (m_state == MultiUserState::GreeterAccountSelect) {
            m_selectedUsername = m_accounts[0].username;
            m_state = MultiUserState::GreeterPasswordEntry;
        }
    }
}

const MultiUserAccount* MultiUserStateMachine::findAccount(const std::string& username) const noexcept {
    for (const auto& a : m_accounts) {
        if (a.username == username) {
            return &a;
        }
    }
    return nullptr;
}

const MultiUserAccount* MultiUserStateMachine::selectedAccount() const noexcept {
    return findAccount(m_selectedUsername);
}

bool MultiUserStateMachine::showSwitchUserAction() const noexcept {
    int enabledCount = 0;
    for (const auto& a : m_accounts) {
        if (!a.accountDisabled) {
            ++enabledCount;
        }
    }
    return enabledCount > 1;
}

MultiUserTransitionResult MultiUserStateMachine::selectAccount(const std::string& username) {
    if (m_state == MultiUserState::AuthInProgress ||
        m_state == MultiUserState::StartingNewSession ||
        m_state == MultiUserState::SwitchingSession) {
        return {false, m_state, "Authentication or session switch already in progress."};
    }
    if (!isSafeUsername(username)) {
        return {false, m_state, "Invalid account identifier."};
    }
    const MultiUserAccount* acc = findAccount(username);
    if (!acc) {
        return {false, m_state, "Selected account is not available."};
    }
    if (acc->accountDisabled) {
        return {false, m_state, "This account is disabled and cannot sign in."};
    }
    m_selectedUsername = acc->username;
    m_lastError.clear();
    if (m_state == MultiUserState::LockedSwitchUser && acc->username == m_activeSessionUsername) {
        m_state = MultiUserState::LockedCurrent;
        return {true, m_state, "Returned to locked current session."};
    }
    if (acc->hasActiveSession && m_state == MultiUserState::LockedSwitchUser) {
        m_state = MultiUserState::ExistingSessionAvailable;
        return {true, m_state, "Existing session selected; enter password to unlock and switch."};
    }
    m_state = MultiUserState::GreeterPasswordEntry;
    return {true, m_state, "Account selected; password required."};
}

MultiUserTransitionResult MultiUserStateMachine::backToAccountList() {
    if (m_state == MultiUserState::AuthInProgress ||
        m_state == MultiUserState::StartingNewSession ||
        m_state == MultiUserState::SwitchingSession) {
        return {false, m_state, "Cannot leave while authentication or switching is active."};
    }
    m_lastError.clear();
    if (!m_activeSessionUsername.empty()) {
        m_state = MultiUserState::LockedSwitchUser;
    } else {
        m_selectedUsername.clear();
        m_state = MultiUserState::GreeterAccountSelect;
    }
    return {true, m_state, "Returned to account selection."};
}

MultiUserTransitionResult MultiUserStateMachine::beginAuthentication() {
    if (m_state == MultiUserState::AuthInProgress) {
        return {false, m_state, "Duplicate authentication request rejected."};
    }
    if (m_state != MultiUserState::GreeterPasswordEntry &&
        m_state != MultiUserState::LockedCurrent &&
        m_state != MultiUserState::ExistingSessionAvailable &&
        m_state != MultiUserState::AuthFailed) {
        return {false, m_state, "Select an account before authenticating."};
    }
    const MultiUserAccount* acc = selectedAccount();
    if (!acc || acc->accountDisabled) {
        return {false, m_state, "Selected account is unavailable or disabled."};
    }
    m_authOriginState = (m_state == MultiUserState::AuthFailed) ? m_authOriginState : m_state;
    m_lastError.clear();
    m_state = MultiUserState::AuthInProgress;
    return {true, m_state, "Authenticating via PAM / LightDM."};
}

MultiUserTransitionResult MultiUserStateMachine::authenticationFailed(const std::string& message) {
    if (m_state != MultiUserState::AuthInProgress) {
        return {false, m_state, "No authentication is currently in progress."};
    }
    m_lastError = message.empty() ? "Password is incorrect. Please try again." : message;
    // Fail-closed: locked sessions remain explicitly locked (never expose desktop).
    if (m_authOriginState == MultiUserState::LockedCurrent) {
        m_state = MultiUserState::LockedCurrent;
    } else {
        m_state = MultiUserState::AuthFailed;
    }
    return {true, m_state, m_lastError};
}

MultiUserTransitionResult MultiUserStateMachine::authenticationSucceeded() {
    if (m_state != MultiUserState::AuthInProgress) {
        return {false, m_state, "No authentication is currently in progress."};
    }
    const MultiUserAccount* acc = selectedAccount();
    if (!acc) {
        m_state = MultiUserState::AuthFailed;
        m_lastError = "Account disappeared during authentication.";
        return {false, m_state, m_lastError};
    }
    m_lastError.clear();
    if (m_authOriginState == MultiUserState::LockedCurrent ||
        m_authOriginState == MultiUserState::ExistingSessionAvailable ||
        acc->hasActiveSession) {
        m_state = MultiUserState::SwitchingSession;
    } else {
        m_state = MultiUserState::StartingNewSession;
    }
    return {true, m_state, "Authentication succeeded; activating session."};
}

MultiUserTransitionResult MultiUserStateMachine::completeSessionStartOrSwitch() {
    if (m_state != MultiUserState::StartingNewSession && m_state != MultiUserState::SwitchingSession) {
        return {false, m_state, "No session transition is in progress."};
    }
    m_activeSessionUsername = m_selectedUsername;
    m_state = MultiUserState::DesktopActive;
    m_lastError.clear();
    return {true, m_state, "Desktop session active."};
}

MultiUserTransitionResult MultiUserStateMachine::lockCurrentSession(const std::string& activeUsername) {
    if (!isSafeUsername(activeUsername)) {
        return {false, m_state, "Cannot lock without trusted active username."};
    }
    m_activeSessionUsername = activeUsername;
    m_selectedUsername = activeUsername;
    m_lockHint = true;
    m_lastError.clear();
    m_state = MultiUserState::LockedCurrent;
    return {true, m_state, "Current session locked."};
}

MultiUserTransitionResult MultiUserStateMachine::openSwitchUser() {
    if (m_state != MultiUserState::LockedCurrent && m_state != MultiUserState::DesktopActive) {
        return {false, m_state, "Switch user is unavailable in the current state."};
    }
    m_lastError.clear();
    m_state = MultiUserState::LockedSwitchUser;
    return {true, m_state, "Select another account to switch (current session stays locked)."};
}

MultiUserTransitionResult MultiUserStateMachine::returnToLockedCurrent() {
    if (m_activeSessionUsername.empty() || !findAccount(m_activeSessionUsername)) {
        m_state = MultiUserState::GreeterAccountSelect;
        return {false, m_state, "No active locked session to return to."};
    }
    m_selectedUsername = m_activeSessionUsername;
    m_lastError.clear();
    m_state = MultiUserState::LockedCurrent;
    return {true, m_state, "Returned to locked current session."};
}

MultiUserTransitionResult MultiUserStateMachine::beginSessionEnd() {
    if (m_state != MultiUserState::DesktopActive && m_state != MultiUserState::LockedCurrent) {
        return {false, m_state, "No active session to end."};
    }
    m_state = MultiUserState::SessionEnding;
    return {true, m_state, "Ending session."};
}

MultiUserTransitionResult MultiUserStateMachine::finishSessionEnd() {
    if (m_state != MultiUserState::SessionEnding) {
        return {false, m_state, "Session is not ending."};
    }
    m_activeSessionUsername.clear();
    m_selectedUsername.clear();
    m_lockHint = false;
    m_lastError.clear();
    m_state = MultiUserState::GreeterAccountSelect;
    return {true, m_state, "Returned to greeter account selection."};
}

} // namespace girishell
