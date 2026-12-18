# Dialogue

VICTUS conversations are written as screenplays in `.vdlg` text files (ADR-0350). The format is
close to Yarn Spinner and Ink, so a writer can type a whole scene without a node editor.

```text
// The gate at night
# start
Guard (angry): Halt! Who goes there?
Guard: State your business, {player_name}.
* I'm a traveller. -> friendly
* [if has_pass] Show the pass. -> pass  <<set showed_pass = true>>
* None of yours! -> angry
    <<set rudeness += 1>>
    <<event guard_insulted>>

# friendly
Guard (smile): Welcome, then. #voice=vo/guard_welcome.ogg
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
<<else>>
Guard (frown): Watch your tongue.
<<endif>>
```

## Syntax

| Write | Meaning |
| --- | --- |
| `Speaker: text` | A spoken line. `Speaker (emotion): text` adds an emotion (for example `smile`, `frown`, `angry`, `surprise`). |
| plain text, or `: text` | Narration (no speaker). Start with `:` when the text itself contains a colon. |
| `#key=value` at the end of a line | Tags: voice clip, duration, camera, anything the game reads. |
| `{expr}` | Replaced by the value of an expression. |
| `# name` | Starts a section. Lines before the first section form `start`. A section ends the conversation unless it jumps. |
| `-> name`, `-> END` | Jump to a section, or end. |
| `* text -> name` | A choice. Consecutive `*` lines form one choice group. Without `->` the conversation continues after the group. |
| `* [if cond] text` | A choice offered only when `cond` is true. |
| `<<set x = expr>>` | Set a variable; also `+=`, `-=`, `*=`, `/=`. After a choice (same line or indented below) it runs when that choice is picked. |
| `<<event name>>` | Fire a game event. |
| `<<if c>>`, `<<elseif c>>`, `<<else>>`, `<<endif>>` | Branches. |
| `<<wait 1.5>>` | Pause. |
| `<<stop>>` | End the conversation. |
| `// comment` | Ignored. |

Expressions use numbers, `true`/`false`, `"strings"`, variables, `! && || == != < <= > >= + - * / %`,
parentheses and the functions `visited("section")`, `round`, `floor` and `abs`. A variable that was
never set reads as `false`, `0` or `""`. Games can supply outside values (inventory counts, quest
state) through a resolver.

## Running a dialogue from C++

```cpp
auto d = victus::gameplay::parse_dialogue(text);      // Result<Dialogue>, errors name the line
victus::gameplay::DialogueRunner run(std::make_shared<const victus::gameplay::Dialogue>(*d));
run.start();
while (run.active()) {
    if (run.state() == DialogueState::Line) { show(run.line()); run.advance(); }
    else if (run.state() == DialogueState::Choice) run.choose(pick(run.choices()));
    else run.update(dt);
    for (auto& e : run.take_events()) fire(e);
}
```

Variables persist across `start()` calls; save them with `variables()` and restore them with
`set_variables()`.
