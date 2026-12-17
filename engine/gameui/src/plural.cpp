// SPDX-License-Identifier: Apache-2.0
// CLDR cardinal plural rules (ADR-0272): a data table of rule strings and a small evaluator for
// the CLDR rule syntax (https://unicode.org/reports/tr35/tr35-numbers.html#Language_Plural_Rules).
#include "victus/gameui/localization.hpp"

#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace victus::gameui {

namespace {

constexpr std::array<std::string_view, kPluralCategoryCount> kCategoryNames{"zero", "one", "two", "few", "many", "other"};

// "many" for large round numbers in Romance languages (CLDR 44); e (compact exponent) is 0 here.
constexpr std::string_view kRomanceMany = "e = 0 and i != 0 and i % 1000000 = 0 and v = 0 or e != 0..5";

// Number operands of the CLDR rule syntax for one count.
struct Operands {
    double n{0}; // absolute value
    double i{0}; // integer digits
    double v{0}; // number of visible fraction digits
    double w{0}; // the same without trailing zeros
    double f{0}; // visible fraction digits as an integer
    double t{0}; // the same without trailing zeros
    double e{0}; // compact decimal exponent (always 0: counts are not written in compact form)
};

Operands operands(double value) {
    Operands o;
    const std::string text = format_count(std::fabs(value));
    o.n = std::fabs(value);
    const std::size_t dot = text.find('.');
    o.i = std::floor(o.n);
    if (dot != std::string::npos && text.find_first_of("eE") == std::string::npos) {
        std::string frac = text.substr(dot + 1);
        o.v = static_cast<double>(frac.size());
        o.f = frac.empty() ? 0 : std::strtod(frac.c_str(), nullptr);
        while (!frac.empty() && frac.back() == '0') frac.pop_back();
        o.w = static_cast<double>(frac.size());
        o.t = frac.empty() ? 0 : std::strtod(frac.c_str(), nullptr);
    }
    return o;
}

// Recursive-descent evaluator over one rule string. Any syntax error makes the rule false.
class RuleParser {
public:
    RuleParser(std::string_view rule, const Operands& o) : s_(rule), o_(o) {}

    bool evaluate() {
        const bool r = or_condition();
        skip();
        if (pos_ != s_.size()) ok_ = false;
        return ok_ && r;
    }

private:
    std::string_view s_;
    std::size_t pos_{0};
    const Operands& o_;
    bool ok_{true};

    void skip() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t')) ++pos_;
    }
    bool word(std::string_view w) {
        skip();
        if (s_.substr(pos_, w.size()) != w) return false;
        const std::size_t end = pos_ + w.size();
        if (end < s_.size() && std::isalpha(static_cast<unsigned char>(s_[end]))) return false;
        pos_ = end;
        return true;
    }
    bool symbol(std::string_view sym) {
        skip();
        if (s_.substr(pos_, sym.size()) != sym) return false;
        pos_ += sym.size();
        return true;
    }
    // Rule values are whole numbers ("0..5", "1000000").
    double number() {
        skip();
        long long v = 0;
        const auto [ptr, ec] = std::from_chars(s_.data() + pos_, s_.data() + s_.size(), v);
        if (ec != std::errc{}) {
            ok_ = false;
            return 0;
        }
        pos_ = static_cast<std::size_t>(ptr - s_.data());
        return static_cast<double>(v);
    }
    bool or_condition() {
        bool r = and_condition();
        while (ok_ && word("or")) r = and_condition() || r;
        return r;
    }
    bool and_condition() {
        bool r = relation();
        while (ok_ && word("and")) r = relation() && r;
        return r;
    }
    double operand() {
        skip();
        if (pos_ >= s_.size()) {
            ok_ = false;
            return 0;
        }
        const char c = s_[pos_++];
        switch (c) {
            case 'n': return o_.n;
            case 'i': return o_.i;
            case 'v': return o_.v;
            case 'w': return o_.w;
            case 'f': return o_.f;
            case 't': return o_.t;
            case 'c':
            case 'e': return o_.e;
            default: ok_ = false; return 0;
        }
    }
    bool relation() {
        double x = operand();
        if (symbol("%")) {
            const double m = number();
            if (m <= 0) {
                ok_ = false;
                return false;
            }
            x = std::fmod(x, m);
        }
        bool negate = false;
        if (symbol("!=")) negate = true;
        else if (!symbol("=")) {
            ok_ = false;
            return false;
        }
        bool in = false;
        do {
            const double a = number();
            if (symbol("..")) {
                const double b = number();
                // Ranges hold whole numbers only: 1.5 is not in 1..2.
                if (x == std::floor(x) && x >= a && x <= b) in = true;
            } else if (x == a) {
                in = true;
            }
        } while (ok_ && symbol(","));
        return negate ? !in : in;
    }
};

std::string normalize(std::string_view locale) {
    std::string out(locale);
    for (char& c : out) {
        if (c == '_') c = '-';
        else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool lists(std::string_view codes, std::string_view code) {
    std::size_t start = 0;
    while (start < codes.size()) {
        std::size_t end = codes.find(' ', start);
        if (end == std::string_view::npos) end = codes.size();
        if (codes.substr(start, end - start) == code) return true;
        start = end + 1;
    }
    return false;
}

const PluralRuleSet* rules_for(std::string_view locale) {
    const std::string code = normalize(locale);
    const auto find = [](std::string_view c) -> const PluralRuleSet* {
        for (const auto& r : plural_rules())
            if (lists(r.locales, c)) return &r;
        return nullptr;
    };
    if (const PluralRuleSet* r = find(code)) return r;
    const std::size_t dash = code.find('-');
    if (dash != std::string::npos)
        if (const PluralRuleSet* r = find(std::string_view(code).substr(0, dash))) return r;
    return nullptr;
}

} // namespace

std::string_view to_string(PluralCategory c) noexcept { return kCategoryNames[static_cast<std::size_t>(c)]; }

std::optional<PluralCategory> parse_plural_category(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kCategoryNames.size(); ++i)
        if (kCategoryNames[i] == name) return static_cast<PluralCategory>(i);
    return std::nullopt;
}

const std::vector<PluralRuleSet>& plural_rules() {
    // Cardinal rules from CLDR 44 (common/supplemental/plurals.xml); order: zero, one, two, few, many.
    static const std::vector<PluralRuleSet> table{
        {"en de nl sv fi ur et", {"", "i = 1 and v = 0", "", "", ""}},
        {"it ca", {"", "i = 1 and v = 0", "", "", kRomanceMany}},
        {"fr", {"", "i = 0,1", "", "", kRomanceMany}},
        {"es", {"", "n = 1", "", "", kRomanceMany}},
        {"pt", {"", "i = 0..1", "", "", kRomanceMany}},
        {"pt-pt", {"", "i = 1 and v = 0", "", "", kRomanceMany}},
        {"ru uk", {"", "v = 0 and i % 10 = 1 and i % 100 != 11", "", "v = 0 and i % 10 = 2..4 and i % 100 != 12..14",
                      "v = 0 and i % 10 = 0 or v = 0 and i % 10 = 5..9 or v = 0 and i % 100 = 11..14"}},
        {"pl", {"", "i = 1 and v = 0", "", "v = 0 and i % 10 = 2..4 and i % 100 != 12..14",
                "v = 0 and i != 1 and i % 10 = 0..1 or v = 0 and i % 10 = 5..9 or v = 0 and i % 100 = 12..14"}},
        {"cs sk", {"", "i = 1 and v = 0", "", "i = 2..4 and v = 0", "v != 0"}},
        {"ar", {"n = 0", "n = 1", "n = 2", "n % 100 = 3..10", "n % 100 = 11..99"}},
        {"bn hi fa gu kn zu am", {"", "i = 0 or n = 1", "", "", ""}},
        {"tr el hu nb no bg ka kk az sq ta te ml", {"", "n = 1", "", "", ""}},
        {"da", {"", "n = 1 or t != 0 and i = 0,1", "", "", ""}},
        {"he", {"", "i = 1 and v = 0 or i = 0 and v != 0", "i = 2 and v = 0", "", ""}},
        {"ro", {"", "i = 1 and v = 0", "", "v != 0 or n = 0 or n != 1 and n % 100 = 1..19", ""}},
        {"ja zh ko id ms th vi lo my km yue", {"", "", "", "", ""}},
    };
    return table;
}

bool plural_rule_matches(std::string_view rule, double n) {
    if (rule.empty()) return false;
    const Operands o = operands(n);
    return RuleParser(rule, o).evaluate();
}

PluralCategory plural_category(std::string_view locale, double n) {
    const PluralRuleSet* r = rules_for(locale);
    if (!r || !std::isfinite(n)) return PluralCategory::Other;
    const Operands o = operands(n);
    for (std::size_t c = 0; c + 1 < kPluralCategoryCount; ++c)
        if (!r->rules[c].empty() && RuleParser(r->rules[c], o).evaluate()) return static_cast<PluralCategory>(c);
    return PluralCategory::Other;
}

std::vector<PluralCategory> plural_categories(std::string_view locale) {
    std::vector<PluralCategory> out;
    if (const PluralRuleSet* r = rules_for(locale))
        for (std::size_t c = 0; c + 1 < kPluralCategoryCount; ++c)
            if (!r->rules[c].empty()) out.push_back(static_cast<PluralCategory>(c));
    out.push_back(PluralCategory::Other);
    return out;
}

bool has_plural_rules(std::string_view locale) { return rules_for(locale) != nullptr; }

std::string format_count(double n) {
    if (!std::isfinite(n)) return n != n ? "nan" : (n < 0 ? "-inf" : "inf");
    if (n == std::floor(n) && std::fabs(n) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(n));
        return buf;
    }
    char buf[64];
    const auto [ptr, ec] = std::to_chars(buf, buf + sizeof buf, n);
    return ec == std::errc{} ? std::string(buf, ptr) : std::string("0");
}

} // namespace victus::gameui
