// SPDX-License-Identifier: Apache-2.0
// Dialogue screenplay format and runner (ADR-0350).
#include "victus/gameplay/dialogue.hpp"

#include <doctest.h>

#include <map>
#include <memory>
#include <optional>
#include <ostream> // doctest prints std::string_view through operator<< (MSVC needs the full stream)
#include <string>

using namespace victus;
using namespace victus::gameplay;

namespace {

std::shared_ptr<const Dialogue> compile(std::string_view text, std::vector<DialogueDiagnostic>* warnings = nullptr) {
    auto r = parse_dialogue(text, warnings);
    if (!r) FAIL(r.error().message);
    return std::make_shared<const Dialogue>(std::move(r.value()));
}

constexpr std::string_view kGate = R"(// The gate at night
# start
Guard (angry): Halt! Who goes there?
Guard: State your business, {player_name}.
* I'm a traveller. -> friendly
* [if has_pass] Show the pass. -> pass  <<set showed_pass = true>>
* None of yours! -> angry
    <<set rudeness += 1>>
    <<event guard_insulted>>

# friendly
Guard (smile): Welcome, then. #voice=vo/guard_welcome.ogg #camera=close
<<set met_guard = true>>
<<event gate_open>>
-> END

# pass
Guard (surprise): The king's seal!
-> friendly

# angry
<<if rudeness >= 2>>
Guard (angry): That's it. Guards!
<<event combat>>
<<elseif rudeness == 1>>
Guard (frown): Watch your tongue.
<<else>>
Guard: Hm.
<<endif>>
)";

} // namespace

TEST_CASE("dialogue parses a screenplay into sections, speakers and variables") {
    std::vector<DialogueDiagnostic> warnings;
    auto d = compile(kGate, &warnings);
    REQUIRE(d->sections.size() == 4);
    CHECK(d->sections[0].name == "start");
    CHECK(d->section("angry") != nullptr);
    REQUIRE(d->speakers.size() == 1);
    CHECK(d->speakers[0] == "Guard");
    CHECK(d->variables == std::vector<std::string>{"met_guard", "rudeness", "showed_pass"});
    CHECK(warnings.empty());
}

TEST_CASE("dialogue runner plays lines, substitutes text and follows choices") {
    DialogueRunner r(compile(kGate));
    r.set_variable("player_name", DialogueValue("Ada"));
    REQUIRE(r.start());
    REQUIRE(r.state() == DialogueState::Line);
    CHECK(r.line().speaker == "Guard");
    CHECK(r.line().emotion == "angry");
    CHECK(r.line().text == "Halt! Who goes there?");
    r.advance();
    CHECK(r.line().text == "State your business, Ada.");
    CHECK(r.line().emotion.empty());
    r.advance();
    REQUIRE(r.state() == DialogueState::Choice);
    REQUIRE(r.choices().size() == 2); // the pass option is hidden without has_pass
    CHECK(r.choices()[1].text == "None of yours!");
    REQUIRE(r.choose(0));
    REQUIRE(r.state() == DialogueState::Line);
    CHECK(r.line().emotion == "smile");
    CHECK(r.line().tag("voice") == "vo/guard_welcome.ogg");
    CHECK(r.line().tag("camera") == "close");
    CHECK(r.line().text == "Welcome, then.");
    r.advance();
    CHECK(r.state() == DialogueState::Ended);
    CHECK(dialogue_truthy(r.variable("met_guard")));
    CHECK(r.take_events() == std::vector<std::string>{"gate_open"});
    CHECK(r.visited("friendly"));
    CHECK_FALSE(r.visited("angry"));
}

TEST_CASE("dialogue choice commands, conditions and if/elseif/else branches") {
    DialogueRunner r(compile(kGate));
    // first insult: rudeness 1 -> "Watch your tongue."
    REQUIRE(r.start());
    r.advance();
    r.advance();
    REQUIRE(r.choose(1));
    CHECK(r.take_events() == std::vector<std::string>{"guard_insulted"});
    CHECK(r.line().text == "Watch your tongue.");
    CHECK(r.line().emotion == "frown");
    r.advance();
    CHECK(r.state() == DialogueState::Ended);
    // second insult: rudeness 2 -> combat; variables persist between conversations
    REQUIRE(r.start());
    r.advance();
    r.advance();
    REQUIRE(r.choose(1));
    CHECK(r.line().text == "That's it. Guards!");
    r.advance();
    CHECK(r.take_events() == std::vector<std::string>{"guard_insulted", "combat"});
    CHECK(r.variable("rudeness").as_number() == 2.0);
    // a resolver supplies outside state (an inventory item) to the guarded option
    r.set_resolver([](std::string_view name) -> std::optional<DialogueValue> {
        if (name == "has_pass") return DialogueValue(true);
        return std::nullopt;
    });
    REQUIRE(r.start());
    r.advance();
    r.advance();
    REQUIRE(r.choices().size() == 3);
    CHECK(r.choices()[1].text == "Show the pass.");
    CHECK(r.choices()[1].option == 1);
    REQUIRE(r.choose(1));
    CHECK(dialogue_truthy(r.variable("showed_pass")));
    CHECK(r.line().text == "The king's seal!");
    r.advance();
    CHECK(r.line().text == "Welcome, then.");
    CHECK_FALSE(r.choose(5));
}

TEST_CASE("dialogue implicit start, narration, waits and option fallthrough") {
    auto d = compile(R"(The wind howls.
: Note: the narrator can use colons.
Old Man: Take this.
<<wait 0.5>>
* Thanks.
* No.
  <<set refused = true>>
Old Man: Refused is {refused}.
)");
    DialogueRunner r(d);
    REQUIRE(r.start());
    CHECK(r.line().speaker.empty());
    CHECK(r.line().text == "The wind howls.");
    r.advance();
    CHECK(r.line().speaker.empty());
    CHECK(r.line().text == "Note: the narrator can use colons.");
    r.advance();
    CHECK(r.line().speaker == "Old Man");
    r.advance();
    REQUIRE(r.state() == DialogueState::Waiting);
    CHECK_FALSE(r.update(0.25f));
    CHECK(r.update(0.3f));
    REQUIRE(r.state() == DialogueState::Choice);
    REQUIRE(r.choose(1));
    CHECK(r.line().text == "Refused is true.");
}

TEST_CASE("dialogue expressions") {
    std::map<std::string, DialogueValue, std::less<>> vars;
    vars["gold"] = DialogueValue(12.0);
    vars["name"] = DialogueValue("Ada");
    const auto eval = [&](std::string_view e) {
        auto r = evaluate_dialogue_expression(e, vars);
        REQUIRE(r.ok());
        return r.value();
    };
    CHECK(eval("gold >= 10 && name == \"Ada\"").as_bool());
    CHECK_FALSE(eval("!(gold > 5) || unknown").as_bool());
    CHECK(eval("gold * 2 + 1").as_number() == 25.0);
    CHECK(eval("gold / 0").as_number() == 0.0);
    CHECK(dialogue_to_string(eval("name + \" has \" + gold")) == "Ada has 12");
    CHECK(eval("unknown == false").as_bool());
    CHECK(eval("unknown == 0").as_bool());
    CHECK(eval("-gold < 0").as_bool());
    CHECK_FALSE(evaluate_dialogue_expression("gold >", vars).ok());
    CHECK_FALSE(evaluate_dialogue_expression("nope(1)", vars).ok());
    CHECK_FALSE(evaluate_dialogue_expression("\"open", vars).ok());
}

TEST_CASE("dialogue reports errors with line numbers and warns about orphans") {
    const auto err = [](std::string_view text) {
        auto r = parse_dialogue(text);
        REQUIRE_FALSE(r.ok());
        return r.error().message;
    };
    CHECK(err("A: hi\n-> nowhere\n").find("line 2") != std::string::npos);
    CHECK(err("A: hi\n<<if x>>\nA: x\n").find("<<endif>>") != std::string::npos);
    CHECK(err("<<endif>>\n").find("without") != std::string::npos);
    CHECK(err("# a\nA: hi\n# a\n").find("twice") != std::string::npos);
    CHECK(err("A: {gold >}\n").find("line 1") != std::string::npos);
    CHECK(err("<<dance>>\n").find("unknown command") != std::string::npos);
    CHECK(err("* [if x Show -> a\n").find("']'") != std::string::npos);
    std::vector<DialogueDiagnostic> warnings;
    REQUIRE(parse_dialogue("# start\nA: hi\n# lonely\nB: nobody comes here\n", &warnings).ok());
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].line == 4);
}

TEST_CASE("dialogue loops are bounded and visited() works in conditions") {
    auto d = compile("# start\n<<set n += 1>>\n-> start\n");
    DialogueRunner r(d);
    REQUIRE(r.start());
    CHECK(r.state() == DialogueState::Ended);
    REQUIRE_FALSE(r.errors().empty());

    DialogueRunner v(compile(R"(# start
<<if visited("shop")>>
Clerk: Back again?
<<else>>
Clerk: Welcome!
<<endif>>
-> shop
# shop
Clerk: What'll it be?
)"));
    REQUIRE(v.start());
    CHECK(v.line().text == "Welcome!");
    v.advance();
    CHECK(v.line().text == "What'll it be?");
    v.advance();
    REQUIRE(v.start());
    CHECK(v.line().text == "Back again?");
    CHECK(v.start("shop"));
    CHECK_FALSE(v.start("missing"));
}

// ---- localization (ADR-0415) ---------------------------------------------------------------

namespace {
constexpr std::string_view kLocalized = R"(# start
Guard (angry): Halt! #id=gate.halt #camera=close
Guard: State your business, {name}. #id=gate.business
Narrator line without an id.
* I'm a traveller. #id=gate.traveller -> friendly
* [if has_pass] Show the pass. -> friendly #id=gate.pass
* Room #2
# friendly
Guard: Welcome. #id=gate.welcome
)";
} // namespace

TEST_CASE("dialogue: #id tags on lines and choices are parsed and listed (ADR-0415)") {
    auto d = compile(kLocalized);
    const auto& choice = d->program[3];
    REQUIRE(choice.op == DialogueInstruction::Op::Choice);
    REQUIRE(choice.options.size() == 3);
    CHECK(choice.options[0].text == "I'm a traveller.");
    CHECK(dialogue_tag(choice.options[0].tags, "id") == "gate.traveller");
    CHECK(choice.options[0].target == "friendly");
    CHECK(choice.options[1].text == "Show the pass.");
    CHECK(choice.options[1].target == "friendly");
    CHECK(dialogue_tag(choice.options[1].tags, "id") == "gate.pass");
    CHECK(choice.options[2].text == "Room #2"); // not a tag: choices only take #name tags
    CHECK(choice.options[2].tags.empty());
    CHECK(d->program[0].c == "Halt!");
    CHECK(dialogue_tag(d->program[0].tags, "camera") == "close");

    const auto strings = dialogue_strings(*d);
    REQUIRE(strings.size() == 5);
    CHECK(strings[0].id == "gate.halt");
    CHECK(strings[0].text == "Halt!");
    CHECK(strings[0].speaker == "Guard");
    CHECK(strings[0].line == 2);
    CHECK(strings[1].text == "State your business, {name}.");
    CHECK(strings[2].id == "gate.traveller");
    CHECK(strings[2].choice);
    CHECK(strings[3].id == "gate.pass");
    CHECK(strings[4].id == "gate.welcome");
    CHECK(dialogue_speaker_key("Guard") == "speaker.Guard");
}

TEST_CASE("dialogue: a translator replaces lines, choices and speaker names (ADR-0415)") {
    std::map<std::string, std::string, std::less<>> fr{
        {"gate.halt", "Halte !"},
        {"gate.business", "Que voulez-vous, {name} ?"},
        {"gate.traveller", "Je suis voyageur."},
        {"speaker.Guard", "Garde"},
        {"gate.welcome", ""}, // empty translations fall back to the screenplay
    };
    DialogueRunner r(compile(kLocalized));
    r.set_translator([&](std::string_view id) -> std::optional<std::string> {
        if (auto it = fr.find(id); it != fr.end()) return it->second;
        return std::nullopt;
    });
    r.set_variable("name", DialogueValue("Ada"));
    r.set_variable("has_pass", DialogueValue(true));
    REQUIRE(r.start());
    CHECK(r.line().text == "Halte !");
    CHECK(r.line().speaker == "Guard"); // the entity name stays, for lip sync and gaze
    CHECK(r.line().speaker_label == "Garde");
    r.advance();
    CHECK(r.line().text == "Que voulez-vous, Ada ?"); // {expr} works inside translations
    r.advance();
    CHECK(r.line().text == "Narrator line without an id.");
    CHECK(r.line().speaker_label.empty());
    r.advance();
    REQUIRE(r.state() == DialogueState::Choice);
    REQUIRE(r.choices().size() == 3);
    CHECK(r.choices()[0].text == "Je suis voyageur.");
    CHECK(r.choices()[1].text == "Show the pass."); // no translation: as written
    REQUIRE(r.choose(0));
    CHECK(r.line().text == "Welcome.");
    CHECK(r.line().speaker_label == "Garde");

    DialogueRunner plain(compile(kLocalized)); // without a translator everything is as written
    REQUIRE(plain.start());
    CHECK(plain.line().text == "Halt!");
    CHECK(plain.line().speaker_label == "Guard");
}

TEST_CASE("dialogue: #id mistakes are reported (ADR-0415)") {
    auto empty = parse_dialogue("Guard: Halt! #id=\n");
    REQUIRE_FALSE(empty.ok());
    CHECK(empty.error().message.find("line 1") != std::string::npos);
    CHECK(empty.error().message.find("#id") != std::string::npos);
    CHECK_FALSE(parse_dialogue("* Go #id -> END\n").ok());

    std::vector<DialogueDiagnostic> warnings;
    auto dup = parse_dialogue("A: One. #id=same\nA: Two. #id=same\nA: One. #id=same2\nA: One. #id=same2\n", &warnings);
    REQUIRE(dup.ok());
    REQUIRE(warnings.size() == 1); // the same id on the same text is fine
    CHECK(warnings[0].line == 2);
    CHECK(warnings[0].message.find("#id=same") != std::string::npos);
}

TEST_CASE("dialogue: add_dialogue_strings fills a default-locale table without touching it (ADR-0416)") {
    auto d = compile(kLocalized);
    const auto strings = dialogue_strings(*d);

    auto fresh = add_dialogue_strings("", strings);
    REQUIRE(fresh.ok());
    CHECK(fresh->added == std::vector<std::string>{"gate.halt", "gate.business", "gate.traveller", "gate.pass", "gate.welcome",
                                                   "speaker.Guard"});
    auto parsed = json::parse(fresh->text);
    REQUIRE(parsed.ok());
    CHECK((*parsed)["strings"]["gate"]["halt"].as_string() == "Halt!");
    CHECK((*parsed)["strings"]["gate"]["business"].as_string() == "State your business, {name}.");
    CHECK((*parsed)["strings"]["speaker"]["Guard"].as_string() == "Guard");

    // existing nested or dotted entries stay as they are; a string in the way is a conflict
    auto merged = add_dialogue_strings(R"({"name": "English", "strings": {
        "gate": {"halt": "Stop right there!"}, "gate.business": "Why are you here?", "speaker": "oops"}})",
                                       strings);
    REQUIRE(merged.ok());
    CHECK(merged->added == std::vector<std::string>{"gate.traveller", "gate.pass", "gate.welcome"});
    CHECK(merged->conflicts == std::vector<std::string>{"speaker.Guard"});
    auto m = json::parse(merged->text);
    REQUIRE(m.ok());
    CHECK((*m)["name"].as_string() == "English");
    CHECK((*m)["strings"]["gate"]["halt"].as_string() == "Stop right there!");
    CHECK((*m)["strings"]["gate.business"].as_string() == "Why are you here?");
    CHECK((*m)["strings"]["gate"]["pass"].as_string() == "Show the pass.");

    auto again = add_dialogue_strings(fresh->text, strings);
    REQUIRE(again.ok());
    CHECK(again->added.empty());
    CHECK(again->text == fresh->text);

    auto no_speakers = add_dialogue_strings("", strings, false);
    REQUIRE(no_speakers.ok());
    CHECK(no_speakers->added.size() == 5);
    CHECK_FALSE(add_dialogue_strings("[1, 2]", strings).ok());
    CHECK_FALSE(add_dialogue_strings("{\"strings\": 3}", strings).ok());
    CHECK_FALSE(add_dialogue_strings("{ not json", strings).ok());
}
