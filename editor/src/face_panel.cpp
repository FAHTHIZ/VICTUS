// SPDX-License-Identifier: Apache-2.0
// Face panel (ADR-0569): a character's face in one place. Emotion buttons and mixes
// (animation::ExpressionComponent, ADR-0364), reactions, eye gaze and blinking (EyesComponent,
// ADR-0362) and typed lip-sync lines (LipSyncComponent, ADR-0349), previewed live while
// editing through the Animation preview, with what the face is doing now.
#include "victus/editor/editor.hpp"
#include "widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace victus::editor {

namespace tk = ui::tokens;
using namespace scene;

namespace {

bool has_face_part(const ecs::World& w, Entity e) {
    return w.get<animation::ExpressionComponent>(e) || w.get<animation::EyesComponent>(e) || w.get<animation::LipSyncComponent>(e);
}

std::string name_of(const Scene& s, Entity e) {
    const auto* n = s.world().get<Name>(e);
    return n ? n->value : std::string("Object");
}

std::string pretty(std::string_view v) {
    std::string out(v);
    if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

} // namespace

std::string face_emotion_mix(std::string_view a, std::string_view b, float mix) {
    const float m = std::isfinite(mix) ? std::clamp(mix, 0.0f, 1.0f) : 0.0f;
    if (b.empty() || m <= 0.0f || a == b) return std::string(a);
    if (m >= 1.0f) return std::string(b);
    return std::format("{} {:.2f}, {} {:.2f}", a, 1.0f - m, b, m);
}

Entity Editor::face_root(Entity e) {
    Scene& s = active_scene();
    auto& w = s.world();
    if (!w.alive(e)) return {};
    Entity animator{};
    for (Entity cur = e; !cur.is_null() && w.alive(cur); cur = s.parent(cur)) {
        if (has_face_part(w, cur)) return cur;
        if (animator.is_null() && w.get<animation::AnimatorComponent>(cur)) animator = cur;
    }
    return animator.is_null() ? e : animator;
}

Entity Editor::add_face(Entity e) {
    Scene& s = active_scene();
    const Entity root = face_root(e);
    if (root.is_null()) return {};
    auto& w = s.world();
    if (w.get<animation::ExpressionComponent>(root) && w.get<animation::EyesComponent>(root) && w.get<animation::LipSyncComponent>(root))
        return root;
    auto before = capture(s, {s.uuid(root)});
    if (!w.get<animation::ExpressionComponent>(root)) w.add<animation::ExpressionComponent>(root);
    if (!w.get<animation::EyesComponent>(root)) w.add<animation::EyesComponent>(root);
    if (!w.get<animation::LipSyncComponent>(root)) w.add<animation::LipSyncComponent>(root);
    record_edit("Bring Face to Life", std::move(before));
    return root;
}

bool Editor::set_face_emotion(Entity root, std::string emotion, float intensity) {
    Scene& s = active_scene();
    auto* x = s.world().alive(root) ? s.world().get<animation::ExpressionComponent>(root) : nullptr;
    if (!x) return false;
    if (play_state_ != PlayState::Editing) return animation::set_emotion(s, root, emotion, intensity);
    const float in = intensity >= 0.0f && std::isfinite(intensity) ? std::clamp(intensity, 0.0f, 2.0f) : x->intensity;
    if (x->emotion == emotion && x->intensity == in) return true;
    auto before = capture(s, {s.uuid(root)});
    x->emotion = emotion;
    x->intensity = in;
    record_edit(std::format("Emotion: {}", emotion), std::move(before));
    return true;
}

bool Editor::face_previewing() noexcept {
    if (!face_preview_) return false;
    const Entity t = animation_preview_target();
    return !t.is_null() && edit_scene().uuid(t) == face_preview_->root;
}

bool Editor::begin_face_preview(Entity root) {
    end_face_preview();
    if (play_state_ != PlayState::Editing) return false;
    Scene& s = edit_scene();
    if (!s.world().alive(root)) return false;
    FacePreview p;
    p.root = s.uuid(root);
    if (const auto* l = s.world().get<animation::LipSyncComponent>(root)) {
        p.lipsync = *l;
        p.had_lipsync = true;
    }
    if (!begin_animation_preview(root)) return false;
    face_preview_ = std::move(p);
    return true;
}

void Editor::end_face_preview() {
    if (!face_preview_) return;
    const FacePreview p = std::move(*face_preview_);
    face_preview_.reset();
    Scene& s = edit_scene();
    const Entity root = s.find(p.root);
    const Entity t = animation_preview_target();
    if (!t.is_null() && s.uuid(t) == p.root) end_animation_preview();
    if (root.is_null()) return;
    auto& w = s.world();
    // Lines said during the preview are not part of the scene.
    if (p.had_lipsync) {
        if (auto* l = w.get<animation::LipSyncComponent>(root)) *l = *p.lipsync;
    } else if (w.get<animation::LipSyncComponent>(root)) {
        w.remove<animation::LipSyncComponent>(root);
    }
}

bool Editor::face_react(Entity root, std::string_view reaction) {
    if (play_state_ == PlayState::Editing && !face_previewing()) return false;
    return animation::react(active_scene(), root, reaction);
}

bool Editor::face_say(Entity root, std::string_view line) {
    if (play_state_ == PlayState::Editing && !face_previewing()) return false;
    Scene& s = active_scene();
    if (!s.world().alive(root)) return false;
    return animation::speak(s, root, line);
}

void Editor::draw_face_panel() {
    // A preview ended elsewhere (Animation panel, Play, a deleted character) still restores.
    if (face_preview_ && !face_previewing()) end_face_preview();
    if (!show_face_) {
        if (face_preview_) end_face_preview();
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(400, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title(Panel::Face), &show_face_)) {
        ImGui::End();
        return;
    }
    Scene& s = active_scene();
    auto& w = s.world();
    const Entity sel = selected();
    if (sel.is_null() || !w.alive(sel)) {
        (void)kit::empty_state(kit::Icon::Search, "Select a character",
                               "Pick a character to set its emotion, make it react, choose what it looks at and make it speak a line.");
        ImGui::End();
        return;
    }
    const Entity root = face_root(sel);
    auto* x = w.get<animation::ExpressionComponent>(root);
    auto* eyes = w.get<animation::EyesComponent>(root);
    auto* lips = w.get<animation::LipSyncComponent>(root);
    const bool live = play_state_ != PlayState::Editing || face_previewing();
    ImGui::PushTextWrapPos(0);
    if (!x || !eyes || !lips) {
        ImGui::TextColored(tk::kTextMuted, "%s", (!x && !eyes && !lips)
                                                     ? std::format("{} has no face controls yet.", name_of(s, root)).c_str()
                                                     : std::format("{} is missing some face controls.", name_of(s, root)).c_str());
        ImGui::PopTextWrapPos();
        if (kit::icon_text_button("Bring Face to Life", kit::Icon::Plus, true, true, ImVec2(-1, 0))) (void)add_face(root);
        kit::tooltip("Adds Expression (emotions), Eyes (blinks and gaze) and LipSync (speech) to the character in one undo step");
        if (!x && !eyes && !lips) {
            ImGui::End();
            return;
        }
        ImGui::PushTextWrapPos(0);
    }
    ImGui::TextColored(tk::kInfo, "Face of \"%s\"", name_of(s, root).c_str());
    ImGui::PopTextWrapPos();

    // Live preview while editing.
    if (play_state_ == PlayState::Editing) {
        const bool can = w.get<animation::AnimatorComponent>(root) != nullptr;
        bool prev = face_previewing();
        ImGui::BeginDisabled(!can);
        if (kit::toggle("Preview face", &prev)) {
            if (prev) (void)begin_face_preview(root);
            else end_face_preview();
        }
        ImGui::EndDisabled();
        if (!can) kit::tooltip("Needs an Animator on the character (MIMIC and starter characters have one)");
        else kit::tooltip("Runs the face live while editing: emotions, blinks, glances and lines. Nothing it does is saved.");
    }

    // Emotion.
    if (x) {
        kit::section_label("Emotion");
        const auto mix = animation::parse_emotion(x->emotion);
        const std::string main = mix.empty() ? std::string("neutral") : mix.front().name;
        const auto& names = animation::emotion_names();
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (i % 4 != 0) ImGui::SameLine(static_cast<float>(i % 4) * 92.0f + ImGui::GetStyle().WindowPadding.x);
            const bool on = names[i] == main;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, tk::kAccent);
            if (ImGui::Button(pretty(names[i]).c_str(), ImVec2(88, 0)))
                (void)set_face_emotion(root, face_emotion_mix(names[i], face_mix_with_, face_mix_));
            if (on) ImGui::PopStyleColor();
        }
        kit::begin_props();
        if (ImGui::BeginCombo(kit::prop("Mix with"), face_mix_with_.empty() ? "Nothing" : pretty(face_mix_with_).c_str())) {
            if (ImGui::Selectable("Nothing", face_mix_with_.empty())) {
                face_mix_with_.clear();
                (void)set_face_emotion(root, main);
            }
            for (const std::string_view n : names)
                if (n != main && ImGui::Selectable(pretty(n).c_str(), face_mix_with_ == n)) {
                    face_mix_with_ = std::string(n);
                    if (face_mix_ <= 0.0f) face_mix_ = 0.3f;
                    (void)set_face_emotion(root, face_emotion_mix(main, face_mix_with_, face_mix_));
                }
            ImGui::EndCombo();
        }
        if (!face_mix_with_.empty()) {
            if (ImGui::SliderFloat(kit::prop("Mix amount"), &face_mix_, 0.0f, 1.0f, "%.2f") && play_state_ != PlayState::Editing)
                (void)set_face_emotion(root, face_emotion_mix(main, face_mix_with_, face_mix_));
            if (ImGui::IsItemDeactivatedAfterEdit()) (void)set_face_emotion(root, face_emotion_mix(main, face_mix_with_, face_mix_));
        }
        animation::ExpressionComponent c = *x;
        const auto track = [&](bool changed, const char* label) {
            if (ImGui::IsItemActivated() && face_drag_before_.empty()) face_drag_before_ = capture(s, {s.uuid(root)});
            if (changed) *x = c;
            if (ImGui::IsItemDeactivatedAfterEdit() && !face_drag_before_.empty()) {
                record_edit(label, std::move(face_drag_before_));
                face_drag_before_.clear();
            } else if (ImGui::IsItemDeactivated()) {
                face_drag_before_.clear();
            }
        };
        track(ImGui::SliderFloat(kit::prop("Intensity"), &c.intensity, 0.0f, 2.0f, "%.2f"), "Emotion Intensity");
        track(ImGui::SliderFloat(kit::prop("Change time"), &c.blend_time, 0.0f, 2.0f, "%.2f s"), "Emotion Change Time");
        track(ImGui::SliderFloat(kit::prop("Asymmetry"), &c.asymmetry, 0.0f, 1.0f, "%.2f"), "Face Asymmetry");
        kit::end_props();
        bool idle = c.idle_motion;
        if (ImGui::Checkbox("Breathing and micro expressions", &idle)) {
            auto before = capture(s, {s.uuid(root)});
            x->idle_motion = idle;
            record_edit(idle ? "Idle Face Motion On" : "Idle Face Motion Off", std::move(before));
        }
        ImGui::TextDisabled("Text: %s", x->emotion.c_str());

        kit::section_label("Reactions");
        ImGui::BeginDisabled(!live);
        const auto& reactions = animation::reaction_names();
        for (std::size_t i = 0; i < reactions.size(); ++i) {
            if (i % 5 != 0) ImGui::SameLine();
            if (ImGui::SmallButton(pretty(reactions[i]).c_str())) (void)face_react(root, reactions[i]);
        }
        ImGui::EndDisabled();
        if (!live) ImGui::TextDisabled("Turn on Preview face (or Play) to try reactions.");
    }

    // Eyes.
    if (eyes) {
        kit::section_label("Eyes");
        animation::EyesComponent c = *eyes;
        const Entity target = c.target.is_nil() ? Entity{} : s.find(c.target);
        const std::string current = target.is_null() ? std::string("Nobody (natural glances)") : name_of(s, target);
        kit::begin_props();
        if (ImGui::BeginCombo(kit::prop("Look at"), current.c_str())) {
            const auto set_target = [&](Uuid id, const char* label) {
                auto before = capture(s, {s.uuid(root)});
                eyes->target = id;
                record_edit(label, std::move(before));
                if (live) (void)animation::look_at(s, root, id);
            };
            if (ImGui::Selectable("Nobody (natural glances)", target.is_null())) set_target(Uuid{}, "Look at Nobody");
            int shown = 0;
            w.each<Name>([&](Entity e, const Name& n) {
                if (e == root || shown >= 64) return;
                const bool interesting = w.get<animation::AnimatorComponent>(e) || w.get<CameraComponent>(e) || s.parent(e).is_null();
                if (!interesting) return;
                ++shown;
                ImGui::PushID(static_cast<int>(e.index));
                if (ImGui::Selectable(n.value.c_str(), e == target)) set_target(s.uuid(e), "Look at Target");
                ImGui::PopID();
            });
            ImGui::EndCombo();
        }
        const auto track = [&](bool changed, const char* label) {
            if (ImGui::IsItemActivated() && face_drag_before_.empty()) face_drag_before_ = capture(s, {s.uuid(root)});
            if (changed) *eyes = c;
            if (ImGui::IsItemDeactivatedAfterEdit() && !face_drag_before_.empty()) {
                record_edit(label, std::move(face_drag_before_));
                face_drag_before_.clear();
            } else if (ImGui::IsItemDeactivated()) {
                face_drag_before_.clear();
            }
        };
        track(ImGui::InputText(kit::prop("Or nearest with tag"), &c.attend_tag), "Eyes Attend Tag");
        track(ImGui::SliderFloat(kit::prop("Blinks per minute"), &c.blink_rate, 0.0f, 60.0f, "%.0f"), "Blink Rate");
        track(ImGui::SliderFloat(kit::prop("Glance range"), &c.wander, 0.0f, 40.0f, "%.0f deg"), "Eyes Glance Range");
        track(ImGui::SliderFloat(kit::prop("Head follows"), &c.head_follow, 0.0f, 1.0f, "%.2f"), "Head Follow");
        track(ImGui::SliderFloat(kit::prop("Looks away"), &c.gaze_aversion, 0.0f, 1.0f, "%.2f"), "Gaze Aversion");
        kit::tooltip("Share of time the eyes leave the target while listening; people hold mutual gaze about 70-75%");
        kit::end_props();
        ImGui::BeginDisabled(!live);
        if (ImGui::SmallButton("Blink now")) (void)animation::blink_now(s, root);
        ImGui::EndDisabled();
    }

    // Speech.
    if (lips) {
        kit::section_label("Speech");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##face_line", "Type a line to say", &face_line_);
        ImGui::BeginDisabled(!live || face_line_.empty());
        if (kit::icon_text_button("Say it", kit::Icon::Play, true)) (void)face_say(root, face_line_);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!live);
        if (kit::icon_text_button("Stop", kit::Icon::Stop)) animation::stop_speaking(s, root);
        ImGui::EndDisabled();
        if (!live) ImGui::TextDisabled("Turn on Preview face (or Play) to hear the mouth move. Scripts: entity:speak(\"...\")");
    }

    // What the face is doing now.
    if (live) {
        kit::section_label("Now");
        const auto xs = animation::expression_status(s, root);
        const auto es = animation::eyes_status(s, root);
        const auto ls = animation::lipsync_status(s, root);
        if (xs.active)
            ImGui::Text("Feeling %s (%.0f%%)%s%s", xs.dominant.c_str(), xs.settle * 100.0f, xs.reaction.empty() ? "" : ", reacting: ",
                        xs.reaction.c_str());
        if (es.active)
            ImGui::Text("Eyes %s, %u blinks, %u glances%s", es.blink > 0.5f ? "closed" : "open", es.blinks, es.saccades,
                        es.averted ? ", looking away" : "");
        if (ls.valid && ls.playing) ImGui::Text("Speaking %.1f / %.1f s: %s", ls.time, ls.duration, ls.phonemes.c_str());
        const std::uint32_t meshes = std::max(xs.meshes, ls.meshes);
        if (meshes == 0) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(tk::kWarning, "No face blend shapes found under this character, so only the head and eyes can move. "
                                             "MIMIC and starter characters have ARKit face shapes.");
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::End();
}

} // namespace victus::editor
