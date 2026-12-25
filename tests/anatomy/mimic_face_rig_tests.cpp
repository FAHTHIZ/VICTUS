// SPDX-License-Identifier: Apache-2.0
// MIMIC face rig contract (M4, ADR-0730): the engine's face layers (Expression, Eyes, LipSync,
// ADR-0362..0364) drive a generated MIMIC body through its exported morph target names and joints,
// with no MIMIC-specific code in the layers. The rig here is built from the body itself: its 60
// joints become scene nodes and its expression names (the GLB `targetNames`) the face mesh's targets.
#include "gamut/anatomy/anatomy.hpp"
#include "gamut/anatomy/mimic.hpp"
#include "gamut/animation/animation.hpp"
#include "gamut/animation/expression.hpp"
#include "gamut/animation/eyes.hpp"
#include "gamut/animation/lipsync.hpp"
#include "gamut/scene/scene.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace gamut;
using namespace gamut::animation;
using scene::Entity;
using scene::Scene;

namespace {

const anatomy::Body& mean_body() {
    static const anatomy::Body body = anatomy::mimic::generate(anatomy::mimic::Params{});
    return body;
}

// The morph target names write_glb gives the skin: the non-empty expression shapes, in order.
std::vector<std::string> exported_targets(const anatomy::Body& body) {
    std::vector<std::string> names;
    for (const anatomy::Expression& e : anatomy::expressions(body))
        if (!e.indices.empty()) names.emplace_back(e.name);
    return names;
}

struct MimicRig {
    Scene scene;
    Entity character, skin;
    std::vector<Entity> joints;
    std::vector<std::string> names;
    Uuid model = Uuid::generate();
    AnimationSystem system;

    MimicRig() {
        const anatomy::Body& body = mean_body();
        names = exported_targets(body);
        auto set = std::make_shared<AnimationSet>();
        set->nodes.push_back({.name = "Skin", .parent = -1, .rest = {}});
        set->mesh_morphs.push_back({.names = names, .defaults = std::vector<float>(names.size(), 0.0f)});
        system.add_set(model, set);
        character = scene.create("Character");
        for (const anatomy::Joint& j : body.joints) {
            const Entity parent = j.parent < 0 ? character : joints[static_cast<std::size_t>(j.parent)];
            const Entity e = scene.create(j.name, parent);
            auto* t = scene.world().get<scene::Transform>(e);
            t->position = j.translation;
            t->rotation = j.rotation;
            joints.push_back(e);
        }
        skin = scene.create("Skin", character);
        scene.world().add<scene::MeshRendererComponent>(skin).mesh_asset = model;
    }
    Entity joint(std::string_view n) const {
        const auto& js = mean_body().joints;
        for (std::size_t i = 0; i < js.size(); ++i)
            if (js[i].name == n) return joints[i];
        return {};
    }
    float w(std::string_view n) { return system.morph_weight(scene, skin, n).value_or(-1.0f); }
    // Runs `seconds` at 60 Hz and returns the peak weight of every target.
    std::map<std::string, float> run(float seconds) {
        std::map<std::string, float> peak;
        for (const auto& n : names) peak[n] = 0.0f;
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) {
            system.update(scene, 1.0f / 60.0f);
            for (const auto& n : names) peak[n] = std::max(peak[n], w(n));
        }
        return peak;
    }
};

} // namespace

TEST_CASE("MIMIC face rig: the body exports the ARKit names and joints the face layers look for (ADR-0730)") {
    const anatomy::Body& body = mean_body();
    const std::vector<std::string> names = exported_targets(body);
    // All 52 ARKit shapes are non-empty on MIMIC, so all 52 are exported.
    CHECK(names.size() == anatomy::expression_names().size());
    for (const char* n : {"eyeBlinkLeft", "eyeBlinkRight", "eyeWideLeft", "jawOpen", "mouthClose", "mouthFunnel",
                          "mouthPucker", "mouthSmileLeft", "mouthStretchRight", "mouthPressLeft", "mouthUpperUpLeft",
                          "mouthLowerDownRight", "mouthRollLower", "mouthRollUpper", "tongueOut", "mouthLeft",
                          "mouthRight", "eyeLookUpLeft", "cheekSquintLeft", "browDownRight", "noseSneerLeft"})
        CHECK_MESSAGE(std::find(names.begin(), names.end(), n) != names.end(), std::string(n));
    MimicRig r;
    for (const char* j : {"Head", "Neck", "Jaw", "Eye.L", "Eye.R"}) CHECK_MESSAGE(r.joint(j) != Entity{}, std::string(j));
}

TEST_CASE("MIMIC face rig: Expression drives the MIMIC face by name (ADR-0730)") {
    register_components();
    MimicRig r;
    auto& c = r.scene.world().add<ExpressionComponent>(r.character);
    c.idle_motion = false;
    c.asymmetry = 0;
    c.emotion = "happy";
    auto peak = r.run(1.5f);
    CHECK(peak["mouthSmileLeft"] > 0.4f);
    CHECK(peak["mouthSmileRight"] > 0.4f);
    CHECK(peak["cheekSquintLeft"] > 0.2f);
    CHECK(peak["eyeSquintRight"] > 0.05f);
    // Nothing on the lids or the tongue.
    CHECK(peak["eyeBlinkLeft"] == doctest::Approx(0.0f));
    CHECK(peak["tongueOut"] == doctest::Approx(0.0f));
    REQUIRE(set_emotion(r.scene, r.character, "angry"));
    peak = r.run(1.5f);
    CHECK(peak["browDownLeft"] > 0.4f);
    CHECK(peak["noseSneerLeft"] > 0.1f);
    CHECK(peak["mouthPressRight"] > 0.2f);
    REQUIRE(set_emotion(r.scene, r.character, "surprised"));
    peak = r.run(1.5f);
    CHECK(peak["eyeWideLeft"] > 0.3f);
    CHECK(peak["browInnerUp"] > 0.3f);
    CHECK(peak["jawOpen"] > 0.15f);
}

TEST_CASE("MIMIC face rig: Eyes blink the MIMIC lids and turn its eye joints (ADR-0730)") {
    register_components();
    MimicRig r;
    auto& e = r.scene.world().add<EyesComponent>(r.character);
    e.wander = 0;
    e.micro_saccades = false;
    e.blink = true;
    e.gaze_aversion = 0; // hold the gaze for the aim check (ADR-0408)
    // Full blinks from a fixed seed: the default seed comes from the entity's random UUID and
    // 15 % of blinks close only part way, so a run could peak at 0.47 and fail.
    e.partial_blinks = 0;
    e.seed = 7;
    const auto peak = r.run(8.0f);
    CHECK(peak.at("eyeBlinkLeft") > 0.8f);
    CHECK(peak.at("eyeBlinkRight") > 0.8f);
    // A target to the character's left turns both eye joints.
    const Entity target = r.scene.create("Target");
    math::Vec3 head{};
    for (const auto& j : mean_body().joints)
        if (j.name == "Eye.L") head = j.world_position;
    r.scene.world().get<scene::Transform>(target)->position = head + math::Vec3{0.6f, 0.0f, 1.0f};
    // Creating an entity can move component storage: fetch the component again.
    auto& eyes = *r.scene.world().get<EyesComponent>(r.character);
    eyes.target = r.scene.uuid(target);
    eyes.blink = false;
    r.run(2.0f);
    const EyesStatus st = eyes_status(r.scene, r.character);
    CHECK(st.active);
    CHECK(st.yaw > 5.0f); // to the character's left
    const math::Vec3 aim = r.scene.world().get<scene::Transform>(target)->position;
    for (const char* n : {"Eye.L", "Eye.R"}) {
        const anatomy::Joint* j = nullptr;
        for (const auto& jj : mean_body().joints)
            if (jj.name == n) j = &jj;
        REQUIRE(j);
        math::Vec3 t, sc;
        math::Quat now;
        math::decompose(r.scene.world_matrix(r.joint(n)), t, now, sc);
        // The eye's forward: the rest forward (+Z, the character's facing) carried by its turn.
        const math::Vec3 fwd = math::normalize((now * j->world_rotation.conjugate()).rotate(math::Vec3{0, 0, 1}));
        const math::Vec3 dir = math::normalize(aim - t);
        const float deg = std::acos(std::clamp(math::dot(fwd, dir), -1.0f, 1.0f)) * 180.0f / 3.14159265f;
        CHECK_MESSAGE(deg < 6.0f, std::string(n));
    }
}

TEST_CASE("MIMIC face rig: LipSync drives every ARKit mouth shape it knows on MIMIC (ADR-0730)") {
    register_components();
    MimicRig r;
    REQUIRE(speak(r.scene, r.character, "Mama, you do see this. Please wait for the fish, then the elephant."));
    // MIMIC's jawOpen shape already lowers the jaw, teeth and tongue (ADR-0612); the contract is
    // to switch LipSync's jaw bone off so the jaw does not open twice.
    r.scene.world().get<LipSyncComponent>(r.character)->jaw_bone.clear();
    const auto peak = r.run(6.0f);
    for (const char* n : {"jawOpen", "mouthClose", "mouthFunnel", "mouthPucker", "mouthRollLower", "mouthRollUpper",
                          "mouthSmileLeft", "mouthSmileRight", "mouthStretchLeft", "mouthStretchRight",
                          "mouthUpperUpLeft", "mouthUpperUpRight", "mouthLowerDownLeft", "mouthLowerDownRight",
                          "mouthPressLeft", "mouthPressRight", "tongueOut"})
        CHECK_MESSAGE(peak.at(n) > 0.05f, std::string(n));
    // Lids and brows are not lip sync's.
    CHECK(peak.at("eyeBlinkLeft") == doctest::Approx(0.0f));
    CHECK(peak.at("browInnerUp") == doctest::Approx(0.0f));
    // The jaw joint stayed at rest.
    const auto* jt = r.scene.world().get<scene::Transform>(r.joint("Jaw"));
    REQUIRE(jt);
    for (const auto& j : mean_body().joints)
        if (j.name == "Jaw") CHECK(std::abs(jt->rotation.w - j.rotation.w) < 1e-6f);
}

TEST_CASE("MIMIC face rig: jawOpen alone opens the mouth, so the jaw bone is not needed (ADR-0730)") {
    const anatomy::Body& body = mean_body();
    const auto shapes = anatomy::expressions(body);
    const auto names = anatomy::expression_names();
    const auto jaw = static_cast<std::size_t>(std::find(names.begin(), names.end(), "jawOpen") - names.begin());
    REQUIRE(jaw < shapes.size());
    // The lowest point of the lower teeth moves down by about the incisor drop at full weight.
    std::vector<float> wts(names.size(), 0.0f);
    wts[jaw] = 1.0f;
    std::vector<math::Vec3> p, n;
    anatomy::apply_expressions(body, shapes, wts, p, n);
    float drop = 0.0f;
    for (const anatomy::BodyPart& part : body.parts) {
        if (part.name != "teeth_lower") continue;
        for (std::uint32_t k = part.first_index; k < part.first_index + part.index_count; ++k) {
            const std::uint32_t v = body.indices[k];
            drop = std::max(drop, body.positions[v].y - p[v].y);
        }
    }
    CHECK(drop > 0.02f);
}
