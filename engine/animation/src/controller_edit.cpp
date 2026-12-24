// SPDX-License-Identifier: Apache-2.0
// Controller editing operations (ADR-0488) for Studio's controller editor.
#include "gamut/animation/controller_edit.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <memory>

namespace gamut::animation {

namespace {

constexpr std::size_t kMaxName = 128;

Error invalid(std::string what) { return make_error(ErrorCode::InvalidArgument, "animation controller: " + std::move(what)); }

bool valid_state(const Controller& c, std::int32_t s) { return s >= 0 && static_cast<std::size_t>(s) < c.states.size(); }
bool valid_param(const Controller& c, std::int32_t p) { return p >= 0 && static_cast<std::size_t>(p) < c.parameters.size(); }
bool valid_transition(const Controller& c, std::int32_t t) { return t >= 0 && static_cast<std::size_t>(t) < c.transitions.size(); }

Status check_name(std::string_view name, std::string_view what) {
    if (name.empty()) return invalid(std::format("a {} needs a name", what));
    if (name == "*") return invalid(std::format("\"*\" is reserved (any state) and cannot name a {}", what));
    if (name.size() > kMaxName) return invalid(std::format("{} names are limited to {} characters", what, kMaxName));
    if (name.find_first_of("\"\n\r\t") != std::string_view::npos) return invalid(std::format("{} names cannot hold quotes or line breaks", what));
    return {};
}

bool is_numeric(ParamType t) { return t == ParamType::Float || t == ParamType::Int; }

// The controller itself and every layer's machine (copied on write: machines are shared, const).
void each_machine(Controller& c, const std::function<void(Controller&)>& fn) {
    fn(c);
    for (ControllerLayer& l : c.layers) {
        if (!l.machine) continue;
        auto copy = std::make_shared<Controller>(*l.machine);
        fn(*copy);
        l.machine = std::move(copy);
    }
}

std::string unique(std::string_view base, const std::function<bool(std::string_view)>& taken) {
    const std::string b = base.empty() ? std::string("New") : std::string(base);
    if (!taken(b)) return b;
    for (int i = 2;; ++i) {
        std::string n = std::format("{} {}", b, i);
        if (!taken(n)) return n;
    }
}

} // namespace

std::string unique_state_name(const Controller& c, std::string_view base) {
    return unique(base, [&](std::string_view n) { return c.find_state(n) >= 0; });
}

std::string unique_parameter_name(const Controller& c, std::string_view base) {
    return unique(base, [&](std::string_view n) { return c.find_parameter(n) >= 0; });
}

Result<std::int32_t> add_state(Controller& c, std::string_view name, std::string_view clip) {
    if (auto st = check_name(name, "state"); !st) return st.error();
    if (c.find_state(name) >= 0) return invalid(std::format("a state named \"{}\" already exists", name));
    if (c.states.size() >= Controller::kMaxStates) return make_error(ErrorCode::LimitExceeded, "animation controller: too many states");
    ControllerState s;
    s.name = std::string(name);
    s.clip = std::string(clip);
    c.states.push_back(std::move(s));
    if (c.states.size() == 1) c.default_state = 0;
    return static_cast<std::int32_t>(c.states.size() - 1);
}

Status rename_state(Controller& c, std::int32_t state, std::string_view name) {
    if (!valid_state(c, state)) return invalid("no such state");
    if (c.states[static_cast<std::size_t>(state)].name == name) return {};
    if (auto st = check_name(name, "state"); !st) return st;
    if (c.find_state(name) >= 0) return invalid(std::format("a state named \"{}\" already exists", name));
    c.states[static_cast<std::size_t>(state)].name = std::string(name); // transitions refer by index
    return {};
}

Status remove_state(Controller& c, std::int32_t state) {
    if (!valid_state(c, state)) return invalid("no such state");
    if (c.states.size() == 1) return invalid("a controller needs at least one state");
    std::erase_if(c.transitions, [&](const ControllerTransition& t) { return t.from == state || t.to == state; });
    for (ControllerTransition& t : c.transitions) {
        if (t.from > state) --t.from;
        if (t.to > state) --t.to;
    }
    c.states.erase(c.states.begin() + state);
    if (c.default_state == state) c.default_state = 0;
    else if (c.default_state > state) --c.default_state;
    return {};
}

Status set_default_state(Controller& c, std::int32_t state) {
    if (!valid_state(c, state)) return invalid("no such state");
    c.default_state = state;
    return {};
}

Status set_state_motion(Controller& c, std::int32_t state, MotionType motion, std::string_view param_x, std::string_view param_y) {
    if (!valid_state(c, state)) return invalid("no such state");
    ControllerState& s = c.states[static_cast<std::size_t>(state)];
    const auto float_param = [&](std::string_view n) -> Status {
        const std::int32_t p = c.find_parameter(n);
        if (p < 0) return invalid(std::format("blend parameter \"{}\" does not exist", n));
        if (!is_numeric(c.parameters[static_cast<std::size_t>(p)].type))
            return invalid(std::format("blend parameter \"{}\" must be a float or int", n));
        return {};
    };
    if (motion == MotionType::Clip) {
        if (s.motion != MotionType::Clip) s.clip = s.points.empty() ? std::string() : s.points.front().clip;
        s.motion = MotionType::Clip;
        s.points.clear();
        s.param_x.clear();
        s.param_y.clear();
        return {};
    }
    if (auto st = float_param(param_x); !st) return st;
    if (motion == MotionType::Blend2D) {
        if (auto st = float_param(param_y); !st) return st;
    }
    if (s.motion == MotionType::Clip) {
        s.points.clear();
        if (!s.clip.empty()) s.points.push_back({s.clip, {}, 1.0f});
        s.clip.clear();
    }
    s.motion = motion;
    s.param_x = std::string(param_x);
    s.param_y = motion == MotionType::Blend2D ? std::string(param_y) : std::string();
    return {};
}

Status add_blend_point(Controller& c, std::int32_t state, std::string_view clip, math::Vec2 at) {
    if (!valid_state(c, state)) return invalid("no such state");
    ControllerState& s = c.states[static_cast<std::size_t>(state)];
    if (s.motion == MotionType::Clip) return invalid(std::format("state \"{}\" plays one clip, not a blend space", s.name));
    if (clip.empty()) return invalid("a blend point needs a clip");
    if (s.points.size() >= Controller::kMaxPointsPerState) return make_error(ErrorCode::LimitExceeded, "animation controller: too many blend points");
    s.points.push_back({std::string(clip), at, 1.0f});
    if (s.motion == MotionType::Blend1D) // kept sorted by threshold, as the 1D blend requires
        std::stable_sort(s.points.begin(), s.points.end(), [](const BlendPoint& a, const BlendPoint& b) { return a.at.x < b.at.x; });
    return {};
}

Status remove_blend_point(Controller& c, std::int32_t state, std::size_t point) {
    if (!valid_state(c, state)) return invalid("no such state");
    ControllerState& s = c.states[static_cast<std::size_t>(state)];
    if (point >= s.points.size()) return invalid("no such blend point");
    s.points.erase(s.points.begin() + static_cast<std::ptrdiff_t>(point));
    return {};
}

Result<std::int32_t> add_transition(Controller& c, std::int32_t from, std::int32_t to, float duration) {
    if (from != -1 && !valid_state(c, from)) return invalid("no such source state");
    if (!valid_state(c, to)) return invalid("no such destination state");
    if (c.transitions.size() >= Controller::kMaxTransitions) return make_error(ErrorCode::LimitExceeded, "animation controller: too many transitions");
    ControllerTransition t;
    t.from = from;
    t.to = to;
    t.duration = std::max(duration, 0.0f);
    // State transitions start with exit time 1 (play the source state out, then go: Unity's
    // default). Any-state transitions interrupt whatever plays, so they get none and need a
    // condition instead.
    t.exit_time = from < 0 ? -1.0f : 1.0f;
    c.transitions.push_back(std::move(t));
    return static_cast<std::int32_t>(c.transitions.size() - 1);
}

Status remove_transition(Controller& c, std::int32_t transition) {
    if (!valid_transition(c, transition)) return invalid("no such transition");
    c.transitions.erase(c.transitions.begin() + transition);
    return {};
}

Status add_condition(Controller& c, std::int32_t transition, std::int32_t parameter) {
    if (!valid_transition(c, transition)) return invalid("no such transition");
    if (!valid_param(c, parameter)) return invalid("no such parameter");
    ControllerTransition& t = c.transitions[static_cast<std::size_t>(transition)];
    if (t.conditions.size() >= Controller::kMaxConditions) return make_error(ErrorCode::LimitExceeded, "animation controller: too many conditions");
    const ControllerParam& p = c.parameters[static_cast<std::size_t>(parameter)];
    Condition cond;
    cond.parameter = p.name;
    cond.index = parameter;
    cond.op = p.type == ParamType::Trigger ? ConditionOp::Trigger : p.type == ParamType::Bool ? ConditionOp::True : ConditionOp::Greater;
    t.conditions.push_back(std::move(cond));
    return {};
}

Status remove_condition(Controller& c, std::int32_t transition, std::size_t condition) {
    if (!valid_transition(c, transition)) return invalid("no such transition");
    auto& conds = c.transitions[static_cast<std::size_t>(transition)].conditions;
    if (condition >= conds.size()) return invalid("no such condition");
    conds.erase(conds.begin() + static_cast<std::ptrdiff_t>(condition));
    ControllerTransition& t = c.transitions[static_cast<std::size_t>(transition)];
    if (t.conditions.empty() && t.exit_time < 0) t.exit_time = 1.0f; // a transition needs one or the other
    return {};
}

Result<std::int32_t> add_parameter(Controller& c, std::string_view name, ParamType type, float default_value) {
    if (auto st = check_name(name, "parameter"); !st) return st.error();
    if (c.find_parameter(name) >= 0) return invalid(std::format("a parameter named \"{}\" already exists", name));
    if (c.parameters.size() >= Controller::kMaxParameters) return make_error(ErrorCode::LimitExceeded, "animation controller: too many parameters");
    ControllerParam p{std::string(name), type, type == ParamType::Bool || type == ParamType::Trigger ? (default_value != 0 ? 1.0f : 0.0f) : default_value};
    each_machine(c, [&](Controller& m) { m.parameters.push_back(p); });
    return static_cast<std::int32_t>(c.parameters.size() - 1);
}

Status rename_parameter(Controller& c, std::int32_t parameter, std::string_view name) {
    if (!valid_param(c, parameter)) return invalid("no such parameter");
    const std::string old = c.parameters[static_cast<std::size_t>(parameter)].name;
    if (old == name) return {};
    if (auto st = check_name(name, "parameter"); !st) return st;
    if (c.find_parameter(name) >= 0) return invalid(std::format("a parameter named \"{}\" already exists", name));
    const std::string n(name);
    const auto fix = [&](std::string& ref) {
        if (ref == old) ref = n;
    };
    each_machine(c, [&](Controller& m) {
        for (ControllerParam& p : m.parameters) fix(p.name);
        for (ControllerState& s : m.states) {
            fix(s.param_x);
            fix(s.param_y);
            fix(s.speed_parameter);
        }
        for (ControllerTransition& t : m.transitions)
            for (Condition& cond : t.conditions) fix(cond.parameter);
    });
    for (ControllerLayer& l : c.layers) fix(l.weight_parameter);
    return {};
}

Status remove_parameter(Controller& c, std::int32_t parameter) {
    if (!valid_param(c, parameter)) return invalid("no such parameter");
    const std::string name = c.parameters[static_cast<std::size_t>(parameter)].name;
    // Uses a condition-free removal cannot fix: tell the user where it is used.
    std::string used;
    const auto scan = [&](const Controller& m, std::string_view where) {
        for (const ControllerState& s : m.states)
            if (used.empty() && (s.param_x == name || s.param_y == name || s.speed_parameter == name))
                used = std::format("{}state \"{}\"", where, s.name);
    };
    scan(c, "");
    for (const ControllerLayer& l : c.layers) {
        if (used.empty() && l.weight_parameter == name) used = std::format("the weight of layer \"{}\"", l.name);
        if (l.machine) scan(*l.machine, std::format("layer \"{}\" ", l.name));
    }
    if (!used.empty()) return invalid(std::format("parameter \"{}\" is still used by {}", name, used));
    each_machine(c, [&](Controller& m) {
        if (static_cast<std::size_t>(parameter) < m.parameters.size()) m.parameters.erase(m.parameters.begin() + parameter);
        for (ControllerTransition& t : m.transitions) {
            std::erase_if(t.conditions, [&](const Condition& cond) { return cond.parameter == name; });
            if (t.conditions.empty() && t.exit_time < 0) t.exit_time = 1.0f; // a transition needs one or the other
            for (Condition& cond : t.conditions)
                if (cond.index > parameter) --cond.index;
        }
    });
    return {};
}

// ---- layers (ADR-0489) ----

std::string unique_layer_name(const Controller& c, std::string_view base) {
    return unique(base, [&](std::string_view n) { return c.find_layer(n) >= 0; });
}

Result<std::int32_t> add_layer(Controller& c, std::string_view name) {
    if (auto st = check_name(name, "layer"); !st) return st.error();
    if (c.find_layer(name) >= 0) return invalid(std::format("a layer named \"{}\" already exists", name));
    if (c.layers.size() >= Controller::kMaxLayers) return make_error(ErrorCode::LimitExceeded, "animation controller: too many layers");
    auto m = std::make_shared<Controller>();
    m->name = c.name;
    m->parameters = c.parameters;
    ControllerState empty;
    empty.name = "Empty";
    m->states.push_back(std::move(empty));
    ControllerLayer l;
    l.name = std::string(name);
    l.machine = std::move(m);
    c.layers.push_back(std::move(l));
    return static_cast<std::int32_t>(c.layers.size() - 1);
}

Status rename_layer(Controller& c, std::int32_t layer, std::string_view name) {
    if (layer < 0 || static_cast<std::size_t>(layer) >= c.layers.size()) return invalid("no such layer");
    ControllerLayer& l = c.layers[static_cast<std::size_t>(layer)];
    if (l.name == name) return {};
    if (auto st = check_name(name, "layer"); !st) return st;
    if (c.find_layer(name) >= 0) return invalid(std::format("a layer named \"{}\" already exists", name));
    l.name = std::string(name);
    return {};
}

Status remove_layer(Controller& c, std::int32_t layer) {
    if (layer < 0 || static_cast<std::size_t>(layer) >= c.layers.size()) return invalid("no such layer");
    c.layers.erase(c.layers.begin() + layer);
    return {};
}

Status move_layer(Controller& c, std::int32_t layer, std::int32_t to) {
    const auto n = static_cast<std::int32_t>(c.layers.size());
    if (layer < 0 || layer >= n || to < 0 || to >= n) return invalid("no such layer");
    if (layer == to) return {};
    ControllerLayer l = std::move(c.layers[static_cast<std::size_t>(layer)]);
    c.layers.erase(c.layers.begin() + layer);
    c.layers.insert(c.layers.begin() + to, std::move(l));
    return {};
}

MaskMode layer_mask_mode(const ControllerLayer& l, std::string_view node, float* weight) {
    if (std::find(l.mask.begin(), l.mask.end(), node) != l.mask.end()) return MaskMode::Include;
    if (std::find(l.exclude.begin(), l.exclude.end(), node) != l.exclude.end()) return MaskMode::Exclude;
    for (const auto& [n, w] : l.mask_weights)
        if (n == node) {
            if (weight) *weight = w;
            return MaskMode::Weight;
        }
    return MaskMode::None;
}

Status set_layer_mask(Controller& c, std::int32_t layer, std::string_view node, MaskMode mode, float weight) {
    if (layer < 0 || static_cast<std::size_t>(layer) >= c.layers.size()) return invalid("no such layer");
    if (node.empty() || node.size() > 256) return invalid("a mask entry needs a node name");
    ControllerLayer& l = c.layers[static_cast<std::size_t>(layer)];
    std::erase(l.mask, node);
    std::erase(l.exclude, node);
    std::erase_if(l.mask_weights, [&](const auto& e) { return e.first == node; });
    const std::size_t entries = l.mask.size() + l.exclude.size() + l.mask_weights.size();
    if (mode != MaskMode::None && entries >= Controller::kMaxMaskNodes)
        return make_error(ErrorCode::LimitExceeded, "animation controller: too many mask entries");
    switch (mode) {
    case MaskMode::None: break;
    case MaskMode::Include: l.mask.emplace_back(node); break;
    case MaskMode::Exclude: l.exclude.emplace_back(node); break;
    case MaskMode::Weight: l.mask_weights.emplace_back(std::string(node), std::clamp(weight, 0.0f, 1.0f)); break;
    }
    return {};
}

Status edit_machine(Controller& c, std::int32_t layer, const std::function<Status(Controller&)>& fn) {
    if (layer < 0) return fn(c);
    if (static_cast<std::size_t>(layer) >= c.layers.size()) return invalid("no such layer");
    ControllerLayer& l = c.layers[static_cast<std::size_t>(layer)];
    Controller m = l.machine ? *l.machine : Controller{};
    m.parameters = c.parameters; // conditions and blend spaces resolve against the controller's
    if (auto st = fn(m); !st) return st;
    l.machine = std::make_shared<Controller>(std::move(m));
    return {};
}

// ---- graph layout (ADR-0492) ----

math::Vec2 graph_position(const Controller& c, std::int32_t state) {
    if (valid_state(c, state)) {
        if (const auto& g = c.states[static_cast<std::size_t>(state)].graph) return *g;
        // Grid of four columns right of the Any State node, in state order.
        const auto i = static_cast<float>(state);
        const float col = std::fmod(i, 4.0f);
        const float row = std::floor(i / 4.0f);
        return {220.0f + col * 200.0f, 40.0f + row * 100.0f};
    }
    return any_state_position(c);
}

math::Vec2 any_state_position(const Controller& c) { return c.any_state_graph.value_or(math::Vec2{20.0f, 40.0f}); }

Status set_graph_position(Controller& c, std::int32_t state, math::Vec2 at) {
    if (!std::isfinite(at.x) || !std::isfinite(at.y)) return invalid("graph positions must be finite");
    const math::Vec2 p{std::round(std::clamp(at.x, -1e6f, 1e6f)), std::round(std::clamp(at.y, -1e6f, 1e6f))};
    if (state < 0) {
        c.any_state_graph = p;
        return {};
    }
    if (!valid_state(c, state)) return invalid("no such state");
    c.states[static_cast<std::size_t>(state)].graph = p;
    return {};
}

namespace {
Status check_marker(const ControllerMarker& m) {
    if (m.clip.empty()) return invalid("a marker needs a clip");
    if (m.name.empty()) return invalid("a marker needs a name");
    if (m.name.size() > 256) return invalid("marker names are limited to 256 bytes");
    const bool has_at = m.at >= 0, has_time = m.time >= 0;
    if (has_at == has_time) return invalid("a marker needs exactly one of a normalized position or a time");
    if (has_at && !(m.at <= 1)) return invalid("a marker position must be between 0 and 1");
    if (has_time && !std::isfinite(m.time)) return invalid("a marker time must be finite");
    return {};
}
} // namespace

float marker_position(const ControllerMarker& m, float duration) noexcept {
    if (m.at >= 0) return m.at;
    if (duration > 0 && m.time >= 0) return std::min(1.0f, m.time / duration);
    return 0;
}

std::vector<std::size_t> clip_markers(const Controller& c, std::string_view clip) {
    std::vector<std::size_t> r;
    for (std::size_t i = 0; i < c.markers.size(); ++i)
        if (c.markers[i].clip == clip) r.push_back(i);
    std::stable_sort(r.begin(), r.end(), [&](std::size_t a, std::size_t b) {
        const ControllerMarker& x = c.markers[a];
        const ControllerMarker& y = c.markers[b];
        // Time markers sort after normalized ones only when their kinds differ.
        if ((x.at >= 0) != (y.at >= 0)) return x.at >= 0;
        return x.at >= 0 ? x.at < y.at : x.time < y.time;
    });
    return r;
}

std::string unique_marker_name(const Controller& c, std::string_view clip, std::string_view base) {
    return unique(base, [&](std::string_view n) {
        return std::any_of(c.markers.begin(), c.markers.end(), [&](const ControllerMarker& m) { return m.clip == clip && m.name == n; });
    });
}

Result<std::size_t> add_marker(Controller& c, std::string_view clip, std::string_view name, float at) {
    if (c.markers.size() >= Controller::kMaxMarkers) return make_error(ErrorCode::LimitExceeded, "animation controller: too many markers");
    ControllerMarker m;
    m.clip = std::string(clip);
    m.name = std::string(name);
    m.at = std::isfinite(at) ? std::clamp(at, 0.0f, 1.0f) : -1.0f;
    if (auto st = check_marker(m); !st) return st.error();
    c.markers.push_back(std::move(m));
    return c.markers.size() - 1;
}

Status set_marker(Controller& c, std::size_t marker, const ControllerMarker& value) {
    if (marker >= c.markers.size()) return invalid("no such marker");
    ControllerMarker m = value;
    if (m.at >= 0) m.at = std::min(m.at, 1.0f);
    if (auto st = check_marker(m); !st) return st;
    c.markers[marker] = std::move(m);
    return {};
}

Status remove_marker(Controller& c, std::size_t marker) {
    if (marker >= c.markers.size()) return invalid("no such marker");
    c.markers.erase(c.markers.begin() + static_cast<std::ptrdiff_t>(marker));
    return {};
}

StateClipboard copy_states(const Controller& c, const std::vector<std::int32_t>& states) {
    StateClipboard out;
    std::vector<std::int32_t> slot(c.states.size(), -1); // controller index -> clipboard index
    for (const std::int32_t i : states) {
        if (!valid_state(c, i) || slot[static_cast<std::size_t>(i)] >= 0) continue;
        slot[static_cast<std::size_t>(i)] = static_cast<std::int32_t>(out.states.size());
        ControllerState st = c.states[static_cast<std::size_t>(i)];
        st.graph = graph_position(c, i);
        out.states.push_back(std::move(st));
    }
    for (const ControllerTransition& t : c.transitions) {
        if (!valid_state(c, t.from) || !valid_state(c, t.to)) continue; // any-state transitions stay
        const std::int32_t a = slot[static_cast<std::size_t>(t.from)], b = slot[static_cast<std::size_t>(t.to)];
        if (a < 0 || b < 0) continue;
        ControllerTransition copy = t;
        copy.from = a;
        copy.to = b;
        out.transitions.push_back(std::move(copy));
    }
    return out;
}

Result<std::vector<std::int32_t>> paste_states(Controller& c, const StateClipboard& clip, math::Vec2 offset) {
    if (clip.empty()) return invalid("nothing to paste");
    if (c.states.size() + clip.states.size() > Controller::kMaxStates)
        return make_error(ErrorCode::LimitExceeded, "animation controller: too many states");
    if (c.transitions.size() + clip.transitions.size() > Controller::kMaxTransitions)
        return make_error(ErrorCode::LimitExceeded, "animation controller: too many transitions");
    auto need = [&](const std::string& param, std::string_view state) -> Status {
        if (param.empty() || c.find_parameter(param) >= 0) return {};
        return invalid(std::format("state \"{}\" uses parameter \"{}\", which this controller does not have", state, param));
    };
    for (const ControllerState& st : clip.states) {
        for (const std::string* p : {&st.param_x, &st.param_y, &st.speed_parameter})
            if (Status s = need(*p, st.name); !s) return s.error();
    }
    for (const ControllerTransition& t : clip.transitions) {
        if (t.from < 0 || t.to < 0 || static_cast<std::size_t>(t.from) >= clip.states.size() ||
            static_cast<std::size_t>(t.to) >= clip.states.size())
            return invalid("clipboard transition points outside the copied states");
        for (const Condition& cond : t.conditions)
            if (Status s = need(cond.parameter, clip.states[static_cast<std::size_t>(t.from)].name); !s) return s.error();
    }
    Controller next = c;
    const auto base = static_cast<std::int32_t>(next.states.size());
    std::vector<std::int32_t> added;
    for (const ControllerState& st : clip.states) {
        ControllerState copy = st;
        copy.name = unique_state_name(next, st.name);
        const math::Vec2 at = st.graph.value_or(math::Vec2{});
        copy.graph = math::Vec2{std::round(at.x + offset.x), std::round(at.y + offset.y)};
        added.push_back(static_cast<std::int32_t>(next.states.size()));
        next.states.push_back(std::move(copy));
    }
    for (const ControllerTransition& t : clip.transitions) {
        ControllerTransition copy = t;
        copy.from = base + t.from;
        copy.to = base + t.to;
        for (Condition& cond : copy.conditions) cond.index = next.find_parameter(cond.parameter);
        next.transitions.push_back(std::move(copy));
    }
    // A layer machine (edited through edit_machine) may hold empty states that only its layer
    // accepts, so the pasted result is checked only when the machine was a valid controller before.
    if (validate(c).ok()) {
        if (Status st = validate(next); !st) return st.error();
    }
    c = std::move(next);
    return added;
}

Status validate(const Controller& c) {
    auto r = Controller::from_json(c.to_json(), c.name);
    if (!r) return r.error();
    return {};
}

} // namespace gamut::animation
