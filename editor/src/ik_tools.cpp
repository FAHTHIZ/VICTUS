// SPDX-License-Identifier: Apache-2.0
// The Inspector's "IK rig" card and edit-mode IK posing (ADR-0487): one undo step builds a
// humanoid IK rig (hand and foot targets with knee/elbow poles, a head look-at); selecting a
// target poses the character live in the viewport without changing the saved bones, and Keep Pose
// writes the solved pose as one undo step.
#include "gamut/editor/editor.hpp"
#include "gamut/editor/undo.hpp"
#include "widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>

namespace gamut::editor {

namespace tk = ui::tokens;
using namespace scene;

namespace {
void subtree_ids(const Scene& s, Entity e, std::vector<Uuid>& out, int depth) {
    if (depth > 128 || out.size() >= 8192) return;
    out.push_back(s.uuid(e));
    for (const Entity c : s.children(e)) subtree_ids(s, c, out, depth + 1);
}
std::vector<Uuid> subtree_ids(const Scene& s, Entity root) {
    std::vector<Uuid> out;
    if (s.world().alive(root)) subtree_ids(s, root, out, 0);
    return out;
}
// Bones of `root` (its subtree without the IK Rig group) with a Transform.
std::vector<Entity> bones_of(const Scene& s, Entity root) {
    std::vector<Entity> out, todo{root};
    const Entity group = animation::ik_rig_group(s, root);
    while (!todo.empty() && out.size() < 8192) {
        const Entity e = todo.back();
        todo.pop_back();
        if (e == group) continue;
        if (s.world().get<Transform>(e)) out.push_back(e);
        for (const Entity c : s.children(e)) todo.push_back(c);
    }
    return out;
}
} // namespace

animation::IkRigReport Editor::add_ik_rig(Entity root, const animation::IkRigOptions& options) {
    Scene& s = active_scene();
    if (!s.world().alive(root)) return {};
    end_ik_posing();
    const std::vector<Uuid> ids_before = subtree_ids(s, root);
    auto before = capture(s, ids_before);
    const animation::IkRigReport r = animation::make_humanoid_ik_rig(s, root, options);
    if (r.constraints == 0) {
        notify(r.skipped > 0 ? "Every hand, foot and head here already has an IK constraint."
                             : "No limbs found: the IK rig needs bones named like Hand.L, Foot.R or Head with two bones above each.",
               true);
        return r;
    }
    // Entities the rig created: absent before, so undo removes them (parents first).
    std::vector<EntityState> created;
    for (const Uuid& id : subtree_ids(s, root))
        if (std::find(ids_before.begin(), ids_before.end(), id) == ids_before.end()) created.push_back({id, std::nullopt});
    before.insert(before.end(), std::make_move_iterator(created.begin()), std::make_move_iterator(created.end()));
    record_edit("Add IK Rig", std::move(before));
    notify(std::format("IK rig added: {} limbs. Select an IK target and move it to pose the character.", r.constraints));
    return r;
}

std::size_t Editor::remove_ik_rig(Entity root) {
    Scene& s = active_scene();
    if (animation::ik_rig_group(s, root).is_null()) return 0;
    end_ik_posing();
    auto before = capture(s, subtree_ids(s, root));
    const std::size_t removed = animation::remove_ik_rig(s, root);
    record_edit("Remove IK Rig", std::move(before));
    return removed;
}

bool Editor::has_ik_rig(Entity root) { return scene_ && !animation::ik_rig_group(active_scene(), root).is_null(); }

void Editor::set_ik_posing_enabled(bool on) {
    ik_posing_enabled_ = on;
    if (!on) end_ik_posing();
}

Entity Editor::ik_posing_root() { return scene_ && ik_pose_root_ != Uuid{} ? edit_scene().find(ik_pose_root_) : Entity{}; }

void Editor::end_ik_posing(bool restore) {
    if (ik_pose_root_ == Uuid{} || !scene_) {
        ik_pose_root_ = {};
        ik_pose_backup_.clear();
        return;
    }
    if (restore) {
        Scene& s = edit_scene();
        for (const auto& [id, t] : ik_pose_backup_)
            if (auto* tr = s.find(id).is_null() ? nullptr : s.world().get<Transform>(s.find(id))) {
                tr->rotation = t.rotation;
                tr->position = t.position; // FullBodyIK moves the hips (ADR-0975)
            }
        s.update_transforms();
    }
    ik_pose_root_ = {};
    ik_pose_backup_.clear();
}

bool Editor::keep_ik_pose() {
    const Entity root = ik_posing_root();
    if (root.is_null()) return false;
    Scene& s = edit_scene();
    std::vector<Uuid> ids;
    std::vector<Transform> solved;
    for (const auto& [id, t] : ik_pose_backup_) {
        const Entity e = s.find(id);
        if (e.is_null()) continue;
        ids.push_back(id);
        solved.push_back(*s.world().get<Transform>(e));
    }
    end_ik_posing(true); // the authored pose, as the undo "before"
    auto before = capture(s, ids);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        auto* t = s.world().get<Transform>(s.find(ids[i]));
        t->rotation = solved[i].rotation;
        t->position = solved[i].position;
    }
    s.update_transforms();
    record_edit("Keep IK Pose", std::move(before));
    // Posing resumes from the kept pose next frame (the backup is taken again).
    return true;
}

void Editor::update_ik_posing() {
    if (!scene_ || play_scene_ || play_state_ != PlayState::Editing || !ik_posing_enabled_ || animation_previewing()) {
        end_ik_posing();
        return;
    }
    Scene& s = edit_scene();
    // The character to pose: the selection is inside its IK Rig group, or is the character itself.
    Entity want;
    if (!selection_.empty()) {
        const Entity sel = s.find(selection_.front());
        for (Entity e = sel; !e.is_null(); e = s.parent(e)) {
            if (!animation::ik_rig_group(s, e).is_null() && (e == sel || s.is_descendant(sel, animation::ik_rig_group(s, e)))) {
                want = e;
                break;
            }
        }
    }
    const Uuid want_id = want.is_null() ? Uuid{} : s.uuid(want);
    if (want_id != ik_pose_root_) {
        end_ik_posing();
        if (want.is_null()) return;
        ik_pose_root_ = want_id;
        for (const Entity b : bones_of(s, want)) ik_pose_backup_.emplace_back(s.uuid(b), *s.world().get<Transform>(b));
    }
    // Solve only this character's constraints: the others are switched off for the call.
    std::vector<animation::IkConstraintComponent*> paused;
    s.world().each<animation::IkConstraintComponent>([&](Entity e, animation::IkConstraintComponent& c) {
        if (c.enabled && e != want && !s.is_descendant(e, want)) {
            c.enabled = false;
            paused.push_back(&c);
        }
    });
    // Solve from the authored pose every frame (bones keep it until the solve), so moving a target
    // back returns the limb exactly and weights below 1 blend against the authored pose.
    for (const auto& [id, t] : ik_pose_backup_)
        if (const Entity e = s.find(id); !e.is_null()) {
            auto* tr = s.world().get<Transform>(e);
            tr->rotation = t.rotation;
            tr->position = t.position;
        }
    s.update_transforms();
    (void)animation::apply_ik(s);
    for (auto* c : paused) c->enabled = true;
    s.update_transforms();
}

void Editor::draw_ik_rig_section(Entity e) {
    Scene& s = active_scene();
    const bool rig = !animation::ik_rig_group(s, e).is_null();
    if (!rig && !can_make_ragdoll(e)) return; // same "looks like a humanoid" test (a hips/pelvis bone)
    ImGui::PushID("##ik_rig_card");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, tk::kSurfaceRaised);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, tk::kRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(tk::kSpace4, tk::kSpace3));
    ImGui::BeginChild("##ikrig", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    kit::icon(kit::Icon::Animation, tk::kAccent);
    ImGui::SameLine();
    ImGui::PushFont(kit::bold_font(), 0.0f);
    ImGui::TextUnformatted("IK rig");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    if (!rig) {
        ImGui::TextColored(tk::kTextMuted, "Pose hands, feet and the head by moving targets: reach for a door handle, "
                                           "plant a foot on a ledge, look at a speaker.");
        ImGui::PopTextWrapPos();
        if (kit::icon_text_button("Add IK Rig", kit::Icon::Plus, true, true, ImVec2(-1, 0))) (void)add_ik_rig(e);
        kit::tooltip("Adds a target for each hand and foot, a pole for each elbow and knee, and a look-at target "
                     "for the head, under an \"IK Rig\" child. Undo removes it again.");
    } else {
        const Entity group = animation::ik_rig_group(s, e);
        std::size_t targets = 0;
        for (const Entity c : s.children(group)) targets += s.world().get<Name>(c) != nullptr;
        ImGui::SameLine();
        kit::pill(std::format("{} targets", targets), ui::Tone::Success);
        const bool posing = ik_posing_root() == e;
        ImGui::TextColored(tk::kInfo, posing ? "Posing: move a target or pole in the viewport."
                                             : "Select a target under IK Rig to pose the character.");
        ImGui::PopTextWrapPos();
        for (const Entity c : s.children(group))
            if (const auto* n = s.world().get<Name>(c)) {
                if (ImGui::Selectable(n->value.c_str(), is_selected(c))) select(c);
            }
        bool live = ik_posing_enabled_;
        if (ImGui::Checkbox("Pose live in edit mode", &live)) set_ik_posing_enabled(live);
        kit::tooltip("Solve IK in the viewport while a target is selected. The saved pose is unchanged until Keep Pose.");
        if (posing) {
            if (kit::icon_text_button("Keep Pose", kit::Icon::Check)) (void)keep_ik_pose();
            kit::tooltip("Writes the solved pose into the bones (one undo step), e.g. to key it in the sequencer.");
            ImGui::SameLine();
        }
        if (kit::icon_text_button("Remove", kit::Icon::Close)) (void)remove_ik_rig(e);
        kit::tooltip("Removes the rig's targets and the IK constraints that use them.");
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::PopID();
    ImGui::Spacing();
}

} // namespace gamut::editor
