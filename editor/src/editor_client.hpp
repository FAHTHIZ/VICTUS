// SPDX-License-Identifier: Apache-2.0
// Internal: an in-editor client of a hosted play session (see editor_clients.cpp).
#pragma once

#include "gamut/animation/animation.hpp"
#include "gamut/editor/editor.hpp"
#include "gamut/gameplay/gameplay.hpp"
#include "gamut/ai/ai.hpp"
#include "gamut/sequencer/sequencer.hpp"
#include "gamut/navigation/navigation.hpp"
#include "gamut/net/net.hpp"
#include "gamut/particles/particles.hpp"
#include "gamut/physics/physics.hpp"
#include "gamut/scene/scene.hpp"
#include "gamut/script/script.hpp"

#include <memory>
#include <string>

namespace gamut::editor {

struct EditorClient {
    std::string name;
    scene::Scene scene;
    std::unique_ptr<script::ScriptHost> scripts;
    std::unique_ptr<physics::PhysicsWorld> physics;
    std::unique_ptr<animation::AnimationSystem> animation;
    std::unique_ptr<particles::ParticleSystem> particles;
    std::unique_ptr<navigation::NavigationSystem> navigation;
    std::unique_ptr<ai::AiSystem> ai;
    std::unique_ptr<sequencer::SequencerSystem> sequencer;
    gameplay::ManualInput idle; // input while another peer is viewed: nothing held
    gameplay::Simulation sim;
    std::unique_ptr<net::NetClient> client;
};

} // namespace gamut::editor
