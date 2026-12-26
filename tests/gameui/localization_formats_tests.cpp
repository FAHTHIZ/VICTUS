// SPDX-License-Identifier: Apache-2.0
// gettext PO and XLIFF exchange for string tables (ADR-1002).
#include "gamut/gameui/localization_exchange.hpp"

#include "doctest.h"

#include <string>
#include <vector>

using namespace gamut;
using namespace gamut::gameui;

namespace {
StringTable table(std::string_view json) {
    auto t = StringTable::parse(json);
    REQUIRE(t);
    return std::move(*t);
}

StringsSheet sample() {
    static const StringTable en = table(R"({"name":"English","strings":{"menu":{"start":"Start","quit":"Quit \"now\""},
        "multi":"line one\nline two","amp":"Fish & <chips>","only_en":"Hello"}})");
    static const StringTable fr = table(R"({"strings":{"menu":{"start":"Démarrer"},"multi":"ligne un\nligne deux","amp":"Poisson & <frites>"}})");
    return sheet_from_tables({{"en", &en}, {"fr", &fr}});
}

std::optional<std::string> value(const StringsSheet& s, std::string_view key) {
    for (std::size_t i = 0; i < s.keys.size(); ++i)
        if (s.keys[i] == key) return s.cells[i][0];
    return std::nullopt;
}
} // namespace

TEST_CASE("strings po: export writes msgctxt keys, source text and translations, and reads back (ADR-1002)") {
    const StringsSheet sheet = sample();
    const std::string po = write_strings_po(sheet, "en", "fr");
    CHECK(po.find("\"Language: fr\\n\"") != std::string::npos);
    CHECK(po.find("\"Content-Type: text/plain; charset=UTF-8\\n\"") != std::string::npos);
    CHECK(po.find("msgctxt \"menu.start\"\nmsgid \"Start\"\nmsgstr \"Démarrer\"\n") != std::string::npos);
    CHECK(po.find("msgctxt \"menu.quit\"\nmsgid \"Quit \\\"now\\\"\"\nmsgstr \"\"\n") != std::string::npos);
    CHECK(po.find("msgid \"\"\n\"line one\\n\"\n\"line two\"\n") != std::string::npos);

    auto back = parse_strings_po(po);
    REQUIRE(back);
    REQUIRE(back->locales == std::vector<std::string>{"fr"});
    CHECK(back->keys == sheet.keys);
    CHECK(value(*back, "menu.start") == "Démarrer");
    CHECK(value(*back, "multi") == "ligne un\nligne deux");
    CHECK(value(*back, "amp") == "Poisson & <frites>");
    CHECK_FALSE(value(*back, "menu.quit").has_value()); // untranslated
    CHECK(back->skipped == 2);                           // menu.quit and only_en

    // A template (no target) has the key as msgid where the source lacks text.
    const std::string pot = write_strings_po(sheet, "fr", "");
    CHECK(pot.find("#. No fr text; the key is shown as the source.\nmsgctxt \"only_en\"\nmsgid \"only_en\"\nmsgstr \"\"") != std::string::npos);
    auto tmpl = parse_strings_po(pot, "de");
    REQUIRE(tmpl);
    CHECK(tmpl->locales == std::vector<std::string>{"de"});
    CHECK(tmpl->skipped == tmpl->keys.size());
    CHECK_FALSE(parse_strings_po(pot)); // no Language: and no locale given
}

TEST_CASE("strings po: fuzzy, obsolete, comments, escapes and errors (ADR-1002)") {
    const std::string po = "# translator comment\n"
                           "msgid \"\"\nmsgstr \"\"\n\"Language: pt_BR\\n\"\n\n"
                           "#: menu.lua:3\n#, fuzzy\nmsgctxt \"a\"\nmsgid \"A\"\nmsgstr \"Aa\"\n\n"
                           "msgctxt \"b\"\nmsgid \"B\"\nmsgstr \"tab\\there \\x41\\101\"\n"
                           "msgctxt \"c\"\nmsgid \"C\"\nmsgstr \"\"\n\"joined \"\n\"text\"\n\n"
                           "#~ msgctxt \"old\"\n#~ msgid \"Old\"\n#~ msgstr \"Velho\"\n";
    auto s = parse_strings_po(po);
    REQUIRE(s);
    CHECK(s->locales == std::vector<std::string>{"pt-BR"});
    CHECK(s->keys == std::vector<std::string>{"a", "b", "c"});
    CHECK_FALSE(value(*s, "a").has_value());
    CHECK(value(*s, "b") == "tab\there AA");
    CHECK(value(*s, "c") == "joined text");
    CHECK(s->skipped == 1);

    CHECK_FALSE(parse_strings_po("msgid \"x\"\nmsgstr \"y\"\n", "fr")); // no msgctxt key
    // Plural entries import as plural keys since ADR-1170 (French with no header: one, other).
    const auto pl = parse_strings_po("msgctxt \"k\"\nmsgid \"x\"\nmsgid_plural \"xs\"\nmsgstr[0] \"a\"\nmsgstr[1] \"b\"\n", "fr");
    REQUIRE(pl);
    CHECK(pl->keys == std::vector<std::string>{"k.one", "k.other"});
    CHECK_FALSE(parse_strings_po("msgctxt \"k\"\nmsgid \"x\"\nmsgstr \"a\"\nmsgctxt \"k\"\nmsgid \"x\"\nmsgstr \"b\"\n", "fr"));
    CHECK_FALSE(parse_strings_po("msgctxt \"k\"\nmsgid \"x\nmsgstr \"a\"\n", "fr"));
    CHECK_FALSE(parse_strings_po("bogus \"k\"\n", "fr"));
    const auto bad = parse_strings_po("msgctxt \"k\"\nmsgid \"x\"\nmsgstr \"\\q\"\n", "fr");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().message.find("line 3") != std::string::npos);
}

TEST_CASE("strings xliff: 1.2 export reads back, states and escapes (ADR-1002)") {
    const StringsSheet sheet = sample();
    const std::string x = write_strings_xliff(sheet, "en", "fr");
    CHECK(x.find("source-language=\"en\" target-language=\"fr\"") != std::string::npos);
    CHECK(x.find("<source>Fish &amp; &lt;chips&gt;</source>") != std::string::npos);
    CHECK(x.find("<target state=\"needs-translation\"></target>") != std::string::npos);
    auto back = parse_strings_xliff(x);
    REQUIRE(back);
    CHECK(back->locales == std::vector<std::string>{"fr"});
    CHECK(back->keys == sheet.keys);
    CHECK(value(*back, "amp") == "Poisson & <frites>");
    CHECK(value(*back, "multi") == "ligne un\nligne deux");
    CHECK(value(*back, "menu.start") == "Démarrer");
    CHECK_FALSE(value(*back, "menu.quit").has_value());
    CHECK(back->skipped == 2);
}

TEST_CASE("strings xliff: tool-written 1.2 and 2.0 files, inline markup, groups and refusals (ADR-1002)") {
    const std::string v12 = "\xEF\xBB\xBF<?xml version='1.0'?>\n<!-- from a CAT tool -->\n"
                            "<xliff version='1.2'><file source-language='en' target-language='de' datatype='plaintext' original='x'>"
                            "<header><note>hi</note></header><body><group id='g'>"
                            "<trans-unit id='1' resname='hud.score'><source>Score</source><target state='final'>Punkte <g id='b'>jetzt</g><x id='p'/>!</target></trans-unit>"
                            "</group><trans-unit id='hud.lives'><source>Lives</source><target><![CDATA[Leben <3]]> &#x263A;&#65;</target></trans-unit>"
                            "<trans-unit id='hud.new'><source>New</source><target state='new'>Neu</target></trans-unit>"
                            "</body></file></xliff>";
    auto a = parse_strings_xliff(v12);
    REQUIRE(a);
    CHECK(a->locales == std::vector<std::string>{"de"});
    CHECK(a->keys == std::vector<std::string>{"hud.score", "hud.lives", "hud.new"});
    CHECK(value(*a, "hud.score") == "Punkte jetzt!");
    CHECK(value(*a, "hud.lives") == "Leben <3 \xE2\x98\xBA" "A");
    CHECK_FALSE(value(*a, "hud.new").has_value());

    const std::string v20 = "<xliff xmlns='urn:oasis:names:tc:xliff:document:2.0' version='2.0' srcLang='en' trgLang='ja'><file id='f'>"
                            "<unit id='greet'><segment state='translated'><source>Hello</source><target>こんにちは</target></segment></unit>"
                            "<group id='g'><unit id='bye'><segment state='initial'><source>Bye</source><target>x</target></segment></unit></group>"
                            "<unit id='two'><segment><source>A.</source><target>あ。</target></segment><ignorable><source> </source><target> </target></ignorable>"
                            "<segment><source>B.</source><target>い。</target></segment></unit>"
                            "</file></xliff>";
    auto b = parse_strings_xliff(v20, "ja-JP");
    REQUIRE(b);
    CHECK(b->locales == std::vector<std::string>{"ja-JP"});
    CHECK(value(*b, "greet") == "こんにちは");
    CHECK_FALSE(value(*b, "bye").has_value());
    CHECK(value(*b, "two") == "あ。 い。");

    CHECK_FALSE(parse_strings_xliff("<!DOCTYPE x [<!ENTITY a 'b'>]><xliff version='1.2'/>", "fr"));
    CHECK_FALSE(parse_strings_xliff("<xliff version='1.2'><file><body><trans-unit id='a'><target>&bogus;</target></trans-unit></body></file></xliff>", "fr"));
    CHECK_FALSE(parse_strings_xliff("<xliff version='1.2'><file><body></file></xliff>", "fr"));
    CHECK_FALSE(parse_strings_xliff("<root/>", "fr"));
    CHECK_FALSE(parse_strings_xliff("<xliff version='1.2'><file><body><trans-unit id='a'/><trans-unit id='a'/></body></file></xliff>", "fr"));
}

TEST_CASE("strings exchange: format from file name and import into a table (ADR-1002)") {
    CHECK(exchange_format_for("a/b/strings.CSV") == ExchangeFormat::Csv);
    CHECK(exchange_format_for("fr.po") == ExchangeFormat::Po);
    CHECK(exchange_format_for("game.pot") == ExchangeFormat::Po);
    CHECK(exchange_format_for("fr.xlf") == ExchangeFormat::Xliff);
    CHECK(exchange_format_for("fr.XLIFF") == ExchangeFormat::Xliff);
    CHECK_FALSE(exchange_format_for("fr.json").has_value());
    CHECK_FALSE(exchange_format_for("noext").has_value());

    auto sheet = parse_strings_exchange(ExchangeFormat::Po, write_strings_po(sample(), "en", "fr"));
    REQUIRE(sheet);
    SheetImport rep;
    auto doc = apply_strings_sheet(R"({"strings":{"menu":{"start":"Ancien"}}})", *sheet, "fr", rep);
    REQUIRE(doc);
    CHECK(rep.changed == 1);
    CHECK(rep.added == 2); // multi, amp
    auto t = StringTable::parse(*doc);
    REQUIRE(t);
    CHECK(*t->find("menu.start") == "Démarrer");
    CHECK(t->find("menu.quit") == nullptr); // untranslated entries never create strings
}

TEST_CASE("localization: unused_message_keys finds keys no source mentions (ADR-1169)") {
    const StringTable en = table(R"({"strings": {
        "menu": {"start": "Start", "quit": "Quit", "credits": "Credits"},
        "coins": {"one": "{count} coin", "other": "{count} coins"},
        "item": {"sword": "Sword", "shield": "Shield"},
        "gate": {"bye": "Bye"},
        "hud": {"saved": "Saved", "title": "Title"},
        "old": {"banner": "Gone"}}})");
    const std::vector<std::string> keys = en.message_keys();
    const std::string_view luau = R"lua(
        self.entity:set_text_key("menu.start")
        print(loc.plural('coins', 3), loc.text("item." .. id)) -- it's a prefix
        local s = "unterminated
    )lua";
    const std::string_view scene = R"({"UiText": {"key": "hud.title", "text": "Title"}})";
    const std::string_view dialogue = "Guard: Don't come back. #id=gate.bye\n";
    const std::vector<std::string_view> sources{luau, scene, dialogue};
    const std::vector<std::string> used{"hud.saved"};
    const auto unused = unused_message_keys(keys, sources, used);
    CHECK(unused == std::vector<std::string>{"menu.credits", "menu.quit", "old.banner"});
    // With nothing to look at, every key is unused; an empty table has none.
    CHECK(unused_message_keys(keys, {}).size() == keys.size());
    CHECK(unused_message_keys({}, sources).empty());
    // A prefix only counts with a trailing '.' or '_', and must be shorter than the key.
    const std::vector<std::string_view> partial{R"("menu")", R"("old.banner.")"};
    CHECK(unused_message_keys(keys, partial).size() == keys.size());
}

TEST_CASE("localization: PO plural entries map msgstr[i] to CLDR categories (ADR-1170)") {
    auto po = [](std::string_view lang, std::string_view forms, std::string_view body) {
        std::string out = "msgid \"\"\nmsgstr \"\"\n\"Language: " + std::string(lang) + "\\n\"\n";
        if (!forms.empty()) out += "\"Plural-Forms: " + std::string(forms) + "\\n\"\n";
        return out + "\n" + std::string(body);
    };
    // Russian: three gettext forms; CLDR's fourth category, "other" (fractions), takes the last.
    const auto ru = parse_strings_po(po("ru",
        "nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);",
        "msgctxt \"coins\"\nmsgid \"{count} coin\"\nmsgid_plural \"{count} coins\"\n"
        "msgstr[0] \"{count} монета\"\nmsgstr[1] \"{count} монеты\"\nmsgstr[2] \"{count} монет\"\n\n"
        "msgctxt \"menu.start\"\nmsgid \"Start\"\nmsgstr \"Начать\"\n"));
    REQUIRE(ru);
    CHECK(ru->locales == std::vector<std::string>{"ru"});
    CHECK(ru->keys == std::vector<std::string>{"coins.one", "coins.few", "coins.many", "coins.other", "menu.start"});
    CHECK(value(*ru, "coins.one") == "{count} монета");
    CHECK(value(*ru, "coins.few") == "{count} монеты");
    CHECK(value(*ru, "coins.many") == "{count} монет");
    CHECK(value(*ru, "coins.other") == "{count} монет");
    CHECK(value(*ru, "menu.start") == "Начать");

    // Arabic: six forms in gettext's usual order line up with zero, one, two, few, many, other.
    const auto ar = parse_strings_po(po("ar",
        "nplurals=6; plural=n==0 ? 0 : n==1 ? 1 : n==2 ? 2 : n%100>=3 && n%100<=10 ? 3 : n%100>=11 ? 4 : 5;",
        "msgctxt \"d\"\nmsgid \"day\"\nmsgid_plural \"days\"\nmsgstr[0] \"z\"\nmsgstr[1] \"o\"\nmsgstr[2] \"t\"\n"
        "msgstr[3] \"f\"\nmsgstr[4] \"m\"\nmsgstr[5] \"x\"\n"));
    REQUIRE(ar);
    CHECK(ar->keys == std::vector<std::string>{"d.zero", "d.one", "d.two", "d.few", "d.many", "d.other"});
    CHECK(value(*ar, "d.other") == "x");

    // The formula decides, not the order: a file that lists "other" first still maps correctly.
    const auto en = parse_strings_po(po("en", "nplurals=2; plural=(n != 1) ? 0 : 1;",
        "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr[0] \"many\"\nmsgstr[1] \"single\"\n"));
    REQUIRE(en);
    CHECK(value(*en, "c.one") == "single");
    CHECK(value(*en, "c.other") == "many");

    // Japanese has one form, "other". Empty forms and fuzzy entries are skipped.
    const auto ja = parse_strings_po(po("ja", "nplurals=1; plural=0;",
        "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr[0] \"{count}枚\"\n\n"
        "#, fuzzy\nmsgctxt \"f\"\nmsgid \"f\"\nmsgid_plural \"fs\"\nmsgstr[0] \"guess\"\n"));
    REQUIRE(ja);
    CHECK(ja->keys == std::vector<std::string>{"c.other", "f.other"});
    CHECK(value(*ja, "c.other") == "{count}枚");
    CHECK_FALSE(value(*ja, "f.other").has_value());
    CHECK(ja->skipped == 1);
    const auto en_empty = parse_strings_po(po("en", "nplurals=2; plural=n != 1;",
        "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr[0] \"\"\nmsgstr[1] \"cs\"\n"));
    REQUIRE(en_empty);
    CHECK_FALSE(value(*en_empty, "c.one").has_value());
    CHECK(en_empty->skipped == 1);

    // Errors: no target language, form count that does not fit without a header, a broken
    // formula, forms out of order, msgstr[] without msgid_plural and plain msgstr in a plural entry.
    const std::string_view entry = "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr[0] \"a\"\nmsgstr[1] \"b\"\n";
    CHECK_FALSE(parse_strings_po(entry));
    CHECK_FALSE(parse_strings_po(po("ru", "", entry)));
    CHECK_FALSE(parse_strings_po(po("en", "nplurals=2; plural=(n != ;", entry)));
    CHECK_FALSE(parse_strings_po(po("en", "nplurals=2; plural=n != 1;",
        "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr[1] \"a\"\nmsgstr[0] \"b\"\n")));
    CHECK_FALSE(parse_strings_po(po("en", "", "msgctxt \"c\"\nmsgid \"c\"\nmsgstr[0] \"a\"\n")));
    CHECK_FALSE(parse_strings_po(po("en", "", "msgctxt \"c\"\nmsgid \"c\"\nmsgid_plural \"cs\"\nmsgstr \"a\"\n")));
    CHECK_FALSE(parse_strings_po(po("en", "nplurals=2; plural=((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((n))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));", entry)));

    // Applied to a table, the plural keys become one plural message.
    REQUIRE(ru);
    SheetImport rep;
    const auto doc = apply_strings_sheet("", *ru, "ru", rep);
    REQUIRE(doc);
    const auto t = StringTable::parse(*doc);
    REQUIRE(t);
    CHECK(t->message_keys() == std::vector<std::string>{"coins", "menu.start"});
}
