#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace girishell {

// Explicit M1.7 multi-user login, lock, and switching state model.
enum class MultiUserState {
    GreeterAccountSelect = 0,
    GreeterPasswordEntry,
    AuthInProgress,
    AuthFailed,
    DesktopActive,
    LockedCurrent,
    LockedSwitchUser,
    StartingNewSession,
    ExistingSessionAvailable,
    SwitchingSession,
    SessionEnding
};

struct MultiUserAccount {
    std::string username;       // Immutable POSIX authentication identifier (NEVER display name!)
    std::string displayName;    // Human-facing display name (may collide across accounts)
    std::string avatarPath;     // Optional readable image path; empty triggers initial-badge fallback
    std::uint32_t uid{0};
    bool hasActiveSession{false};
    bool sessionLocked{false};
    bool accountDisabled{false};
    std::string activeSessionId;
    bool disambiguateUsername{false}; // Auto-set when two+ accounts share a display name
};

struct MultiUserTransitionResult {
    bool accepted{false};
    MultiUserState state{MultiUserState::GreeterAccountSelect};
    std::string reason;
};

class MultiUserStateMachine {
public:
    static const char* stateName(MultiUserState s) noexcept;
    static bool isSafeUsername(const std::string& username) noexcept;
    static std::string truncateDisplayName(const std::string& name, std::size_t maxChars = 28);
    static std::string formatInitial(const std::string& displayName, const std::string& username);

    explicit MultiUserStateMachine(bool lockHint = false, std::string lockedUsername = {});

    // Refreshes available human accounts, computes duplicate-name disambiguation,
    // filters unsafe usernames, and preserves/clamps selection if an account was removed.
    void setAccounts(std::vector<MultiUserAccount> accounts);
    const std::vector<MultiUserAccount>& accounts() const noexcept { return m_accounts; }
    const MultiUserAccount* findAccount(const std::string& username) const noexcept;
    const MultiUserAccount* selectedAccount() const noexcept;

    MultiUserState state() const noexcept { return m_state; }
    const std::string& selectedUsername() const noexcept { return m_selectedUsername; }
    const std::string& activeSessionUsername() const noexcept { return m_activeSessionUsername; }
    const std::string& lastError() const noexcept { return m_lastError; }
    bool showSwitchUserAction() const noexcept;
    bool requiresUsernameInput() const noexcept { return false; } // Windows-style profile selection

    // State transitions (strictly fail-closed against duplicate auth/switch races)
    MultiUserTransitionResult selectAccount(const std::string& username);
    MultiUserTransitionResult backToAccountList();
    MultiUserTransitionResult beginAuthentication();
    MultiUserTransitionResult authenticationFailed(const std::string& message);
    MultiUserTransitionResult authenticationSucceeded();
    MultiUserTransitionResult completeSessionStartOrSwitch();
    MultiUserTransitionResult lockCurrentSession(const std::string& activeUsername);
    MultiUserTransitionResult openSwitchUser();
    MultiUserTransitionResult returnToLockedCurrent();
    MultiUserTransitionResult beginSessionEnd();
    MultiUserTransitionResult finishSessionEnd();

private:
    bool m_lockHint{false};
    MultiUserState m_state{MultiUserState::GreeterAccountSelect};
    std::vector<MultiUserAccount> m_accounts;
    std::string m_selectedUsername;
    std::string m_activeSessionUsername;
    std::string m_lastError;
    MultiUserState m_authOriginState{MultiUserState::GreeterPasswordEntry};
};

} // namespace girishell
