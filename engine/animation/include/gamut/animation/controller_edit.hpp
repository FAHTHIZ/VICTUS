// SPDX-License-Identifier: Apache-2.0
// Editing animation controllers (ADR-0488): the operations behind Studio's controller editor,
// on a mutable copy of a parsed Controller. Each keeps state indices and name references
// consistent (transitions, the default state, conditions, blend-space and speed parameters, layer
// weight parameters and the layers' mirrored parameter lists) and fails without changing the
// controller when the edit would make it invalid. Save with `Controller::to_json()`; `validate`
// runs the same checks a load does.
#pragma once
#include "gamut/animation/controller.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gamut::animation {

// `base`, or `base 2`, `base 3`... whichever is not yet a state (parameter) name.
[[nodiscard]] std::string unique_state_name(const Controller& c, std::string_view base);
[[nodiscard]] std::string unique_parameter_name(const Controller& c, std::string_view base);

// States. add_state appends a clip state (`clip` may be empty: an empty state) and returns its
// index; the first state becomes the default. remove_state drops its transitions; the default
// moves to the first remaining state. The last state cannot be removed.
Result<std::int32_t> add_state(Controller& c, std::string_view name, std::string_view clip = {});
Status rename_state(Controller& c, std::int32_t state, std::string_view name);
Status remove_state(Controller& c, std::int32_t state);
Status set_default_state(Controller& c, std::int32_t state);
// Turns a state into a 1D (or 2D) blend space over float parameters, keeping its clip as the
// first point; or back into a single clip (the first point's clip).
Status set_state_motion(Controller& c, std::int32_t state, MotionType motion, std::string_view param_x = {},
                        std::string_view param_y = {});
Status add_blend_point(Controller& c, std::int32_t state, std::string_view clip, math::Vec2 at);
Status remove_blend_point(Controller& c, std::int32_t state, std::size_t point);

// Transitions. `from` -1 = any state. Returns the new index. New state transitions have exit
// time 1 (play the source state out), any-state ones none; a transition left without conditions gets exit time 1 too, since
// one of the two is required. An any-state transition also needs a condition before it validates.
Result<std::int32_t> add_transition(Controller& c, std::int32_t from, std::int32_t to, float duration = 0.2f);
Status remove_transition(Controller& c, std::int32_t transition);
// Adds a condition on `parameter` with the operator its type suggests (true for bools, the
// trigger for triggers, greater than 0 for numbers).
Status add_condition(Controller& c, std::int32_t transition, std::int32_t parameter);
Status remove_condition(Controller& c, std::int32_t transition, std::size_t condition);

// Parameters. rename_parameter updates every reference; remove_parameter drops the conditions
// that test it and fails while a blend space, state speed or layer weight still uses it.
Result<std::int32_t> add_parameter(Controller& c, std::string_view name, ParamType type, float default_value = 0);
Status rename_parameter(Controller& c, std::int32_t parameter, std::string_view name);
Status remove_parameter(Controller& c, std::int32_t parameter);

// Layers (ADR-0489). add_layer appends an override layer whose machine has one empty state (no
// influence until it gets a clip) and the controller's parameters. Names are unique.
[[nodiscard]] std::string unique_layer_name(const Controller& c, std::string_view base);
Result<std::int32_t> add_layer(Controller& c, std::string_view name);
Status rename_layer(Controller& c, std::int32_t layer, std::string_view name);
Status remove_layer(Controller& c, std::int32_t layer);
Status move_layer(Controller& c, std::int32_t layer, std::int32_t to); // reorders (layers apply in order)
// How a layer's mask lists a node: not at all, in `mask` (1), in `exclude` (0) or in
// `mask_weights` with a 0..1 weight. Setting a mode takes the node out of the other lists.
enum class MaskMode : std::uint8_t { None, Include, Exclude, Weight };
[[nodiscard]] MaskMode layer_mask_mode(const ControllerLayer& l, std::string_view node, float* weight = nullptr);
Status set_layer_mask(Controller& c, std::int32_t layer, std::string_view node, MaskMode mode, float weight = 0.5f);
// Applies `fn` to an editable copy of a layer's state machine (the state, blend and transition
// operations above work on it; parameters stay the controller's) and keeps it when `fn`
// succeeds. layer -1 edits the base machine (`c` itself).
Status edit_machine(Controller& c, std::int32_t layer, const std::function<Status(Controller&)>& fn);

// Graph layout (ADR-0492): where Studio draws a state (its stored "graph" position, else an
// automatic grid slot) and the Any State node; setting one rounds to whole canvas units.
inline constexpr math::Vec2 kGraphNodeSize{150.0f, 44.0f};
[[nodiscard]] math::Vec2 graph_position(const Controller& c, std::int32_t state);
[[nodiscard]] math::Vec2 any_state_position(const Controller& c);
Status set_graph_position(Controller& c, std::int32_t state, math::Vec2 at); // state -1 = Any State

// Copy and paste of states (ADR-0985). A clipboard holds copies of some states with their graph
// positions and the transitions whose both ends are among them (indices into `states`). Pasting
// appends the states under unique names ("Run" -> "Run 2"), offsets their positions, remaps the
// transitions and returns the new state indices. It fails without changing the controller when a
// pasted state or condition names a parameter the controller lacks, or when the limits on states
// or transitions would be exceeded.
struct StateClipboard {
    std::vector<ControllerState> states;           // `graph` always set
    std::vector<ControllerTransition> transitions; // from/to index `states`
    [[nodiscard]] bool empty() const noexcept { return states.empty(); }
};
[[nodiscard]] StateClipboard copy_states(const Controller& c, const std::vector<std::int32_t>& states);
Result<std::vector<std::int32_t>> paste_states(Controller& c, const StateClipboard& clip, math::Vec2 offset);

// Clip markers (ADR-0579): named events fired when playback passes a point of a clip (ADR-0321).
// They belong to the whole controller, so layers see them too. Positions are normalized (`at`,
// 0..1) or seconds (`time`); set_marker keeps whichever form the marker uses.
[[nodiscard]] std::vector<std::size_t> clip_markers(const Controller& c, std::string_view clip); // indices into c.markers, by position
[[nodiscard]] std::string unique_marker_name(const Controller& c, std::string_view clip, std::string_view base);
Result<std::size_t> add_marker(Controller& c, std::string_view clip, std::string_view name, float at);
Status set_marker(Controller& c, std::size_t marker, const ControllerMarker& value);
Status remove_marker(Controller& c, std::size_t marker);
// Normalized position of a marker in a clip of `duration` seconds (time markers are divided by
// it; 0 when unknown).
[[nodiscard]] float marker_position(const ControllerMarker& m, float duration) noexcept;

// The checks a load runs (Controller::from_json(to_json())).
Status validate(const Controller& c);

} // namespace gamut::animation
