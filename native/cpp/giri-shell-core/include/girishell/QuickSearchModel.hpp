#pragma once

#include <string>
#include <vector>

namespace girishell {

enum class SearchResultKind {
    Calculator = 0,
    Application = 1,
    Action = 2
};

struct SearchResult {
    SearchResultKind kind = SearchResultKind::Application;
    std::string title;
    std::string subtitle;
    std::string id;
    std::vector<std::string> execArgv;
};

class SafeCalculator {
public:
    // Pure recursive-descent arithmetic evaluator (zero eval/shell).
    // Supports + - * / % ^, unary +/-, (), constants pi/e, and
    // sqrt/sin/cos/tan/log/ln/abs.
    static bool evaluate(const std::string& expr, double& outValue);
    static std::string formatResult(const std::string& expr);
};

class QuickSearchModel {
public:
    static std::vector<SearchResult> builtinActions();
    static std::vector<SearchResult> query(const std::string& text,
                                           const std::vector<SearchResult>& apps,
                                           std::size_t maxResults = 16);
};

} // namespace girishell
