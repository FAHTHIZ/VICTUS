// SPDX-License-Identifier: Apache-2.0
// Studio shortcut map (ADR-0582, audit E3): chord text, defaults, conflicts and preferences JSON.
#include "doctest.h"
#include "victus/editor/shortcuts.hpp"

using namespace victus;
using namespace victus::editor;

TEST_CASE("shortcuts: chords parse and format (ADR-0582)") {
    auto c = parse_chord("ctrl+shift+p");
    REQUIRE(c);
    CHECK(c->ctrl);
    CHECK(c->shift);
    CHECK_FALSE(c->alt);
    CHECK(c->key == "P");
    CHECK(format_chord(*c) == "Ctrl+Shift+P");
    CHECK(parse_chord("Ctrl+=")->key == "Equal");
    CHECK(format_chord(*parse_chord("Ctrl+=")) == "Ctrl+=");
    CHECK(parse_chord("Ctrl++")->key == "Equal");
    CHECK(parse_chord("Ctrl+Keypad+")->key == "KeypadAdd");
    CHECK(format_chord(*parse_chord("Ctrl+Keypad-")) == "Ctrl+Keypad-");
    CHECK(parse_chord("Alt+Shift+F5")->alt);
    CHECK(parse_chord("F1")->key == "F1");
    CHECK(format_chord(*parse_chord("Shift+Alt+Ctrl+x")) == "Ctrl+Shift+Alt+X"); // canonical order
    CHECK_FALSE(parse_chord(""));
    CHECK_FALSE(parse_chord("Ctrl+"));
    CHECK_FALSE(parse_chord("Ctrl+Two Words"));
    CHECK(format_chord(KeyChord{}).empty());
}

TEST_CASE("shortcuts: every action has an id, a valid default and no default conflicts (ADR-0582)") {
    ShortcutMap m;
    for (int i = 0; i < static_cast<int>(ShortcutAction::Count); ++i) {
        const auto a = static_cast<ShortcutAction>(i);
        const ShortcutInfo& s = shortcut_info(a);
        CAPTURE(s.id);
        CHECK(s.action == a);
        CHECK(shortcut_by_id(s.id) == a);
        CHECK(parse_chord(s.primary));
        CHECK(m.is_default(a));
        CHECK_FALSE(m.label(a).empty());
    }
    CHECK(m.conflicts().empty());
    CHECK(m.label(ShortcutAction::Redo) == "Ctrl+Y");
    CHECK(format_chord(m.bindings(ShortcutAction::Redo)[1]) == "Ctrl+Shift+Z");
    CHECK_FALSE(shortcut_by_id("nope"));
}

TEST_CASE("shortcuts: rebinding, conflicts and preferences round trip (ADR-0582)") {
    ShortcutMap m;
    m.set(ShortcutAction::Duplicate, 0, *parse_chord("Ctrl+Z")); // clashes with Undo
    const auto clash = m.conflicts();
    REQUIRE(clash.size() == 2);
    CHECK(clash[0] == ShortcutAction::Undo);
    CHECK(clash[1] == ShortcutAction::Duplicate);
    CHECK(m.actions_for(*parse_chord("Ctrl+Z")).size() == 2);
    m.set(ShortcutAction::Duplicate, 0, *parse_chord("Ctrl+Shift+D"));
    m.set(ShortcutAction::Help, 0, {}); // unbound
    CHECK(m.conflicts().empty());
    CHECK(m.label(ShortcutAction::Help).empty());

    const json::Value saved = m.to_json();
    CHECK(saved.size() == 2); // only the changed actions
    ShortcutMap back;
    back.from_json(saved);
    CHECK(back.label(ShortcutAction::Duplicate) == "Ctrl+Shift+D");
    CHECK(back.bindings(ShortcutAction::Help)[0].empty());
    CHECK(back.is_default(ShortcutAction::Undo));

    // Bad entries are ignored; the rest still load.
    auto doc = json::parse(R"({"undo": ["Ctrl+", ""], "bogus": ["Ctrl+Q"], "save": ["Ctrl+Alt+S"]})");
    REQUIRE(doc);
    ShortcutMap loaded;
    loaded.from_json(*doc);
    CHECK(loaded.is_default(ShortcutAction::Undo));
    CHECK(loaded.label(ShortcutAction::Save) == "Ctrl+Alt+S");

    back.reset(ShortcutAction::Duplicate);
    CHECK(back.is_default(ShortcutAction::Duplicate));
    back.reset_all();
    CHECK(back.to_json().size() == 0);
}
