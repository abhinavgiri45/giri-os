#include "girishell/QuickSearchModel.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace girishell {
namespace {

constexpr int kMaxCalcDepth = 32;
constexpr double kMaxExponent = 1000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kEuler = 2.71828182845904523536;

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

class ExprParser {
public:
    explicit ExprParser(const std::string& input) : m_s(input) {}

    bool parse(double& outVal) {
        m_pos = 0;
        m_depth = 0;
        m_error = false;
        double v = parseAddSub();
        skipWs();
        if (m_error || m_pos != m_s.size() || !std::isfinite(v)) {
            return false;
        }
        outVal = v;
        return true;
    }

private:
    const std::string& m_s;
    std::size_t m_pos = 0;
    int m_depth = 0;
    bool m_error = false;

    void skipWs() {
        while (m_pos < m_s.size() && std::isspace(static_cast<unsigned char>(m_s[m_pos]))) {
            ++m_pos;
        }
    }

    bool consume(char ch) {
        skipWs();
        if (m_pos < m_s.size() && m_s[m_pos] == ch) {
            ++m_pos;
            return true;
        }
        return false;
    }

    double parseAddSub() {
        double lhs = parseMulDiv();
        while (!m_error) {
            if (consume('+')) {
                lhs += parseMulDiv();
            } else if (consume('-')) {
                lhs -= parseMulDiv();
            } else {
                break;
            }
        }
        return lhs;
    }

    double parseMulDiv() {
        double lhs = parseUnary();
        while (!m_error) {
            if (consume('*')) {
                lhs *= parseUnary();
            } else if (consume('/')) {
                double rhs = parseUnary();
                if (rhs == 0.0) {
                    m_error = true;
                    return 0.0;
                }
                lhs /= rhs;
            } else if (consume('%')) {
                double rhs = parseUnary();
                if (rhs == 0.0) {
                    m_error = true;
                    return 0.0;
                }
                lhs = std::fmod(lhs, rhs);
            } else {
                break;
            }
        }
        return lhs;
    }

    double parseUnary() {
        if (++m_depth > kMaxCalcDepth) {
            m_error = true;
            return 0.0;
        }
        double res = 0.0;
        if (consume('+')) {
            res = parseUnary();
        } else if (consume('-')) {
            res = -parseUnary();
        } else {
            res = parsePower();
        }
        --m_depth;
        return res;
    }

    double parsePower() {
        double base = parsePrimary();
        if (!m_error && consume('^')) {
            double expVal = parseUnary();
            if (std::fabs(expVal) > kMaxExponent) {
                m_error = true;
                return 0.0;
            }
            base = std::pow(base, expVal);
            if (!std::isfinite(base)) {
                m_error = true;
                return 0.0;
            }
        }
        return base;
    }

    double parsePrimary() {
        skipWs();
        if (m_pos >= m_s.size()) {
            m_error = true;
            return 0.0;
        }
        if (consume('(')) {
            if (++m_depth > kMaxCalcDepth) {
                m_error = true;
                return 0.0;
            }
            double inner = parseAddSub();
            --m_depth;
            if (!consume(')')) {
                m_error = true;
                return 0.0;
            }
            return inner;
        }
        const char ch = m_s[m_pos];
        if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.') {
            std::size_t start = m_pos;
            bool seenDot = false;
            while (m_pos < m_s.size() && (std::isdigit(static_cast<unsigned char>(m_s[m_pos])) || m_s[m_pos] == '.')) {
                if (m_s[m_pos] == '.') {
                    if (seenDot) {
                        m_error = true;
                        return 0.0;
                    }
                    seenDot = true;
                }
                ++m_pos;
            }
            std::string numStr = m_s.substr(start, m_pos - start);
            char* endPtr = nullptr;
            double v = std::strtod(numStr.c_str(), &endPtr);
            if (!endPtr || *endPtr != '\0' || !std::isfinite(v)) {
                m_error = true;
                return 0.0;
            }
            return v;
        }
        if (std::isalpha(static_cast<unsigned char>(ch))) {
            std::size_t start = m_pos;
            while (m_pos < m_s.size() && std::isalpha(static_cast<unsigned char>(m_s[m_pos]))) {
                ++m_pos;
            }
            std::string ident = m_s.substr(start, m_pos - start);
            if (ident == "pi") return kPi;
            if (ident == "e") return kEuler;
            if (!consume('(')) {
                m_error = true;
                return 0.0;
            }
            double arg = parseAddSub();
            if (!consume(')')) {
                m_error = true;
                return 0.0;
            }
            if (ident == "sqrt") {
                if (arg < 0.0) { m_error = true; return 0.0; }
                return std::sqrt(arg);
            }
            if (ident == "sin") return std::sin(arg);
            if (ident == "cos") return std::cos(arg);
            if (ident == "tan") return std::tan(arg);
            if (ident == "log") {
                if (arg <= 0.0) { m_error = true; return 0.0; }
                return std::log10(arg);
            }
            if (ident == "ln") {
                if (arg <= 0.0) { m_error = true; return 0.0; }
                return std::log(arg);
            }
            if (ident == "abs") return std::fabs(arg);
            m_error = true;
            return 0.0;
        }
        m_error = true;
        return 0.0;
    }
};

} // namespace

bool SafeCalculator::evaluate(const std::string& expr, double& outValue) {
    if (expr.empty() || expr.size() > 128) {
        return false;
    }
    std::string lower = toLowerCopy(expr);
    ExprParser parser(lower);
    return parser.parse(outValue);
}

std::string SafeCalculator::formatResult(const std::string& expr) {
    double val = 0.0;
    if (!evaluate(expr, val)) {
        return {};
    }
    double rounded = std::round(val);
    if (std::fabs(val - rounded) < 1e-12 && std::fabs(val) < 1e15) {
        std::ostringstream oss;
        oss << "= " << static_cast<long long>(rounded);
        return oss.str();
    }
    std::ostringstream oss;
    oss << "= " << std::setprecision(10) << val;
    return oss.str();
}

std::vector<SearchResult> QuickSearchModel::builtinActions() {
    return {
        {SearchResultKind::Action, "Lock Screen", "Securely lock the current session", "action-lock", {"/usr/bin/giri-lock"}},
        {SearchResultKind::Action, "Switch Account", "Open Giri Account Switcher", "action-switch", {"/usr/bin/giri-account-switcher-native"}},
        {SearchResultKind::Action, "Control Center", "Personalization, Display & Hardware Settings", "action-settings", {"/usr/bin/giri-control-native"}},
        {SearchResultKind::Action, "System Updates", "Open Giri Update Manager", "action-update", {"/usr/bin/giri-update-native"}},
        {SearchResultKind::Action, "Terminal", "Launch Kitty Terminal", "action-terminal", {"kitty"}},
        {SearchResultKind::Action, "Night Light", "Toggle Warm Night color temperature", "action-nightlight", {"/usr/bin/giri-nightlight-native", "--toggle"}},
        {SearchResultKind::Action, "Restart", "Restart Giri OS", "action-reboot", {"systemctl", "reboot"}},
        {SearchResultKind::Action, "Shut Down", "Power off Giri OS", "action-poweroff", {"systemctl", "poweroff"}}
    };
}

std::vector<SearchResult> QuickSearchModel::query(const std::string& text,
                                                  const std::vector<SearchResult>& apps,
                                                  std::size_t maxResults) {
    std::vector<SearchResult> results;
    std::string trimmed = text;
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) {
        trimmed.erase(trimmed.begin());
    }
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back()))) {
        trimmed.pop_back();
    }

    if (!trimmed.empty()) {
        std::string calc = SafeCalculator::formatResult(trimmed);
        if (!calc.empty()) {
            results.push_back({SearchResultKind::Calculator, calc, "Calculator: " + trimmed, "calc", {}});
        }
    }

    std::string q = toLowerCopy(trimmed);
    for (const auto& app : apps) {
        if (results.size() >= maxResults) {
            break;
        }
        if (q.empty() ||
            toLowerCopy(app.title).find(q) != std::string::npos ||
            toLowerCopy(app.subtitle).find(q) != std::string::npos) {
            results.push_back(app);
        }
    }

    for (const auto& act : builtinActions()) {
        if (results.size() >= maxResults) {
            break;
        }
        if (q.empty() ||
            toLowerCopy(act.title).find(q) != std::string::npos ||
            toLowerCopy(act.subtitle).find(q) != std::string::npos) {
            results.push_back(act);
        }
    }

    return results;
}

} // namespace girishell
