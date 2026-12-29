#pragma once

#include <string>
#include <vector>

namespace girishell {

struct CalamaresValidationReport {
    bool ok{false};
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

// Pure C++20 read-only safety validator for Giri OS Calamares installer config.
// Ensures no live-session sudoers leak, no autologin, referenced branding assets
// exist, and required BIOS/UEFI bootloader modules are configured.
class CalamaresConfigValidator {
public:
    static CalamaresValidationReport validateDirectory(const std::string& calamaresDir);
};

}  // namespace girishell
