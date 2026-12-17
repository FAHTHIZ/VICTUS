// SPDX-License-Identifier: Apache-2.0
#include "victus/gameui/plural.hpp"

#include <array>
#include <cmath>

namespace victus::gameui {

namespace {

using C = PluralCategory;

// CLDR operands. `n` tests ("n = 1", "n % 10 = 2..9") only match integers, which is the same as
// testing i with v = 0, because a range in CLDR contains integers only.
struct Operands {
    std::uint64_t i{0}; // integer digits
    std::uint32_t v{0}; // number of visible fraction digits
    std::uint64_t f{0}; // visible fraction digits as an integer
    [[nodiscard]] bool integer() const noexcept { return v == 0; }
    [[nodiscard]] bool n_is(std::uint64_t x) const noexcept { return v == 0 && i == x; }
};

Operands operands(double x) noexcept {
    Operands o;
    const double n = std::fabs(x);
    if (n >= 1e12) { // beyond the precision of 6 fraction digits: treat as an integer
        o.i = n >= 1.8e19 ? UINT64_MAX : static_cast<std::uint64_t>(n);
        return o;
    }
    const auto scaled = static_cast<std::uint64_t>(std::llround(n * 1e6));
    o.i = scaled / 1000000u;
    std::uint64_t frac = scaled % 1000000u;
    if (frac == 0) return o;
    o.v = 6;
    while (frac % 10 == 0) {
        frac /= 10;
        --o.v;
    }
    o.f = frac;
    return o;
}

bool in(std::uint64_t x, std::uint64_t lo, std::uint64_t hi) noexcept { return x >= lo && x <= hi; }

// Language subtag, lower-cased (at most 8 letters, as in BCP 47), plus whether the locale is
// European Portuguese. Allocation-free so plural_category stays noexcept.
struct Language {
    std::array<char, 8> text{};
    std::size_t size{0};
    bool pt_pt{false};
    [[nodiscard]] std::string_view view() const noexcept { return {text.data(), size}; }
};

char lower(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

Language language_of(std::string_view locale) noexcept {
    Language out;
    std::size_t k = 0;
    for (; k < locale.size() && locale[k] != '-' && locale[k] != '_'; ++k)
        if (out.size < out.text.size()) out.text[out.size++] = lower(locale[k]);
    if (k < locale.size() && out.view() == "pt") {
        const std::string_view region = locale.substr(k + 1, 2);
        out.pt_pt = region.size() == 2 && lower(region[0]) == 'p' && lower(region[1]) == 't' &&
                    (locale.size() == k + 3 || locale[k + 3] == '-' || locale[k + 3] == '_');
    }
    return out;
}

enum class Rule : std::uint8_t {
    Other,     // ja zh ko th vi id ms lo km my yo ...
    OneI1V0,   // en de nl sv fi et ur ... : one i = 1 and v = 0
    OneN1,     // el hu tr bg nb ta te ml sw ka ... : one n = 1
    Romance,   // es it ca pt-PT : one, many (multiples of a million)
    French,    // fr pt : one i = 0,1; many
    Hindi,     // hi bn gu kn fa am zu pa si : one i = 0 or n = 1
    EastSlavic, // ru uk be
    Serbian,   // sr hr bs sh
    Polish,
    Czech,     // cs sk
    Arabic,
    Hebrew,
    Lithuanian,
    Latvian,
    Romanian,
    Slovenian,
    Irish,
    Welsh,
    Filipino,  // fil tl
    Icelandic,
    Macedonian,
    Danish,
};

struct LangRule {
    std::string_view lang;
    Rule rule;
};

constexpr std::array kRules{
    LangRule{"af", Rule::OneN1},     LangRule{"am", Rule::Hindi},      LangRule{"ar", Rule::Arabic},
    LangRule{"as", Rule::Hindi},     LangRule{"az", Rule::OneN1},      LangRule{"be", Rule::EastSlavic},
    LangRule{"bg", Rule::OneN1},     LangRule{"bn", Rule::Hindi},      LangRule{"bs", Rule::Serbian},
    LangRule{"ca", Rule::Romance},   LangRule{"cs", Rule::Czech},      LangRule{"cy", Rule::Welsh},
    LangRule{"da", Rule::Danish},    LangRule{"de", Rule::OneI1V0},    LangRule{"el", Rule::OneN1},
    LangRule{"en", Rule::OneI1V0},   LangRule{"eo", Rule::OneN1},      LangRule{"es", Rule::Romance},
    LangRule{"et", Rule::OneI1V0},   LangRule{"eu", Rule::OneN1},      LangRule{"fa", Rule::Hindi},
    LangRule{"fi", Rule::OneI1V0},   LangRule{"fil", Rule::Filipino},  LangRule{"fr", Rule::French},
    LangRule{"fy", Rule::OneI1V0},   LangRule{"ga", Rule::Irish},      LangRule{"gl", Rule::OneI1V0},
    LangRule{"gu", Rule::Hindi},     LangRule{"he", Rule::Hebrew},     LangRule{"hi", Rule::Hindi},
    LangRule{"hr", Rule::Serbian},   LangRule{"hu", Rule::OneN1},      LangRule{"hy", Rule::French},
    LangRule{"id", Rule::Other},     LangRule{"is", Rule::Icelandic},  LangRule{"it", Rule::Romance},
    LangRule{"iw", Rule::Hebrew},    LangRule{"ja", Rule::Other},      LangRule{"jv", Rule::Other},
    LangRule{"ka", Rule::OneN1},     LangRule{"kk", Rule::OneN1},      LangRule{"km", Rule::Other},
    LangRule{"kn", Rule::Hindi},     LangRule{"ko", Rule::Other},      LangRule{"ky", Rule::OneN1},
    LangRule{"lo", Rule::Other},     LangRule{"lt", Rule::Lithuanian}, LangRule{"lv", Rule::Latvian},
    LangRule{"mk", Rule::Macedonian}, LangRule{"ml", Rule::OneN1},     LangRule{"mn", Rule::OneN1},
    LangRule{"mr", Rule::OneN1},     LangRule{"ms", Rule::Other},      LangRule{"my", Rule::Other},
    LangRule{"nb", Rule::OneN1},     LangRule{"ne", Rule::OneN1},      LangRule{"nl", Rule::OneI1V0},
    LangRule{"nn", Rule::OneN1},     LangRule{"no", Rule::OneN1},      LangRule{"or", Rule::OneN1},
    LangRule{"pa", Rule::Hindi},     LangRule{"pl", Rule::Polish},     LangRule{"ps", Rule::OneN1},
    LangRule{"pt", Rule::French},    LangRule{"ro", Rule::Romanian},   LangRule{"ru", Rule::EastSlavic},
    LangRule{"sh", Rule::Serbian},   LangRule{"si", Rule::Hindi},      LangRule{"sk", Rule::Czech},
    LangRule{"sl", Rule::Slovenian}, LangRule{"sq", Rule::OneN1},      LangRule{"sr", Rule::Serbian},
    LangRule{"sv", Rule::OneI1V0},   LangRule{"sw", Rule::OneI1V0},    LangRule{"ta", Rule::OneN1},
    LangRule{"te", Rule::OneN1},     LangRule{"th", Rule::Other},      LangRule{"tl", Rule::Filipino},
    LangRule{"tr", Rule::OneN1},     LangRule{"uk", Rule::EastSlavic}, LangRule{"ur", Rule::OneI1V0},
    LangRule{"uz", Rule::OneN1},     LangRule{"vi", Rule::Other},      LangRule{"yo", Rule::Other},
    LangRule{"yue", Rule::Other},    LangRule{"zh", Rule::Other},      LangRule{"zu", Rule::Hindi},
};

Rule rule_for(std::string_view locale) noexcept {
    const Language l = language_of(locale);
    if (l.pt_pt) return Rule::Romance;
    const std::string_view lang = l.view();
    for (const LangRule& r : kRules)
        if (r.lang == lang) return r.rule;
    return Rule::OneI1V0;
}

// "many" for e = 0 in es/fr/it/pt/ca: a non-zero exact multiple of a million.
bool million(const Operands& o) noexcept { return o.v == 0 && o.i != 0 && o.i % 1000000u == 0; }

PluralCategory apply(Rule rule, const Operands& o) noexcept {
    const std::uint64_t i10 = o.i % 10, i100 = o.i % 100;
    const std::uint64_t f10 = o.f % 10, f100 = o.f % 100;
    switch (rule) {
    case Rule::Other: return C::Other;
    case Rule::OneI1V0: return o.i == 1 && o.v == 0 ? C::One : C::Other;
    case Rule::OneN1: return o.n_is(1) ? C::One : C::Other;
    case Rule::Romance:
        if (o.i == 1 && o.v == 0) return C::One;
        return million(o) ? C::Many : C::Other;
    case Rule::French:
        if (o.i <= 1) return C::One;
        return million(o) ? C::Many : C::Other;
    case Rule::Hindi: return o.i == 0 || o.n_is(1) ? C::One : C::Other;
    case Rule::EastSlavic:
        if (!o.integer()) return C::Other;
        if (i10 == 1 && i100 != 11) return C::One;
        if (in(i10, 2, 4) && !in(i100, 12, 14)) return C::Few;
        return C::Many;
    case Rule::Serbian:
        if ((o.v == 0 && i10 == 1 && i100 != 11) || (f10 == 1 && f100 != 11)) return C::One;
        if ((o.v == 0 && in(i10, 2, 4) && !in(i100, 12, 14)) || (in(f10, 2, 4) && !in(f100, 12, 14))) return C::Few;
        return C::Other;
    case Rule::Polish:
        if (!o.integer()) return C::Other;
        if (o.i == 1) return C::One;
        if (in(i10, 2, 4) && !in(i100, 12, 14)) return C::Few;
        return C::Many;
    case Rule::Czech:
        if (!o.integer()) return C::Many;
        if (o.i == 1) return C::One;
        if (in(o.i, 2, 4)) return C::Few;
        return C::Other;
    case Rule::Arabic:
        if (!o.integer()) return C::Other;
        if (o.i == 0) return C::Zero;
        if (o.i == 1) return C::One;
        if (o.i == 2) return C::Two;
        if (in(i100, 3, 10)) return C::Few;
        if (in(i100, 11, 99)) return C::Many;
        return C::Other;
    case Rule::Hebrew:
        if ((o.i == 1 && o.v == 0) || (o.i == 0 && o.v != 0)) return C::One;
        if (o.i == 2 && o.v == 0) return C::Two;
        return C::Other;
    case Rule::Lithuanian:
        if (!o.integer()) return C::Many;
        if (i10 == 1 && !in(i100, 11, 19)) return C::One;
        if (in(i10, 2, 9) && !in(i100, 11, 19)) return C::Few;
        return C::Other;
    case Rule::Latvian:
        if ((o.integer() && (i10 == 0 || in(i100, 11, 19))) || (o.v == 2 && in(f100, 11, 19))) return C::Zero;
        if ((o.integer() && i10 == 1 && i100 != 11) || (o.v == 2 && f10 == 1 && f100 != 11) ||
            (o.v != 2 && f10 == 1))
            return C::One;
        return C::Other;
    case Rule::Romanian:
        if (o.i == 1 && o.v == 0) return C::One;
        if (o.v != 0 || o.i == 0 || in(i100, 2, 19)) return C::Few;
        return C::Other;
    case Rule::Slovenian:
        if (o.v != 0) return C::Few;
        if (i100 == 1) return C::One;
        if (i100 == 2) return C::Two;
        if (in(i100, 3, 4)) return C::Few;
        return C::Other;
    case Rule::Irish:
        if (!o.integer()) return C::Other;
        if (o.i == 1) return C::One;
        if (o.i == 2) return C::Two;
        if (in(o.i, 3, 6)) return C::Few;
        if (in(o.i, 7, 10)) return C::Many;
        return C::Other;
    case Rule::Welsh:
        if (!o.integer()) return C::Other;
        switch (o.i) {
        case 0: return C::Zero;
        case 1: return C::One;
        case 2: return C::Two;
        case 3: return C::Few;
        case 6: return C::Many;
        default: return C::Other;
        }
    case Rule::Filipino: {
        const bool bad_i = i10 == 4 || i10 == 6 || i10 == 9;
        const bool bad_f = f10 == 4 || f10 == 6 || f10 == 9;
        if ((o.v == 0 && in(o.i, 1, 3)) || (o.v == 0 && !bad_i) || (o.v != 0 && !bad_f)) return C::One;
        return C::Other;
    }
    case Rule::Icelandic:
        // one: t = 0 and i % 10 = 1 and i % 100 != 11, or t != 0 (t: f without trailing zeros = f here)
        if ((o.f == 0 && i10 == 1 && i100 != 11) || o.f != 0) return C::One;
        return C::Other;
    case Rule::Macedonian:
        if ((o.v == 0 && i10 == 1 && i100 != 11) || (f10 == 1 && f100 != 11)) return C::One;
        return C::Other;
    case Rule::Danish:
        if (o.n_is(1) || (o.f != 0 && o.i <= 1)) return C::One;
        return C::Other;
    }
    return C::Other;
}

} // namespace

std::string_view plural_category_name(PluralCategory c) noexcept {
    switch (c) {
    case C::Zero: return "zero";
    case C::One: return "one";
    case C::Two: return "two";
    case C::Few: return "few";
    case C::Many: return "many";
    case C::Other: return "other";
    }
    return "other";
}

std::optional<PluralCategory> parse_plural_category(std::string_view name) noexcept {
    for (C c : {C::Zero, C::One, C::Two, C::Few, C::Many, C::Other})
        if (plural_category_name(c) == name) return c;
    return std::nullopt;
}

PluralCategory plural_category(std::string_view locale, double n) noexcept {
    if (!std::isfinite(n)) return C::Other;
    return apply(rule_for(locale), operands(n));
}

} // namespace victus::gameui
