#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

extern "C" {
#include "giriaccounts/giriaccounts.h"
}

namespace fs = std::filesystem;

TEST(GiriAccountsTest, ValidatesSafeUsernamesAndLoginShells) {
    EXPECT_TRUE(giri_accounts_is_safe_username("abhinav"));
    EXPECT_TRUE(giri_accounts_is_safe_username("_service1"));
    EXPECT_TRUE(giri_accounts_is_safe_username("dev-user"));

    EXPECT_FALSE(giri_accounts_is_safe_username(nullptr));
    EXPECT_FALSE(giri_accounts_is_safe_username(""));
    EXPECT_FALSE(giri_accounts_is_safe_username("bad;user"));
    EXPECT_FALSE(giri_accounts_is_safe_username("../root"));
    EXPECT_FALSE(giri_accounts_is_safe_username("Upper"));

    EXPECT_TRUE(giri_accounts_is_login_shell("/bin/bash"));
    EXPECT_TRUE(giri_accounts_is_login_shell("/bin/zsh"));
    EXPECT_FALSE(giri_accounts_is_login_shell("/usr/sbin/nologin"));
    EXPECT_FALSE(giri_accounts_is_login_shell("/sbin/nologin"));
    EXPECT_FALSE(giri_accounts_is_login_shell("/bin/false"));
    EXPECT_FALSE(giri_accounts_is_login_shell(nullptr));
}

TEST(GiriAccountsTest, ReadsUidBoundsFromLoginDefs) {
    const fs::path tmp = fs::temp_directory_path() / ("giri_login_defs_" + std::to_string(::getpid()));
    {
        std::ofstream ofs(tmp);
        ofs << "# Sample Debian login.defs\n"
            << "UID_MIN 1000\n"
            << "UID_MAX 59999\n";
    }
    uint32_t umin = 0;
    uint32_t umax = 0;
    EXPECT_EQ(giri_accounts_read_uid_bounds(tmp.c_str(), &umin, &umax), GIRI_ACCOUNTS_OK);
    EXPECT_EQ(umin, 1000U);
    EXPECT_EQ(umax, 59999U);

    std::error_code ec;
    fs::remove(tmp, ec);
}

TEST(GiriAccountsTest, ParsesLoginctlSessionsSafely) {
    giri_session_entry_t sessions[4]{};
    size_t count = 0;
    const char* sample =
        "c1 1000 alice seat0 tty7\n"
        "c2 1001 bob seat0 tty8\n";
    ASSERT_EQ(giri_accounts_parse_loginctl(sample, sessions, 4U, &count), GIRI_ACCOUNTS_OK);
    ASSERT_EQ(count, 2U);
    EXPECT_STREQ(sessions[0].session_id, "c1");
    EXPECT_EQ(sessions[0].uid, 1000);
    EXPECT_STREQ(sessions[0].username, "alice");
    EXPECT_STREQ(sessions[1].session_id, "c2");
    EXPECT_STREQ(sessions[1].username, "bob");
}

TEST(GiriAccountsTest, SwitchPlanEnforcesLockFirstAndRefusesLockedOrUnknown) {
    giri_accounts_list_t list{};
    list.available = true;
    list.count = 4U;

    std::strcpy(list.entries[0].username, "alice");
    list.entries[0].is_current = true;
    std::strcpy(list.entries[1].username, "bob");
    std::strcpy(list.entries[2].username, "carol");
    std::strcpy(list.entries[3].username, "dave");
    list.entries[3].locked_known = true;
    list.entries[3].locked = true;

    giri_session_entry_t sessions[1]{};
    std::strcpy(sessions[0].session_id, "c2");
    std::strcpy(sessions[0].username, "bob");

    giri_switch_plan_t plan{};
    // Current user -> lock current
    ASSERT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "alice", &plan), GIRI_ACCOUNTS_OK);
    EXPECT_EQ(plan.action, GIRI_SWITCH_LOCK_CURRENT);
    EXPECT_TRUE(plan.lock_current_first);

    // Invalid session buffer when count > 0 must fail closed
    EXPECT_EQ(giri_accounts_build_switch_plan(&list, nullptr, 1U, "bob", &plan), GIRI_ACCOUNTS_ERR_INVALID_ARG);

    // Existing session -> lock first, then activate session c2
    ASSERT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "bob", &plan), GIRI_ACCOUNTS_OK);
    EXPECT_EQ(plan.action, GIRI_SWITCH_ACTIVATE_SESSION);
    EXPECT_TRUE(plan.lock_current_first);
    EXPECT_STREQ(plan.target_session_id, "c2");

    // No session -> lock first, then LightDM PAM switch
    ASSERT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "carol", &plan), GIRI_ACCOUNTS_OK);
    EXPECT_EQ(plan.action, GIRI_SWITCH_DM_TOOL_USER);
    EXPECT_TRUE(plan.lock_current_first);

    // Locked or unknown -> denied
    EXPECT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "dave", &plan), GIRI_ACCOUNTS_ERR_LOCKED);
    EXPECT_EQ(plan.action, GIRI_SWITCH_DENY);
    EXPECT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "ghost", &plan), GIRI_ACCOUNTS_ERR_NOT_FOUND);
    EXPECT_EQ(giri_accounts_build_switch_plan(&list, sessions, 1U, "bad;user", &plan), GIRI_ACCOUNTS_ERR_INVALID_ARG);
}
