#include <gtest/gtest.h>

#include "girishell/MultiUserStateMachine.hpp"

using girishell::MultiUserAccount;
using girishell::MultiUserState;
using girishell::MultiUserStateMachine;

namespace {

std::vector<MultiUserAccount> makeSampleAccounts() {
    return {
        {"alice", "Alice Verma", "", 1001, true, true, false, "2", false},
        {"bob", "Bob Singh", "/var/lib/AccountsService/icons/bob", 1002, false, false, false, "", false}
    };
}

} // namespace

TEST(MultiUserStateMachineTest, StartupSelectPasswordLoginAndNoUsernameTyping) {
    MultiUserStateMachine sm;
    sm.setAccounts(makeSampleAccounts());
    EXPECT_EQ(sm.state(), MultiUserState::GreeterAccountSelect);
    EXPECT_FALSE(sm.requiresUsernameInput());
    EXPECT_TRUE(sm.showSwitchUserAction());

    // Cannot authenticate before choosing an account
    EXPECT_FALSE(sm.beginAuthentication().accepted);

    auto sel = sm.selectAccount("bob");
    EXPECT_TRUE(sel.accepted);
    EXPECT_EQ(sm.state(), MultiUserState::GreeterPasswordEntry);
    EXPECT_EQ(sm.selectedUsername(), "bob");

    auto auth = sm.beginAuthentication();
    EXPECT_TRUE(auth.accepted);
    EXPECT_EQ(sm.state(), MultiUserState::AuthInProgress);

    // Duplicate auth request rejected
    EXPECT_FALSE(sm.beginAuthentication().accepted);
    // Switching while auth in progress rejected
    EXPECT_FALSE(sm.selectAccount("alice").accepted);
    EXPECT_FALSE(sm.backToAccountList().accepted);

    // Failed auth remains in AuthFailed with bob still selected
    EXPECT_TRUE(sm.authenticationFailed("Wrong password").accepted);
    EXPECT_EQ(sm.state(), MultiUserState::AuthFailed);
    EXPECT_EQ(sm.selectedUsername(), "bob");

    // Retry succeeds -> StartingNewSession -> DesktopActive
    EXPECT_TRUE(sm.beginAuthentication().accepted);
    EXPECT_TRUE(sm.authenticationSucceeded().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::StartingNewSession);
    EXPECT_TRUE(sm.completeSessionStartOrSwitch().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::DesktopActive);
    EXPECT_EQ(sm.activeSessionUsername(), "bob");
}

TEST(MultiUserStateMachineTest, LockedCurrentRejectsBadPasswordAndSwitchesCleanly) {
    MultiUserStateMachine sm(/*lockHint=*/true, "alice");
    sm.setAccounts(makeSampleAccounts());
    EXPECT_EQ(sm.state(), MultiUserState::LockedCurrent);
    EXPECT_EQ(sm.selectedUsername(), "alice");

    // Wrong password stays strictly LockedCurrent (never exposes desktop)
    EXPECT_TRUE(sm.beginAuthentication().accepted);
    EXPECT_TRUE(sm.authenticationFailed("").accepted);
    EXPECT_EQ(sm.state(), MultiUserState::LockedCurrent);
    EXPECT_EQ(sm.selectedUsername(), "alice");

    // Switch user preserves alice and shows accounts
    EXPECT_TRUE(sm.openSwitchUser().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::LockedSwitchUser);

    // Returning to alice goes straight back to LockedCurrent
    EXPECT_TRUE(sm.selectAccount("alice").accepted);
    EXPECT_EQ(sm.state(), MultiUserState::LockedCurrent);

    // Switching to bob starts separate session; switching back to alice activates existing
    EXPECT_TRUE(sm.openSwitchUser().accepted);
    EXPECT_TRUE(sm.selectAccount("bob").accepted);
    EXPECT_EQ(sm.state(), MultiUserState::GreeterPasswordEntry);
    EXPECT_TRUE(sm.beginAuthentication().accepted);
    EXPECT_TRUE(sm.authenticationSucceeded().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::StartingNewSession);
    EXPECT_TRUE(sm.completeSessionStartOrSwitch().accepted);
    EXPECT_EQ(sm.activeSessionUsername(), "bob");

    // Logout bob returns cleanly to greeter
    EXPECT_TRUE(sm.beginSessionEnd().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::SessionEnding);
    EXPECT_TRUE(sm.finishSessionEnd().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::GreeterAccountSelect);
}

TEST(MultiUserStateMachineTest, DuplicateDisplayNamesAndUnsafeOrDisabledAccounts) {
    MultiUserStateMachine sm;
    sm.setAccounts({
        {"alex", "Alex Rivera", "", 1001, false, false, false, "", false},
        {"arivera", "Alex Rivera", "", 1002, false, false, false, "", false},
        {"locked_u", "Disabled User", "", 1003, false, false, true, "", false},
        {"bad;name", "Injector", "", 1004, false, false, false, "", false},
        {"alex", "Duplicate Entry", "", 1001, false, false, false, "", false}
    });
    ASSERT_EQ(sm.accounts().size(), 3U);
    EXPECT_TRUE(sm.accounts()[0].disambiguateUsername);
    EXPECT_TRUE(sm.accounts()[1].disambiguateUsername);
    EXPECT_FALSE(sm.accounts()[2].disambiguateUsername);

    // Disabled and unsafe accounts rejected
    EXPECT_FALSE(sm.selectAccount("locked_u").accepted);
    EXPECT_FALSE(sm.selectAccount("bad;name").accepted);
    EXPECT_FALSE(sm.selectAccount("nonexistent").accepted);

    // Authentication always targets immutable username
    EXPECT_TRUE(sm.selectAccount("arivera").accepted);
    EXPECT_EQ(sm.selectedUsername(), "arivera");
}

TEST(MultiUserStateMachineTest, SingleAccountAutoSelectsAndDeletedAccountResets) {
    MultiUserStateMachine sm;
    sm.setAccounts({{"solo", "Very Long Display Name Exceeding Limit Gracefully", "", 1001, false, false, false, "", false}});
    EXPECT_EQ(sm.state(), MultiUserState::GreeterPasswordEntry);
    EXPECT_EQ(sm.selectedUsername(), "solo");
    EXPECT_FALSE(sm.showSwitchUserAction());
    EXPECT_LE(MultiUserStateMachine::truncateDisplayName(sm.accounts()[0].displayName, 24).size(), 28U);
    EXPECT_EQ(MultiUserStateMachine::formatInitial("", "solo"), "S");

    // Account deleted externally -> safely clears selection and returns to GreeterAccountSelect
    sm.setAccounts({});
    EXPECT_EQ(sm.state(), MultiUserState::GreeterAccountSelect);
    EXPECT_TRUE(sm.selectedUsername().empty());
    EXPECT_FALSE(sm.lastError().empty());
}

TEST(MultiUserStateMachineTest, ExistingActiveSessionSelectionOnSwitch) {
    MultiUserStateMachine sm(/*lockHint=*/true, "bob");
    sm.setAccounts({
        {"alice", "Alice", "", 1001, true, true, false, "2", false},
        {"bob", "Bob", "", 1002, true, true, false, "4", false}
    });
    EXPECT_TRUE(sm.openSwitchUser().accepted);
    EXPECT_TRUE(sm.selectAccount("alice").accepted);
    EXPECT_EQ(sm.state(), MultiUserState::ExistingSessionAvailable);
    EXPECT_TRUE(sm.beginAuthentication().accepted);
    EXPECT_TRUE(sm.authenticationSucceeded().accepted);
    EXPECT_EQ(sm.state(), MultiUserState::SwitchingSession);
    EXPECT_TRUE(sm.completeSessionStartOrSwitch().accepted);
    EXPECT_EQ(sm.activeSessionUsername(), "alice");
}
