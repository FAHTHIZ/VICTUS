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

## Conversations without code

Add a **Conversation** behaviour to a character (ADR-0351) and set **Dialogue** to a `.vdlg` file
(or type the screenplay into **Script**). When the player comes within **Range** and presses
Interact (E), the conversation plays in a dialogue box at the bottom of the screen: the speaker's
name, the line typed out at **Text Speed**, and the choices (W/S or the arrow keys pick, E selects;
E during typing shows the whole line). While the box is open the player stands still: its
movement, looking, jumping, shooting and its own scripts' input are held (untick **Lock Player** to
let it walk during the conversation).

- Speakers are the objects with those names; use **Speakers** (`Guard=Gate Guard; You=Player`)
  when they differ. A speaker moves its mouth with the words (lip sync) and its Animator's
  `expression` parameter follows the emotion in parentheses: `smile`, `happy`, `laugh` (2),
  `frown`, `sad`, `angry` (3), `surprise`, `scared` (4), anything else neutral (0).
- `#voice=vo/line.ogg` plays a recorded line at the speaker and lip-syncs to it: the clip (WAV,
  Ogg Vorbis, MP3 or FLAC) is decoded once, its loudness envelope aligns the typed words phrase
  by phrase and closes the mouth in the pauses. A clip that cannot be read is reported once and
  the line lip-syncs from its text. Without a voice, `#duration=2.5` fits the lip sync to that
  length.
- `<<event open_gate>>` fires the gameplay event `open_gate` (listen for it in a script or a
  visual graph). Every conversation also fires `conversation_started`, `dialogue_line`,
  `dialogue_choice` and `conversation_ended`.
- Variables are shared by all conversations in the scene. Conditions can also read `score`,
  `health`, `item.Key` (how many Keys the player carries) and `talked.Guard` (how many
  conversations with the object named Guard have finished).

`victus check` and export compile every `.vdlg` file and point at the line of any mistake.

## Scripts and visual graphs

```lua
local guard = scene.find("Guard")
dialogue.set("player_name", "Ada")   -- read in screenplays as {player_name} or in conditions
guard:talk("pass")                   -- start at # pass, wherever the player is
if guard:is_talking() then ... end
local who = dialogue.active()        -- the entity whose conversation is on screen, or nil
dialogue.stop()
local ok, err = dialogue.check(text) -- false, "line 3: ..." for a broken screenplay
```

Visual graphs have Start Conversation, End Conversation and Set Dialogue Variable nodes, and the
events On Conversation Started, On Conversation Ended, On Dialogue Line (speaker, text, emotion)
and On Dialogue Choice (choice number).
