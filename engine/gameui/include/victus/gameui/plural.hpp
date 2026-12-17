// SPDX-License-Identifier: Apache-2.0
// VICTUS plural rules (ADR-0286): CLDR cardinal plural categories for the languages games ship in.
// - plural_category("ru", 3) == PluralCategory::Few, plural_category("en", 1) == One, ...
// - The locale is matched on its language subtag ("pt-BR" -> "pt", "sr_Latn" -> "sr"); "pt-PT"
//   has its own rule. Unknown languages use the English rule (one for exactly 1, else other).
// - Numbers follow CLDR's operands: n is the absolute value, i its integer part, v the number of
//   visible fraction digits (up to 6, trailing zeros dropped), f those digits as an integer. So
//   1.5 is "other" in English, and in Russian 1.5 is "other" rather than "one".
// - Rules follow CLDR 44 (Unicode plural rules), integers and plain decimals only: compact
//   exponents ("1.2c6") are not modelled, so French and Spanish "many" applies to exact
//   multiples of a million.
#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

namespace victus::gameui {

enum class PluralCategory : std::uint8_t { Zero, One, Two, Few, Many, Other };

// "zero", "one", "two", "few", "many", "other".
[[nodiscard]] std::string_view plural_category_name(PluralCategory c) noexcept;
[[nodiscard]] std::optional<PluralCategory> parse_plural_category(std::string_view name) noexcept;

// The category of `n` in `locale`. Non-finite numbers are "other".
[[nodiscard]] PluralCategory plural_category(std::string_view locale, double n) noexcept;

} // namespace victus::gameui
