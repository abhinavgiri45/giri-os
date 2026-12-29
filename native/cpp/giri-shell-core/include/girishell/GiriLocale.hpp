#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace girishell {

// Metadata and core UI string catalog covering English plus all 22 languages
// in the Eighth Schedule to the Constitution of India (23 languages total).
//
// Honesty contract:
// - Every non-English entry explicitly marks reviewStatus as "community-unreviewed"
//   unless independently reviewed by a qualified native speaker.
// - Translation coverage percentages are computed strictly from actual non-empty
//   keys present in the catalog, never fabricated.
struct LocaleEntry {
    const char* bcp47;
    const char* posixLocale;
    const char* englishName;
    const char* nativeName;
    const char* script;
    const char* regionDefault;
    const char* xkbLayout;
    const char* xkbVariant;
    const char* inputMethod;
    const char* preferredFonts;
    bool rtl;
    const char* reviewStatus;       // "source" | "community-unreviewed" | "reviewed"
    const char* greeting;
    const char* welcomeTitle;
    const char* welcomeTagline;
    const char* btnNext;
    const char* btnBack;
    const char* btnFinish;
    const char* btnSkip;
    const char* titleLanguage;
    const char* titleRegion;
    const char* titleKeyboard;
    const char* titleNetwork;
    const char* titleTimeZone;
    const char* titleAccount;
    const char* titleAppearance;
    const char* titleAccessibility;
    const char* titlePrivacy;
    const char* titleSummary;
    const char* appSettings;
    const char* appStore;
    const char* appUpdater;
    const char* appFiles;
};

class GiriLocale {
public:
    static const std::vector<LocaleEntry>& allLocales();
    static const LocaleEntry& findByBcp47(const std::string& bcp47);
    static const LocaleEntry& findByDisplayLabel(const std::string& label);
    static std::string displayLabel(const LocaleEntry& entry);
    static bool isRtl(const std::string& bcp47);
    static double coreCoveragePercent(const LocaleEntry& entry);
    static std::size_t totalCoreKeys();

    // Looks up a core UI string key for the given BCP-47 code with clean fallback to English.
    static std::string translate(const std::string& bcp47, const std::string& key);

    // Atomic 0600 symlink-safe persistence under ~/.config/giri/locale.json
    static std::string defaultConfigPath(const std::string& configDir = {});
    static bool saveActiveLocale(const std::string& path, const std::string& bcp47);
    static std::string loadActiveLocale(const std::string& path);
};

}  // namespace girishell
