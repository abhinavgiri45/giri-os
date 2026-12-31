#include "girishell/GiriLocale.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace girishell {
namespace {

constexpr std::size_t kCoreKeyCount = 21;

bool isValidBcp47(const std::string& code) {
    if (code.size() < 2 || code.size() > 16) {
        return false;
    }
    return std::all_of(code.begin(), code.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_';
    });
}

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool writeTextAtomic0600(const std::string& path, const std::string& content) {
    if (path.empty()) {
        return false;
    }
    struct stat st {};
    if (lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
        return false;
    }
    fs::path p(path);
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    int fd = mkstemp(buf.data());
    if (fd < 0) {
        return false;
    }
    (void)fchmod(fd, 0600);
    const char* ptr = content.data();
    std::size_t rem = content.size();
    bool ok = true;
    while (rem > 0) {
        ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        ptr += n;
        rem -= static_cast<std::size_t>(n);
    }
    if (ok && fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    if (!ok || std::rename(buf.data(), path.c_str()) != 0) {
        ::unlink(buf.data());
        return false;
    }
    return true;
}

const char* keyPointer(const LocaleEntry& e, const std::string& key) {
    if (key == "greeting") return e.greeting;
    if (key == "welcome_title") return e.welcomeTitle;
    if (key == "welcome_tagline") return e.welcomeTagline;
    if (key == "next") return e.btnNext;
    if (key == "back") return e.btnBack;
    if (key == "finish") return e.btnFinish;
    if (key == "skip") return e.btnSkip;
    if (key == "language_title") return e.titleLanguage;
    if (key == "region_title") return e.titleRegion;
    if (key == "keyboard_title") return e.titleKeyboard;
    if (key == "network_title") return e.titleNetwork;
    if (key == "timezone_title") return e.titleTimeZone;
    if (key == "account_title") return e.titleAccount;
    if (key == "appearance_title") return e.titleAppearance;
    if (key == "accessibility_title") return e.titleAccessibility;
    if (key == "privacy_title") return e.titlePrivacy;
    if (key == "summary_title") return e.titleSummary;
    if (key == "settings") return e.appSettings;
    if (key == "store") return e.appStore;
    if (key == "updater") return e.appUpdater;
    if (key == "files") return e.appFiles;
    return "";
}

}  // namespace

const std::vector<LocaleEntry>& GiriLocale::allLocales() {
    static const std::vector<LocaleEntry> kCatalog = {
        {
            "en-US", "en_US.UTF-8", "English", "English (United States)", "Latin",
            "India (IN)", "us", "", "Direct (XKB)", "Inter, Noto Sans, DejaVu Sans", false, "source",
            "Hello", "Welcome to Giri OS", "A new way to experience computing.",
            "Next", "Back", "Finish", "Skip",
            "Choose Your Language", "Region & Locale", "Keyboard Layout", "Network & Offline Setup",
            "Time Zone", "Confirm Profile Details", "Appearance", "Accessibility",
            "Privacy & Zero Telemetry", "Ready to Launch Giri Horizon",
            "Giri Settings", "Giri Store", "Giri Update Manager", "Giri Files"
        },
        {
            "as-IN", "as_IN.UTF-8", "Assamese", "অসমীয়া", "Bengali-Assamese",
            "India (IN)", "in", "asm-kagapa", "IBus (m17n)", "Noto Sans Bengali, Lohit Assamese", false, "community-unreviewed",
            "নমস্কাৰ", "গিৰি অ'এছলৈ স্বাগতম", "কম্পিউটিং অনুভৱ কৰাৰ এটা নতুন উপায়।",
            "পৰৱৰ্তী", "পিছলৈ", "সমাপ্ত", "এৰাই যাওক",
            "আপোনাৰ ভাষা বাছক", "অঞ্চল আৰু লোকেল", "কীব'ৰ্ড বিন্যাস", "নেটৱৰ্ক",
            "সময় অঞ্চল", "একাউণ্ট বিৱৰণ", "দৃশ্যমানতা", "অভিগম্যতা",
            "গোপনীয়তা", "আৰম্ভ কৰিবলৈ সাজু",
            "ছেটিংছ", "গিৰি ষ্ট'ৰ", "আপডেট", "ফাইলসমূহ"
        },
        {
            "bn-IN", "bn_IN.UTF-8", "Bengali", "বাংলা", "Bengali",
            "India (IN)", "in", "ben", "IBus (m17n)", "Noto Sans Bengali, Lohit Bengali", false, "community-unreviewed",
            "নমস্কার", "গিরি ওএসে স্বাগতম", "কম্পিউটিংয়ের এক নতুন অভিজ্ঞতা।",
            "পরবর্তী", "পেছনে", "সম্পন্ন", "এড়িয়ে যান",
            "আপনার ভাষা নির্বাচন করুন", "অঞ্চল ও লোকেল", "কীবোর্ড বিন্যাস", "নেটওয়ার্ক",
            "সময় অঞ্চল", "অ্যাকাউন্ট তথ্য", "চেহারা", "সহজলভ্যতা",
            "গোপনীয়তা", "শুরু করার জন্য প্রস্তুত",
            "সেটিংস", "গিরি স্টোর", "আপডেট", "ফাইল"
        },
        {
            "brx-IN", "brx_IN.UTF-8", "Bodo", "बड़ो", "Devanagari",
            "India (IN)", "in", "deva", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "खुलुमबाय", "गिरि ओएस आव बरायबाय", "कम्पिउटिंनि मोनसे गोदान आदाब।",
            "उनाव", "उल्टा", "जोबबाय", "गारना दो",
            "राव सायख'", "ओनसोल", "किबर्ड", "नेटवर्क",
            "सम मण्डल", "एकाउन्ट", "नुथाय", "मोजां खाबु",
            "गुमुर", "जागायनो थियारि",
            "सेटिं", "गिरि स्टोर", "आपडेट", "फाइलफोर"
        },
        {
            "doi-IN", "doi_IN.UTF-8", "Dogri", "डोगरी", "Devanagari",
            "India (IN)", "in", "deva", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमस्ते", "गिरि ओएस च तुंदा सुआगत ऐ", "कंप्यूटिंग दा इक नवां तरीका।",
            "अग्गें", "पिच्छें", "पूरा करो", "छड्डो",
            "अपनी भाशा चुनो", "इलाका ते लोकेल", "कीबोर्ड लेआउट", "नेटवर्क",
            "समां खेत्तर", "खाता जानकारी", "दिखावट", "पहुंचयोग्यता",
            "निजता", "शुरू करने लेई तैयार",
            "सेटिंगां", "गिरि स्टोर", "अपडेट", "फाइलां"
        },
        {
            "gu-IN", "gu_IN.UTF-8", "Gujarati", "ગુજરાતી", "Gujarati",
            "India (IN)", "in", "guj", "IBus (m17n)", "Noto Sans Gujarati, Lohit Gujarati", false, "community-unreviewed",
            "નમસ્તે", "ગિરિ ઓએસમાં આપનું સ્વાગત છે", "કમ્પ્યુટિંગનો એક નવો અનુભવ.",
            "આગળ", "પાછળ", "પૂર્ણ", "છોડો",
            "તમારી ભાષા પસંદ કરો", "પ્રદેશ અને લોકેલ", "કીબોર્ડ લેઆઉટ", "નેટવર્ક",
            "સમય ક્ષેત્ર", "એકાઉન્ટ વિગતો", "દેખાવ", "સુલભતા",
            "ગોપનીયતા", "શરૂ કરવા તૈયાર",
            "સેટિંગ્સ", "ગિરિ સ્ટોર", "અપડેટ્સ", "ફાઇલો"
        },
        {
            "hi-IN", "hi_IN.UTF-8", "Hindi", "हिन्दी", "Devanagari",
            "India (IN)", "in", "hin-kagapa", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमस्ते", "गिरि ओएस में आपका स्वागत है", "कंप्यूटिंग का एक नया अनुभव।",
            "आगे", "पीछे", "समाप्त", "छोड़ें",
            "अपनी भाषा चुनें", "क्षेत्र और लोकैल", "कीबोर्ड लेआउट", "नेटवर्क और ऑफ़लाइन सेटअप",
            "समय क्षेत्र", "प्रोफ़ाइल विवरण", "दिखावट", "सुगम्यता",
            "गोपनीयता और शून्य टेलीमेट्री", "गिरि होराइज़न शुरू करने के लिए तैयार",
            "गिरि सेटिंग्स", "गिरि स्टोर", "गिरि अपडेट", "गिरि फ़ाइलें"
        },
        {
            "kn-IN", "kn_IN.UTF-8", "Kannada", "ಕನ್ನಡ", "Kannada",
            "India (IN)", "in", "kan", "IBus (m17n)", "Noto Sans Kannada, Lohit Kannada", false, "community-unreviewed",
            "ನಮಸ್ಕಾರ", "ಗಿರಿ ಓಎಸ್‌ಗೆ ಸ್ವಾಗತ", "ಕಂಪ್ಯೂಟಿಂಗ್ ಅನುಭವಿಸುವ ಹೊಸ ದಾರಿ.",
            "ಮುಂದೆ", "ಹಿಂದೆ", "ಮುಗಿಸಿ", "ಬಿಡಿ",
            "ನಿಮ್ಮ ಭಾಷೆಯನ್ನು ಆಯ್ಕೆಮಾಡಿ", "ಪ್ರದೇಶ ಮತ್ತು ಲೋಕೇಲ್", "ಕೀಬೋರ್ಡ್ ವಿನ್ಯಾಸ", "ನೆಟ್‌ವರ್ಕ್",
            "ಸಮಯ ವಲಯ", "ಖಾತೆ ವಿವರಗಳು", "ನೋಟ", "ಪ್ರವೇಶಸಾಧ್ಯತೆ",
            "ಗೌಪ್ಯತೆ", "ಪ್ರಾರಂಭಿಸಲು ಸಿದ್ಧ",
            "ಸೆಟ್ಟಿಂಗ್‌ಗಳು", "ಗಿರಿ ಸ್ಟೋರ್", "ಅಪ್‌ಡೇಟ್", "ಫೈಲ್‌ಗಳು"
        },
        {
            "ks-IN", "ks_IN.UTF-8", "Kashmiri", "कॉशुर / کٲشُر", "Perso-Arabic",
            "India (IN)", "in", "urd-winkeys", "IBus (m17n)", "Noto Naskh Arabic, Noto Nastaliq Urdu, DejaVu Sans", true, "community-unreviewed",
            "آداب", "گِری او اؠس مَنٛز خوش آمدید", "کمپیوٹنگ ہُنٛد اکھ نۆو تجربہٕ۔",
            "برونہہ", "پتہٕ", "مُکمل", "چھوڑو",
            "پَنُن زَبان ژارِو", "علاقہٕ تہٕ لوکیل", "کی بورڈ", "نیٹ ورک",
            "وَقٕت زون", "پروفائل", "شکل", "رسائی",
            "رازداری", "شُروع کرنہٕ خٲطرٕ تیار",
            "سیٹنگز", "گِری سٹور", "اپ ڈیٹ", "فائلیں"
        },
        {
            "kok-IN", "kok_IN.UTF-8", "Konkani", "कोंकणी", "Devanagari",
            "India (IN)", "in", "deva", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमस्कार", "गिरी ओएस-आंत तुमकां येवकार", "कंप्यूटिंग अणभवपाची नवी रीत.",
            "फुडें", "फाटीं", "संपोवचें", "सोडचें",
            "तुमची भास निवडात", "प्रदेश आनी लोकेल", "कीबोर्ड", "नेटवर्क",
            "वेळ झोन", "खाते माहिती", "दिसाप", "सुलभताय",
            "गोपनीयता", "सुरू करपाक तयार",
            "सेटिंग्स", "गिरी स्टोर", "अपडेट", "फायली"
        },
        {
            "mai-IN", "mai_IN.UTF-8", "Maithili", "मैथिली", "Devanagari",
            "India (IN)", "in", "deva", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "प्रणाम", "गिरि ओएस मे अहाँक स्वागत अछि", "कंप्यूटिंगक एक नव अनुभव।",
            "आगाँ", "पाछाँ", "समाप्त", "छोड़ू",
            "अपन भाषा चुनू", "क्षेत्र आ लोकैल", "कीबोर्ड लेआउट", "नेटवर्क",
            "समय क्षेत्र", "प्रोफ़ाइल विवरण", "देखाबट", "सुगम्यता",
            "गोपनीयता", "शुरू करबाक लेल तैयार",
            "सेटिंग्स", "गिरि स्टोर", "अपडेट", "फ़ाइल"
        },
        {
            "ml-IN", "ml_IN.UTF-8", "Malayalam", "മലയാളം", "Malayalam",
            "India (IN)", "in", "mal", "IBus (m17n)", "Noto Sans Malayalam, Lohit Malayalam", false, "community-unreviewed",
            "നമസ്കാരം", "ഗിരി ഒഎസിലേക്ക് സ്വാഗതം", "കമ്പ്യൂട്ടിംഗിന്റെ പുതിയൊരു അനുഭവം.",
            "അടുത്തത്", "പിന്നോട്ട്", "പൂർത്തിയാക്കുക", "ഒഴിവാക്കുക",
            "നിങ്ങളുടെ ഭാഷ തിരഞ്ഞെടുക്കുക", "പ്രദേശവും ലോക്കേലും", "കീബോർഡ് വിന്യാസം", "നെറ്റ്‌വർക്ക്",
            "സമയ മേഖല", "അക്കൗണ്ട് വിവരങ്ങൾ", "രൂപം", "പ്രവേശനക്ഷമത",
            "സ്വകാര്യത", "ആരംഭിക്കാൻ തയ്യാർ",
            "ക്രമീകരണങ്ങൾ", "ഗിരി സ്റ്റോർ", "അപ്‌ഡേറ്റ്", "ഫയലുകൾ"
        },
        {
            "mni-IN", "mni_IN.UTF-8", "Manipuri (Meitei)", "ꯃꯩꯇꯩꯂꯣꯟ", "Meetei Mayek",
            "India (IN)", "in", "mni", "IBus (m17n)", "Noto Sans Meetei Mayek, Noto Sans Bengali", false, "community-unreviewed",
            "ꯈꯨꯔꯨꯝꯖꯔꯤ", "ꯒꯤꯔꯤ ꯑꯣꯑꯦꯁꯇꯥ ꯇꯔꯥꯝꯅꯥ ꯑꯣꯛꯆꯔꯤ", "ꯀꯝꯄ꯭ꯌꯨꯇꯤꯡ ꯑꯅꯨꯚꯕ ꯇꯧꯕꯒꯤ ꯑꯅꯧꯕꯥ ꯂꯝꯕꯤ꯫",
            "ꯃꯊꯪ", "ꯃꯃꯥꯡ", "ꯂꯣꯏꯔꯦ", "ꯊꯥꯗꯣꯛꯎ",
            "ꯂꯣꯜ ꯈꯟꯕꯤꯌꯨ", "ꯂꯝꯗꯝ", "ꯀꯤꯕꯣꯔ꯭ꯗ", "ꯅꯦꯠꯋꯥꯔ꯭ꯛ",
            "ꯃꯇꯝ", "ꯑꯦꯀꯥꯎꯟ꯭ꯇ", "ꯎꯕꯥ ꯃꯑꯣꯡ", "ꯂꯥꯏꯕꯥ",
            "ꯂꯣꯟꯅꯥꯏ", "ꯍꯧꯗꯣꯛꯅꯕꯥ ꯁꯦꯝ-ꯁꯥꯔꯦ",
            "ꯁꯦꯇꯤꯡ꯭ꯁ", "ꯒꯤꯔꯤ ꯁ꯭ꯇꯣꯔ", "ꯑꯞꯗꯦꯠ", "ꯐꯥꯏꯜ"
        },
        {
            "mr-IN", "mr_IN.UTF-8", "Marathi", "मराठी", "Devanagari",
            "India (IN)", "in", "mar-kagapa", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमस्कार", "गिरी ओएसमध्ये आपले स्वागत आहे", "संगणन अनुभवण्याची एक नवी पद्धत.",
            "पुढे", "मागे", "पूर्ण", "वगळा",
            "तुमची भाषा निवडा", "प्रदेश आणि लोकेल", "कीबोर्ड मांडणी", "नेटवर्क",
            "वेळ क्षेत्र", "खाते तपशील", "दिसावा", "सुगम्यता",
            "गोपनीयता", "सुरू करण्यास तयार",
            "सेटिंग्ज", "गिरी स्टोअर", "अद्यतने", "फाइल्स"
        },
        {
            "ne-NP", "ne_NP.UTF-8", "Nepali", "नेपाली", "Devanagari",
            "Nepal (NP)", "np", "", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमस्ते", "गिरि ओएसमा स्वागत छ", "कम्प्युटिङको नयाँ अनुभव।",
            "अर्को", "पछाडि", "समाप्त", "छोड्नुहोस्",
            "आफ्नो भाषा छान्नुहोस्", "क्षेत्र र लोकेल", "किबोर्ड लेआउट", "नेटवर्क",
            "समय क्षेत्र", "खाता विवरण", "स्वरूप", "पहुँचयोग्यता",
            "गोपनीयता", "सुरू गर्न तयार",
            "सेटिङहरू", "गिरि स्टोर", "अपडेट", "फाइलहरू"
        },
        {
            "or-IN", "or_IN.UTF-8", "Odia", "ଓଡ଼ିଆ", "Odia",
            "India (IN)", "in", "ori", "IBus (m17n)", "Noto Sans Oriya, Lohit Odia", false, "community-unreviewed",
            "ନମସ୍କାର", "ଗିରି ଓଏସ୍‌କୁ ସ୍ୱାଗତ", "କମ୍ପ୍ୟୁଟିଂର ଏକ ନୂଆ ଅନୁଭବ।",
            "ପରବର୍ତ୍ତୀ", "ପଛକୁ", "ସମାପ୍ତ", "ଛାଡ଼ନ୍ତୁ",
            "ଆପଣଙ୍କ ଭାଷା ବାଛନ୍ତୁ", "ଅଞ୍ଚଳ ଓ ଲୋକାଲ୍", "କିବୋର୍ଡ ଲେଆଉଟ୍", "ନେଟୱାର୍କ",
            "ସମୟ କ୍ଷେତ୍ର", "ଖାତା ବିବରଣୀ", "ରୂପ", "ସୁଗମତା",
            "ଗୋପନୀୟତା", "ଆରମ୍ଭ ପାଇଁ ପ୍ରସ୍ତୁତ",
            "ସେଟିଂସ୍", "ଗିରି ଷ୍ଟୋର୍", "ଅପଡେଟ୍", "ଫାଇଲ୍"
        },
        {
            "pa-IN", "pa_IN.UTF-8", "Punjabi", "ਪੰਜਾਬੀ", "Gurmukhi",
            "India (IN)", "in", "guru", "IBus (m17n)", "Noto Sans Gurmukhi, Lohit Punjabi", false, "community-unreviewed",
            "ਸਤ ਸ੍ਰੀ ਅਕਾਲ", "ਗਿਰੀ ਓਐਸ ਵਿੱਚ ਜੀ ਆਇਆਂ ਨੂੰ", "ਕੰਪਿਊਟਿੰਗ ਦਾ ਇੱਕ ਨਵਾਂ ਤਰੀਕਾ।",
            "ਅੱਗੇ", "ਪਿੱਛੇ", "ਸਮਾਪਤ", "ਛੱਡੋ",
            "ਆਪਣੀ ਭਾਸ਼ਾ ਚੁਣੋ", "ਖੇਤਰ ਅਤੇ ਲੋਕੇਲ", "ਕੀਬੋਰਡ ਖਾਕਾ", "ਨੈੱਟਵਰਕ",
            "ਸਮਾਂ ਖੇਤਰ", "ਖਾਤਾ ਵੇਰਵੇ", "ਦਿੱਖ", "ਪਹੁੰਚਯੋਗਤਾ",
            "ਗੁਪਤਤਾ", "ਸ਼ੁਰੂ ਕਰਨ ਲਈ ਤਿਆਰ",
            "ਸੈਟਿੰਗਾਂ", "ਗਿਰੀ ਸਟੋਰ", "ਅੱਪਡੇਟ", "ਫਾਈਲਾਂ"
        },
        {
            "sa-IN", "sa_IN.UTF-8", "Sanskrit", "संस्कृतम्", "Devanagari",
            "India (IN)", "in", "san-kagapa", "IBus (m17n)", "Noto Sans Devanagari, Lohit Devanagari", false, "community-unreviewed",
            "नमः", "गिरि ओएस मध्ये स्वागतम्", "सङ्गणकस्य नूतनः अनुभवः।",
            "अग्रिमम्", "पृष्ठतः", "समाप्तम्", "त्यजतु",
            "भाषां चिनोतु", "प्रदेशः", "कुञ्चिकापटलम्", "जालम्",
            "कालक्षेत्रम्", "लेखा विवरणम्", "स्वरूपम्", "सुलभता",
            "गोपनीयता", "आरम्भाय सज्जम्",
            "विन्यासः", "गिरि भाण्डारम्", "नवीकरणम्", "सञ्चिकाः"
        },
        {
            "sat-IN", "sat_IN.UTF-8", "Santali", "ᱥᱟᱱᱛᱟᱲᱤ", "Ol Chiki",
            "India (IN)", "in", "olck", "IBus (m17n)", "Noto Sans Ol Chiki, DejaVu Sans", false, "community-unreviewed",
            "ᱡᱚᱦᱟᱨ", "ᱜᱤᱨᱤ ᱚᱮᱥ ᱨᱮ ᱥᱟᱹᱜᱩᱱ ᱫᱟᱨᱟᱢ", "ᱠᱚᱢᱯᱤᱭᱩᱴᱤᱝ ᱨᱮᱱᱟᱜ ᱱᱟᱣᱟ ᱦᱚᱨᱟ ᱾",
            "ᱞᱟᱦᱟ", "ᱛᱟᱭᱚᱢ", "ᱪᱟᱵᱟ", "ᱵᱟᱹᱜᱤ",
            "ᱯᱟᱹᱨᱥᱤ ᱵᱟᱪᱷᱟᱣ", "ᱴᱚᱴᱷᱟ", "ᱠᱤᱵᱚᱨᱰ", "ᱱᱮᱴᱣᱟᱨᱠ",
            "ᱚᱠᱛᱚ ᱴᱚᱴᱷᱟ", "ᱮᱠᱟᱩᱱᱴ", "ᱧᱮᱞ", "ᱥᱩᱵᱤᱫᱷᱟ",
            "ᱩᱠᱩ", "ᱮᱛᱚᱦᱚᱵ ᱞᱟᱹᱜᱤᱫ ᱥᱟᱯᱲᱟᱣ",
            "ᱥᱮᱴᱤᱝᱥ", "ᱜᱤᱨᱤ ᱥᱴᱚᱨ", "ᱟᱯᱰᱮᱴ", "ᱯᱷᱟᱭᱤᱞ"
        },
        {
            "sd-IN", "sd_IN.UTF-8", "Sindhi", "سنڌي", "Perso-Arabic",
            "India (IN)", "in", "urd-winkeys", "IBus (m17n)", "Noto Naskh Arabic, DejaVu Sans", true, "community-unreviewed",
            "سلام", "گري او ايس ۾ ڀليڪار", "ڪمپيوٽنگ جو هڪ نئون تجربو.",
            "اڳتي", "پوئتي", "مڪمل", "ڇڏي ڏيو",
            "پنهنجي ٻولي چونڊيو", "علائقو ۽ لوڪيل", "ڪيبورڊ", "نيٽ ورڪ",
            "وقت جو زون", "اڪائونٽ", "ڏيک", "رسائي",
            "رازداري", "شروع ڪرڻ لاءِ تيار",
            "سيٽنگون", "گري اسٽور", "اپڊيٽس", "فائلون"
        },
        {
            "ta-IN", "ta_IN.UTF-8", "Tamil", "தமிழ்", "Tamil",
            "India (IN)", "in", "tam", "IBus (m17n)", "Noto Sans Tamil, Lohit Tamil", false, "community-unreviewed",
            "வணக்கம்", "கிரி ஓஎஸ்-க்கு வரவேற்கிறோம்", "கணினியை அனுபவிக்கும் புதிய வழி.",
            "அடுத்து", "பின்னால்", "முடிக்க", "தவிர்",
            "உங்கள் மொழியைத் தேர்ந்தெடுக்கவும்", "பகுதி மற்றும் லோகேல்", "விசைப்பலகை அமைப்பு", "பிணையம்",
            "நேர மண்டலம்", "கணக்கு விவரங்கள்", "தோற்றம்", "அணுகல்தன்மை",
            "தனியுரிமை", "தொடங்கத் தயார்",
            "அமைப்புகள்", "கிரி ஸ்டோர்", "புதுப்பிப்புகள்", "கோப்புகள்"
        },
        {
            "te-IN", "te_IN.UTF-8", "Telugu", "తెలుగు", "Telugu",
            "India (IN)", "in", "tel", "IBus (m17n)", "Noto Sans Telugu, Lohit Telugu", false, "community-unreviewed",
            "నమస్కారం", "గిరి ఓఎస్‌కు స్వాగతం", "కంప్యూటింగ్‌ను అనుభవించే కొత్త మార్గం.",
            "తరువాత", "వెనుకకు", "పూర్తి", "దాటవేయి",
            "మీ భాషను ఎంచుకోండి", "ప్రాంతం మరియు లోకేల్", "కీబోర్డ్ లేఅవుట్", "నెట్‌వర్క్",
            "సమయ మండలం", "ఖాతా వివరాలు", "రూపం", "ప్రాప్యత",
            "గోప్యత", "ప్రారంభించడానికి సిద్ధం",
            "సెట్టింగ్‌లు", "గిరి స్టోర్", "అప్‌డేట్లు", "ఫైల్‌లు"
        },
        {
            "ur-IN", "ur_IN.UTF-8", "Urdu", "اردو", "Perso-Arabic",
            "India (IN)", "in", "urd-winkeys", "IBus (m17n)", "Noto Nastaliq Urdu, Noto Naskh Arabic, DejaVu Sans", true, "community-unreviewed",
            "سلام", "گری او ایس میں خوش آمدید", "کمپیوٹنگ کا ایک نیا تجربہ۔",
            "آگے", "پیچھے", "مکمل", "چھوڑیں",
            "اپنی زبان منتخب کریں", "علاقہ اور لوکیل", "کی بورڈ ترتیب", "نیٹ ورک اور آف لائن سیٹ اپ",
            "ٹائم زون", "پروفائل کی تفصیلات", "ظاہری شکل", "رسائی",
            "رازداری اور زیرو ٹیلی میٹری", "گری ہورائزن شروع کرنے کے لیے تیار",
            "گری سیٹنگز", "گری اسٹور", "اپ ڈیٹ منیجر", "گری فائلیں"
        }
    };
    return kCatalog;
}

const LocaleEntry& GiriLocale::findByBcp47(const std::string& bcp47) {
    const auto& list = allLocales();
    const std::string needle = toLowerAscii(bcp47);
    for (const auto& e : list) {
        if (toLowerAscii(e.bcp47) == needle || toLowerAscii(e.posixLocale) == needle) {
            return e;
        }
    }
    return list.front();
}

const LocaleEntry& GiriLocale::findByDisplayLabel(const std::string& label) {
    const auto& list = allLocales();
    for (const auto& e : list) {
        if (displayLabel(e) == label || label.find(e.bcp47) != std::string::npos ||
            label.find(e.englishName) != std::string::npos) {
            return e;
        }
    }
    return list.front();
}

std::string GiriLocale::displayLabel(const LocaleEntry& entry) {
    if (std::string(entry.bcp47) == "en-US") {
        return std::string(entry.nativeName);
    }
    return std::string(entry.englishName) + " (" + entry.nativeName + ")";
}

bool GiriLocale::isRtl(const std::string& bcp47) {
    return findByBcp47(bcp47).rtl;
}

std::size_t GiriLocale::totalCoreKeys() {
    return kCoreKeyCount;
}

double GiriLocale::coreCoveragePercent(const LocaleEntry& entry) {
    static constexpr const char* kKeys[kCoreKeyCount] = {
        "greeting", "welcome_title", "welcome_tagline", "next", "back", "finish", "skip",
        "language_title", "region_title", "keyboard_title", "network_title", "timezone_title",
        "account_title", "appearance_title", "accessibility_title", "privacy_title",
        "summary_title", "settings", "store", "updater", "files"
    };
    std::size_t present = 0;
    for (const char* k : kKeys) {
        const char* val = keyPointer(entry, k);
        if (val && *val != '\0') {
            ++present;
        }
    }
    return (static_cast<double>(present) * 100.0) / static_cast<double>(kCoreKeyCount);
}

std::string GiriLocale::translate(const std::string& bcp47, const std::string& key) {
    const LocaleEntry& e = findByBcp47(bcp47);
    const char* val = keyPointer(e, key);
    if (val && *val != '\0') {
        return std::string(val);
    }
    const char* fallback = keyPointer(allLocales().front(), key);
    return fallback ? std::string(fallback) : key;
}

std::string GiriLocale::defaultConfigPath(const std::string& configDir) {
    if (!configDir.empty()) {
        return configDir + "/locale.json";
    }
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg != '\0') {
        return std::string(xdg) + "/giri/locale.json";
    }
    const char* home = std::getenv("HOME");
    if (home && *home != '\0') {
        return std::string(home) + "/.config/giri/locale.json";
    }
    return {};
}

bool GiriLocale::saveActiveLocale(const std::string& path, const std::string& bcp47) {
    if (!isValidBcp47(bcp47)) {
        return false;
    }
    const LocaleEntry& e = findByBcp47(bcp47);
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": 1,\n"
        << "  \"bcp47\": \"" << e.bcp47 << "\",\n"
        << "  \"posix_locale\": \"" << e.posixLocale << "\",\n"
        << "  \"rtl\": " << (e.rtl ? "true" : "false") << ",\n"
        << "  \"review_status\": \"" << e.reviewStatus << "\"\n"
        << "}\n";
    return writeTextAtomic0600(path, oss.str());
}

std::string GiriLocale::loadActiveLocale(const std::string& path) {
    if (path.empty()) {
        return "en-US";
    }
    struct stat st {};
    if (lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        return "en-US";
    }
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return "en-US";
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();
    std::string code;
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        const std::size_t kp = line.find("\"bcp47\"");
        if (kp == std::string::npos) continue;
        // Require key to be preceded only by whitespace or '{'
        bool keyStartOk = true;
        for (std::size_t i = 0; i < kp; ++i) {
            if (line[i] != ' ' && line[i] != '\t' && line[i] != '{' && line[i] != ',') {
                keyStartOk = false;
                break;
            }
        }
        if (!keyStartOk) continue;
        std::size_t pos = line.find(':', kp + 7);
        if (pos == std::string::npos) continue;
        pos = line.find('"', pos + 1);
        if (pos == std::string::npos) continue;
        const std::size_t end = line.find('"', pos + 1);
        if (end == std::string::npos) continue;
        code = line.substr(pos + 1, end - pos - 1);
        break;
    }
    return (!code.empty() && isValidBcp47(code)) ? std::string(findByBcp47(code).bcp47) : "en-US";
}

}  // namespace girishell
