// SPDX-License-Identifier: Apache-2.0
// Plural rules, plural string table entries, loc.plural, UiText counts and string extraction
// (ADR-0272).
#include "victus/core/hash.hpp"
#include "victus/core/json.hpp"
#include "victus/gameplay/gameplay.hpp"
#include "victus/gameui/gameui.hpp"
#include "victus/gameui/localization.hpp"
#include "victus/script/script.hpp"
#include "victus/script/strings.hpp"

#include "doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace victus;
using gameui::PluralCategory;
using gameui::plural_category;

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        path = std::filesystem::temp_directory_path() / ("victus_plural_" + Uuid::generate().to_string().substr(0, 8));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    void write(const std::string& rel, const std::string& text) const {
        const auto p = path / rel;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    std::string read(const std::string& rel) const {
        std::ifstream in(path / rel, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
};

std::unique_ptr<script::ScriptHost> host_for(const TempDir& d, std::string fallback = "en") {
    script::HostOptions o;
    o.assets_root = d.path;
    o.default_locale = std::move(fallback);
    auto h = script::ScriptHost::create(o);
    REQUIRE(h.ok());
    return std::move(h).value();
}

std::string eval_str(script::ScriptHost& h, const char* src, scene::Scene* s = nullptr) {
    auto r = h.eval(src, s);
    REQUIRE_MESSAGE(r.ok(), (r.ok() ? "" : r.error().message));
    return r->as_string_or("<not a string>");
}

bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

} // namespace

TEST_CASE("plural rules: CLDR cardinal categories for the supported locales") {
    using C = PluralCategory;
    CHECK(plural_category("en", 1) == C::One);
    CHECK(plural_category("en", 0) == C::Other);
    CHECK(plural_category("en", 1.5) == C::Other);
    CHECK(plural_category("de", 1) == C::One);
    CHECK(plural_category("de", 2) == C::Other);
    CHECK(plural_category("it", 1) == C::One);
    CHECK(plural_category("it", 1000000) == C::Many);
    CHECK(plural_category("es", 1) == C::One);
    CHECK(plural_category("es", 1000000) == C::Many);
    CHECK(plural_category("es", 2) == C::Other);
    CHECK(plural_category("fr", 0) == C::One);
    CHECK(plural_category("fr", 1.5) == C::One);
    CHECK(plural_category("fr", 2) == C::Other);
    CHECK(plural_category("fr", 1000000) == C::Many);
    CHECK(plural_category("pt", 0) == C::One);
    CHECK(plural_category("pt-BR", 1) == C::One); // region falls back to the language
    CHECK(plural_category("pt_BR", 2) == C::Other);
    CHECK(plural_category("pt-PT", 0) == C::Other); // European Portuguese has its own rule
    CHECK(plural_category("ru", 1) == C::One);
    CHECK(plural_category("ru", 2) == C::Few);
    CHECK(plural_category("ru", 5) == C::Many);
    CHECK(plural_category("ru", 11) == C::Many);
    CHECK(plural_category("ru", 12) == C::Many);
    CHECK(plural_category("ru", 21) == C::One);
    CHECK(plural_category("ru", 22) == C::Few);
    CHECK(plural_category("ru", 111) == C::Many);
    CHECK(plural_category("ru", 1.5) == C::Other);
    CHECK(plural_category("uk", 3) == C::Few);
    CHECK(plural_category("uk", 0) == C::Many);
    CHECK(plural_category("pl", 1) == C::One);
    CHECK(plural_category("pl", 22) == C::Few);
    CHECK(plural_category("pl", 12) == C::Many);
    CHECK(plural_category("pl", 21) == C::Many);
    CHECK(plural_category("pl", 2.5) == C::Other);
    CHECK(plural_category("cs", 1) == C::One);
    CHECK(plural_category("cs", 3) == C::Few);
    CHECK(plural_category("cs", 5) == C::Other);
    CHECK(plural_category("cs", 1.5) == C::Many);
    CHECK(plural_category("ar", 0) == C::Zero);
    CHECK(plural_category("ar", 1) == C::One);
    CHECK(plural_category("ar", 2) == C::Two);
    CHECK(plural_category("ar", 3) == C::Few);
    CHECK(plural_category("ar", 103) == C::Few);
    CHECK(plural_category("ar", 11) == C::Many);
    CHECK(plural_category("ar", 99) == C::Many);
    CHECK(plural_category("ar", 100) == C::Other);
    CHECK(plural_category("ar", 1.5) == C::Other);
    CHECK(plural_category("bn", 0) == C::One);
    CHECK(plural_category("hi", 1) == C::One);
    CHECK(plural_category("hi", 0.5) == C::One);
    CHECK(plural_category("hi", 2) == C::Other);
    CHECK(plural_category("tr", 1) == C::One);
    CHECK(plural_category("tr", 2) == C::Other);
    for (const char* code : {"ja", "zh", "ko", "zh-Hant"}) {
        CHECK(plural_category(code, 1) == C::Other);
        CHECK(gameui::plural_categories(code) == std::vector<C>{C::Other});
        CHECK(gameui::has_plural_rules(code));
    }
    CHECK(plural_category("xx", 1) == C::Other);
    CHECK_FALSE(gameui::has_plural_rules("xx"));
    CHECK(gameui::plural_categories("ru") == std::vector<C>{C::One, C::Few, C::Many, C::Other});
    CHECK(gameui::plural_categories("ar") == std::vector<C>{C::Zero, C::One, C::Two, C::Few, C::Many, C::Other});
    CHECK(gameui::plural_categories("en") == std::vector<C>{C::One, C::Other});

    // The table covers every locale the engine promises.
    for (const char* code : {"en", "fr", "de", "es", "pt", "ru", "uk", "pl", "cs", "ar", "bn", "hi", "ja", "zh", "ko", "tr", "it"})
        CHECK_MESSAGE(gameui::has_plural_rules(code), code);
    // Every rule in the data table parses (a malformed rule would silently never match).
    for (const gameui::PluralRuleSet& set : gameui::plural_rules())
        for (const std::string_view rule : set.rules)
            if (!rule.empty()) {
                // Some count in 0..200 or a fraction matches each rule, so it is not dead.
                bool any = false;
                for (int i = 0; i <= 200 && !any; ++i) any = gameui::plural_rule_matches(rule, i) || gameui::plural_rule_matches(rule, i + 0.5);
                any = any || gameui::plural_rule_matches(rule, 1000000);
                CHECK_MESSAGE(any, (std::string(set.locales) + ": " + std::string(rule)));
            }
}

TEST_CASE("plural rules: the rule evaluator and count formatting") {
    CHECK(gameui::plural_rule_matches("n = 1", 1));
    CHECK(gameui::plural_rule_matches("n % 10 = 2..4", 23));
    CHECK_FALSE(gameui::plural_rule_matches("n % 10 = 2..4", 25));
    CHECK(gameui::plural_rule_matches("n = 2,5..7", 6));
    CHECK(gameui::plural_rule_matches("n != 1", 2));
    CHECK(gameui::plural_rule_matches("v != 0", 1.25));
    CHECK(gameui::plural_rule_matches("i = 1 and v = 0 or n = 7", 7));
    CHECK_FALSE(gameui::plural_rule_matches("n = 3..5", 3.5)); // ranges hold whole numbers only
    // Malformed rules are false instead of matching by accident.
    CHECK_FALSE(gameui::plural_rule_matches("n =", 1));
    CHECK_FALSE(gameui::plural_rule_matches("q = 1", 1));
    CHECK_FALSE(gameui::plural_rule_matches("n = 1 and", 1));
    CHECK_FALSE(gameui::plural_rule_matches("n = 1 extra", 1));
    CHECK_FALSE(gameui::plural_rule_matches("n % 0 = 1", 1));
    CHECK(gameui::format_count(3) == "3");
    CHECK(gameui::format_count(-2) == "-2");
    CHECK(gameui::format_count(1.5) == "1.5");
    CHECK(gameui::format_count(1000000) == "1000000");
    CHECK(gameui::to_string(PluralCategory::Few) == "few");
    CHECK(gameui::parse_plural_category("many") == PluralCategory::Many);
    CHECK_FALSE(gameui::parse_plural_category("several").has_value());
}

TEST_CASE("string tables: plural entries parse and old flattened keys keep working") {
    auto t = gameui::StringTable::parse(
        R"({"strings":{"hud":{"coins":{"one":"{count} coin","other":"{count} coins"},"title":"Coins",
            "pair":{"one":"a","left":"b"}}}})");
    REQUIRE(t.ok());
    const gameui::PluralForms* coins = t->find_plural("hud.coins");
    REQUIRE(coins);
    CHECK(*coins->get(PluralCategory::One) == "{count} coin");
    CHECK(coins->get(PluralCategory::Few) == nullptr);
    REQUIRE(t->find("hud.coins.other"));
    CHECK(*t->find("hud.coins.other") == "{count} coins"); // flattened as before
    CHECK(t->find_plural("hud.title") == nullptr);
    CHECK(t->find_plural("hud.pair") == nullptr); // "left" is not a category: a plain group
    CHECK(t->plural_keys() == std::vector<std::string>{"hud.coins"});
    CHECK(contains(t->keys(), "hud.coins"));
    CHECK(contains(t->keys(), "hud.pair.left"));
    // An object of categories without "other" is a plain group, not a plural entry.
    auto no_other = gameui::StringTable::parse(R"({"strings":{"k":{"one":"x","few":"y"}}})");
    REQUIRE(no_other.ok());
    CHECK(no_other->find_plural("k") == nullptr);
    CHECK(*no_other->find("k.few") == "y");
}

TEST_CASE("localization: find_plural falls back to other, then the fallback locale") {
    gameui::Localization loc("en");
    auto en = gameui::StringTable::parse(R"({"strings":{"coins":{"one":"{count} coin","other":"{count} coins"},
        "lives":{"one":"1 life","other":"{count} lives"},"plain":"Plain {count}"}})");
    auto ru = gameui::StringTable::parse(R"({"strings":{"coins":{"one":"{count} монета","few":"{count} монеты","other":"{count} монет"}}})");
    REQUIRE(en.ok());
    REQUIRE(ru.ok());
    loc.add("en", std::move(*en));
    loc.add("ru", std::move(*ru));
    CHECK(*loc.find_plural("coins", 1) == "{count} coin");
    CHECK(*loc.find_plural("coins", 7) == "{count} coins");
    REQUIRE(loc.set_locale("ru"));
    CHECK(*loc.find_plural("coins", 21) == "{count} монета");
    CHECK(*loc.find_plural("coins", 3) == "{count} монеты");
    CHECK(*loc.find_plural("coins", 5) == "{count} монет"); // no 'many' form: 'other'
    CHECK(*loc.find_plural("lives", 1) == "1 life");        // fallback locale, its own rules
    CHECK(*loc.find_plural("lives", 3) == "{count} lives");
    CHECK(*loc.find_plural("plain", 2) == "Plain {count}"); // plain string
    CHECK(loc.find_plural("nope", 2) == nullptr);
    CHECK(loc.has_plural("lives"));
    CHECK_FALSE(loc.has_plural("plain"));

    const std::vector<std::string> missing = gameui::missing_plural_forms(loc);
    CHECK(missing == std::vector<std::string>{"localization/ru.vstrings: 'coins' has no 'many' form (ru uses one, few, many, other)"});
}

TEST_CASE("script: loc.plural picks the form, fills {count} and parameters") {
    TempDir d;
    d.write("localization/en.vstrings",
            R"({"strings":{"hud":{"coins":{"one":"{count} coin for {name}","other":"{count} coins for {name}"},"score":"Score {count}"}}})");
    d.write("localization/pl.vstrings",
            R"({"strings":{"hud":{"coins":{"one":"{count} moneta","few":"{count} monety","many":"{count} monet","other":"{count} monety"}}}})");
    auto host = host_for(d);
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 1, {name = 'Ada'})") == "1 coin for Ada");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 4, {name = 'Ada'})") == "4 coins for Ada");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 2)") == "2 coins for {name}");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 2, {count = 'two', name = 'B'})") == "two coins for B");
    CHECK(eval_str(*host, "return loc.plural('hud.score', 3)") == "Score 3"); // plain entry
    CHECK(eval_str(*host, "return loc.plural('hud.missing', 3)") == "hud.missing");
    CHECK(eval_str(*host, "return tostring(loc.has('hud.coins'))") == "true");
    REQUIRE(eval_str(*host, "return tostring(loc.set_locale('pl'))") == "true");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 22)") == "22 monety");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 25)") == "25 monet");
    CHECK(eval_str(*host, "return loc.plural('hud.coins', 1.5)") == "1.5 monety");
    CHECK_FALSE(host->eval("return loc.plural('hud.coins')").ok());           // count required
    CHECK_FALSE(host->eval("return loc.plural('hud.coins', 'x')").ok());      // count must be a number
    CHECK_FALSE(host->eval("return loc.plural('hud.coins', 1, 5)").ok());     // params must be a table
}

TEST_CASE("gameui: keyed UiText with plural forms uses its count") {
    TempDir d;
    d.write("localization/en.vstrings", R"({"strings":{"coins":{"one":"{count} coin","other":"{count} coins"},"plain":"x {count}"}})");
    auto host = host_for(d);
    gameui::register_components();
    script::register_components();
    scene::Scene s;
    const scene::Entity c = s.create("Canvas");
    s.world().add<gameui::UiCanvasComponent>(c);
    const scene::Entity label = s.create("Label", c);
    s.world().add<gameui::UiRectComponent>(label).size = {200, 40};
    auto& t = s.world().add<gameui::UiTextComponent>(label);
    t.key = "coins";
    t.count = 1;
    gameplay::FrameTime ft;
    ft.dt = 1.0f / 60.0f;
    host->update(s, ft, nullptr);
    gameui::layout(s);
    std::vector<gameui::DrawItem> items;
    gameui::build_draw_list(s, items);
    REQUIRE(items.size() == 1);
    CHECK(items[0].text == "1 coin");
    REQUIRE(host->eval("scene.find('Label'):set('UiText', {count = 12})", &s).ok());
    gameui::build_draw_list(s, items);
    CHECK(items[0].text == "12 coins");
    // A plain keyed string is shown unchanged ({count} is only filled for plural entries).
    s.world().get<gameui::UiTextComponent>(label)->key = "plain";
    gameui::build_draw_list(s, items);
    CHECK(items[0].text == "x {count}");
}

TEST_CASE("strings: the Luau scanner finds literal keys and reports dynamic ones") {
    std::vector<script::StringUse> uses;
    std::vector<script::DynamicUse> dynamic;
    script::scan_luau_strings(R"lua(local a = loc.text("menu.start")
-- loc.text("commented.out")
--[[ loc.text("block.comment") ]]
local s = "loc.text('in.a.string')"
local b = loc.plural('hud.coins', n, {x = 1})
self:set_text_key ( "hud.title" )
loc.text(prefix .. "x")
loc.text("a" .. b)
loc.has(key)
foo.loc.text("not.loc")
local long = [==[ loc.text("in.long.string") ]==]
loc.text([[long.key]])
)lua",
                              "assets/scripts/hud.luau", uses, dynamic);
    REQUIRE(uses.size() == 4);
    CHECK(uses[0].key == "menu.start");
    CHECK(uses[0].line == 1);
    CHECK(uses[1].key == "hud.coins");
    CHECK(uses[1].plural);
    CHECK(uses[1].line == 5);
    CHECK(uses[2].key == "hud.title");
    CHECK(uses[3].key == "long.key");
    CHECK(uses[3].line == 12);
    REQUIRE(dynamic.size() == 3);
    CHECK(dynamic[0].line == 7);
    CHECK(dynamic[1].line == 8);
    CHECK(dynamic[2].call == "loc.has");
}

TEST_CASE("strings: extract reports missing, unused and plural misuse, and --write fills the base table") {
    TempDir d;
    d.write("scenes/main.vscene", R"({"entities":[{"name":"Label","components":{"UiText":{"text":"Start game","key":"menu.start"}}},
        {"name":"Coins","components":{"UiText":{"text":"Coins","key":"hud.coins","count":3}}},
        {"name":"Plain","components":{"UiText":{"text":"Literal","key":""}}}]})");
    d.write("assets/ui/button.vprefab", R"({"entities":[{"components":{"UiText":{"text":"OK","key":"dialog.ok"}}}]})");
    d.write("assets/scripts/hud.luau", "loc.text('hud.title')\nloc.plural('hud.lives', 3)\nloc.plural('hud.score', 1)\n");
    d.write("assets/localization/en.vstrings",
            R"({"name":"English","strings":{"hud":{"coins":{"one":"{count} coin","other":"{count} coins"},"score":"Score","title":"Title"},"old":{"unused":"Unused"}}})");
    auto r = script::extract_strings(d.path, "en");
    REQUIRE(r.ok());
    CHECK(r->table_exists);
    CHECK(r->table_path == "assets/localization/en.vstrings");
    CHECK(r->errors.empty());
    CHECK(r->missing == std::vector<std::string>{"dialog.ok", "hud.lives", "menu.start"});
    CHECK(r->unused == std::vector<std::string>{"old.unused"}); // hud.coins.one/other belong to hud.coins
    CHECK(r->not_plural == std::vector<std::string>{"hud.score"});
    CHECK(r->dynamic.empty());
    CHECK_FALSE(r->clean());
    const auto coins = std::find_if(r->uses.begin(), r->uses.end(), [](const script::StringUse& u) { return u.key == "hud.coins"; });
    REQUIRE(coins != r->uses.end());
    CHECK(coins->plural);
    CHECK(coins->file == "scenes/main.vscene");

    auto added = script::write_missing_strings(d.path, *r);
    REQUIRE(added.ok());
    CHECK(*added == 3);
    auto doc = json::parse(d.read("assets/localization/en.vstrings"));
    REQUIRE(doc.ok());
    CHECK((*doc)["name"].as_string() == "English"); // existing content kept
    CHECK((*doc)["strings"]["menu.start"].as_string() == "Start game");
    CHECK((*doc)["strings"]["dialog.ok"].as_string() == "OK");
    CHECK((*doc)["strings"]["hud"]["lives"]["one"].as_string() == "hud.lives"); // into the hud group
    CHECK((*doc)["strings"]["hud"]["lives"]["other"].as_string() == "hud.lives");
    CHECK((*doc)["strings"]["hud"]["title"].as_string() == "Title");
    auto again = script::extract_strings(d.path, "en");
    REQUIRE(again.ok());
    CHECK(again->missing.empty());
    CHECK(again->not_plural == std::vector<std::string>{"hud.score"});
}

TEST_CASE("strings: extract creates a missing table, scans visual scripts and lists unreadable files") {
    TempDir d;
    d.write("scenes/main.vscene", R"({"entities":[{"components":{"UiText":{"text":"Hello","key":"greet"}}}]})");
    d.write("scenes/broken.vscene", "{ not json");
    d.write("assets/scripts/bad.vgraph", "{\"nodes\": 5}");
    d.write("assets/scripts/dyn.luau", "loc.text(name)\n");
    d.write(".victus/cache/ignored.vprefab", "{ not json"); // hidden folders are skipped
    auto r = script::extract_strings(d.path, "ru");
    REQUIRE(r.ok());
    CHECK_FALSE(r->table_exists);
    CHECK(r->table_path == "assets/localization/ru.vstrings");
    CHECK(r->missing == std::vector<std::string>{"greet"});
    REQUIRE(r->errors.size() == 2);
    CHECK(r->errors[0].starts_with("scenes/broken.vscene: "));
    CHECK(r->errors[1].starts_with("assets/scripts/bad.vgraph: "));
    REQUIRE(r->dynamic.size() == 1);
    CHECK(r->dynamic[0].file == "assets/scripts/dyn.luau");
    auto added = script::write_missing_strings(d.path, *r);
    REQUIRE(added.ok());
    CHECK(*added == 1);
    auto t = gameui::StringTable::parse(d.read("assets/localization/ru.vstrings"));
    REQUIRE(t.ok());
    CHECK(*t->find("greet") == "Hello");

    // A table that is not valid JSON is reported and never overwritten.
    d.write("assets/localization/ru.vstrings", "{ broken");
    auto broken = script::extract_strings(d.path, "ru");
    REQUIRE(broken.ok());
    CHECK(std::any_of(broken->errors.begin(), broken->errors.end(),
                      [](const std::string& e) { return e.starts_with("assets/localization/ru.vstrings: "); }));
    CHECK_FALSE(script::write_missing_strings(d.path, *broken).ok());
    CHECK(d.read("assets/localization/ru.vstrings") == "{ broken");

    CHECK_FALSE(script::extract_strings(d.path / "nope", "en").ok());
}
