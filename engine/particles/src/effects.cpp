// SPDX-License-Identifier: Apache-2.0
// Ready-made particle effects (ADR-0348). Values were tuned by rendering each preset headless
// (gamut run --screenshot) against reference footage-style looks: additive HDR cores for fire and
// sparks so they bloom, lit alpha layers for smoke, dust and mist so they take the scene's light.
#include "gamut/particles/effects.hpp"

#include "gamut/particles/particles.hpp"

#include <algorithm>
#include <array>

namespace gamut::particles {

using math::Color;
using math::Vec2;
using math::Vec3;
using scene::Entity;
using scene::Scene;

namespace {

constexpr std::array<EffectPreset, 20> kPresets{{
    {"fire", "Fire", "Fire", "Campfire flames with rising smoke, drifting embers and a warm flickering glow", false},
    {"torch", "Torch Flame", "Fire", "A small flame for torches, candles and braziers; trails when carried", false},
    {"embers", "Embers", "Fire", "Glowing embers that drift upwards and swirl (burning buildings, forges)", false},
    {"smoke", "Smoke Column", "Smoke", "A thick lit smoke column that rises, spreads and drifts in the wind", false},
    {"steam", "Steam", "Smoke", "White steam venting from pipes, kettles or hot springs", false},
    {"ground_mist", "Ground Mist", "Smoke", "Low lit mist that creeps over the floor (graveyards, swamps, horror corridors)", false},
    {"sparks", "Sparks", "Impact", "Showering welding or electrical sparks that streak and fall", false},
    {"explosion", "Explosion", "Impact", "Flash of light, fireball, bouncing debris sparks, a dust shockwave and lingering smoke", true},
    {"impact_dust", "Impact Dust", "Impact", "A puff of dust and grit where something hits the ground", true},
    {"blood", "Blood Splatter", "Impact", "A one-shot spray of dark blood droplets", true},
    {"rain", "Rain Shower", "Weather", "Local rain falling over a 12 m area (use the Environment's precipitation for whole scenes)", false},
    {"snow", "Snowfall", "Weather", "Gently drifting snow over a 12 m area", false},
    {"falling_leaves", "Falling Leaves", "Weather", "Autumn leaves tumbling down under a tree", false},
    {"dust_motes", "Dust Motes", "Ambient", "Specks of dust floating in a room or a beam of light", false},
    {"fireflies", "Fireflies", "Ambient", "Glowing fireflies wandering over a meadow at night, lighting the grass", false},
    {"fountain", "Water Fountain", "Ambient", "A jet of water that arcs up and falls back", false},
    {"magic_swirl", "Magic Swirl", "Magic", "Glowing motes spiralling around a vortex with trails (spells, pickups)", false},
    {"portal", "Portal", "Magic", "A vertical ring of energy pulled into its centre", false},
    {"healing", "Healing Aura", "Magic", "Green motes rising from a ring at the feet", false},
    {"confetti", "Confetti", "Magic", "A one-shot burst of colourful confetti (wins, celebrations)", true},
}};

Entity child(Scene& s, Entity parent, std::string_view name, Vec3 position = {}) {
    const Entity e = s.create(name, parent);
    s.world().get<scene::Transform>(e)->position = position;
    return e;
}

ParticleEmitterComponent& emitter(Scene& s, Entity e) { return s.world().add<ParticleEmitterComponent>(e); }

void light(Scene& s, Entity parent, Vec3 at, Color color, float intensity, float range) {
    const Entity e = child(s, parent, "Glow", at);
    auto& l = s.world().add<scene::LightComponent>(e);
    l.type = scene::LightComponent::Type::Point;
    l.color = color;
    l.intensity = intensity;
    l.range = range;
    l.shadows = false;
    l.radius = 0.15f;
}

void field(Scene& s, Entity parent, std::string_view name, Vec3 at, ForceFieldKind kind, float strength, float radius, float pull = 0) {
    const Entity e = child(s, parent, name, at);
    auto& f = s.world().add<ParticleForceFieldComponent>(e);
    f.kind = kind;
    f.strength = strength;
    f.radius = radius;
    f.pull = pull;
}

// Hot additive flame tongues.
// Built-in flipbooks (ADR-0987): smoke puffs that spread and thin over their life, and looping
// flame tongues, cross-faded between frames.
void smoke_texture(ParticleEmitterComponent& m) {
    m.builtin_texture = BuiltinTexture::Smoke;
    m.flipbook_blend = true;
}

void flame_texture(ParticleEmitterComponent& f) {
    f.builtin_texture = BuiltinTexture::Flame;
    f.flipbook_fps = 14;
    f.flipbook_random_start = true;
    f.flipbook_blend = true;
}

void flames(ParticleEmitterComponent& f, float scale) {
    f.blend = Blend::Additive;
    f.rate = 90 * scale;
    f.max_particles = 256;
    f.shape = Shape::Cone;
    f.radius = 0.22f * scale;
    f.angle = 10;
    f.speed_min = 0.5f * scale;
    f.speed_max = 1.2f * scale;
    f.gravity = {0, 1.6f * scale, 0};
    f.drag = 1.4f;
    f.lifetime_min = 0.4f;
    f.lifetime_max = 0.8f;
    f.size_start = 0.55f * scale;
    f.size_variation = 0.35f;
    f.size_over_life = {{0, 0.6f}, {0.25f, 1}, {1, 0.15f}};
    f.color_over_life = {{0, {1, 0.9f, 0.6f, 0}}, {0.08f, {1, 0.75f, 0.3f, 1}}, {0.45f, {1, 0.38f, 0.08f, 0.85f}}, {1, {0.5f, 0.06f, 0.02f, 0}}};
    f.intensity = 3.0f;
    f.spin_min = -12; // the flame texture points up, so it barely turns
    f.spin_max = 12;
    flame_texture(f);
    f.turbulence = 1.5f;
    f.turbulence_frequency = 1.2f;
    f.turbulence_speed = 2.5f;
    f.softness = 0.2f;
    f.prewarm = true;
}

void smoke_layer(ParticleEmitterComponent& m, float scale, float opacity) {
    m.rate = 10 * scale;
    m.max_particles = 128;
    m.shape = Shape::Cone;
    m.radius = 0.2f * scale;
    m.angle = 12;
    m.speed_min = 0.4f;
    m.speed_max = 0.8f;
    m.gravity = {0.25f, 0.25f, 0};
    m.drag = 0.3f;
    m.lifetime_min = 3.0f;
    m.lifetime_max = 4.5f;
    m.size_start = 0.5f * scale;
    m.size_over_life = {{0, 0.5f}, {0.3f, 1.4f}, {1, 3.2f}};
    m.color_over_life = {{0, {0.16f, 0.15f, 0.14f, 0}}, {0.12f, {0.2f, 0.19f, 0.18f, opacity}}, {1, {0.34f, 0.34f, 0.34f, 0}}};
    m.spin_min = -25;
    m.spin_max = 25;
    m.turbulence = 0.4f;
    m.turbulence_frequency = 0.4f;
    m.softness = 0.6f;
    m.lit = true;
    m.prewarm = true;
    smoke_texture(m);
}

void make_fire(Scene& s, Entity root) {
    flames(emitter(s, child(s, root, "Flames")), 1.0f);
    smoke_layer(emitter(s, child(s, root, "Smoke", {0, 0.9f, 0})), 1.0f, 0.35f);
    auto& em = emitter(s, child(s, root, "Embers", {0, 0.3f, 0}));
    em.blend = Blend::Additive;
    em.rate = 12;
    em.max_particles = 96;
    em.shape = Shape::Cone;
    em.radius = 0.25f;
    em.angle = 25;
    em.speed_min = 1.0f;
    em.speed_max = 2.4f;
    em.gravity = {0.2f, 0.6f, 0};
    em.drag = 0.8f;
    em.lifetime_min = 1.2f;
    em.lifetime_max = 2.6f;
    em.size_start = 0.035f;
    em.size_end = 0.01f;
    em.color_start = {1, 0.7f, 0.3f, 1};
    em.color_end = {1, 0.25f, 0.05f, 0};
    em.tint_min = {1, 1, 1, 1};
    em.tint_max = {1, 0.6f, 0.4f, 1};
    em.intensity = 8;
    em.turbulence = 3;
    em.turbulence_frequency = 0.8f;
    em.velocity_stretch = 0.02f;
    em.prewarm = true;
    light(s, root, {0, 0.6f, 0}, {1, 0.55f, 0.22f, 1}, 14, 8);
    auto& glow = emitter(s, child(s, root, "Flicker", {0, 0.45f, 0}));
    // Invisible carriers for the flicker: two short-lived lights that move with the flames.
    glow.rate = 8;
    glow.max_particles = 16;
    glow.shape = Shape::Sphere;
    glow.radius = 0.2f;
    glow.speed_min = 0.2f;
    glow.speed_max = 0.6f;
    glow.lifetime_min = 0.25f;
    glow.lifetime_max = 0.5f;
    glow.size_start = glow.size_end = 0;
    glow.color_over_life = {{0, {1, 0.5f, 0.15f, 0}}, {0.5f, {1, 0.5f, 0.15f, 1}}, {1, {1, 0.4f, 0.1f, 0}}};
    glow.lights = 1;
    glow.light_max = 2;
    glow.light_range = 6;
    glow.light_intensity = 6;
    glow.prewarm = true;
}

void make_torch(Scene& s, Entity root) {
    auto& f = emitter(s, child(s, root, "Flame"));
    flames(f, 0.4f);
    f.rate = 60;
    f.max_particles = 96;
    f.lifetime_min = 0.3f;
    f.lifetime_max = 0.55f;
    f.inherit_velocity = 0.2f;
    f.rate_over_distance = 12;
    auto& m = emitter(s, child(s, root, "Smoke", {0, 0.3f, 0}));
    smoke_layer(m, 0.35f, 0.18f);
    m.lifetime_min = 1.5f;
    m.lifetime_max = 2.5f;
    light(s, root, {0, 0.25f, 0}, {1, 0.6f, 0.28f, 1}, 6, 5);
}

void make_embers(Scene& s, Entity root) {
    auto& em = emitter(s, child(s, root, "Embers"));
    em.blend = Blend::Additive;
    em.rate = 40;
    em.max_particles = 512;
    em.shape = Shape::Box;
    em.box = {4, 0.2f, 4};
    em.angle = 30;
    em.speed_min = 0.3f;
    em.speed_max = 1.2f;
    em.gravity = {0.3f, 0.5f, 0};
    em.drag = 0.4f;
    em.lifetime_min = 3;
    em.lifetime_max = 6;
    em.size_start = 0.04f;
    em.size_end = 0.012f;
    em.color_over_life = {{0, {1, 0.6f, 0.2f, 0}}, {0.1f, {1, 0.55f, 0.15f, 1}}, {0.8f, {1, 0.3f, 0.05f, 0.8f}}, {1, {0.6f, 0.1f, 0.02f, 0}}};
    em.tint_min = {1, 1, 1, 1};
    em.tint_max = {1, 0.7f, 0.5f, 1};
    em.intensity = 10;
    em.turbulence = 2;
    em.turbulence_frequency = 0.5f;
    em.turbulence_speed = 0.8f;
    em.prewarm = true;
}

void make_smoke(Scene& s, Entity root) {
    auto& m = emitter(s, child(s, root, "Smoke"));
    smoke_layer(m, 1.6f, 0.55f);
    m.rate = 14;
    m.max_particles = 192;
    m.lifetime_min = 5;
    m.lifetime_max = 7;
    m.speed_min = 0.8f;
    m.speed_max = 1.4f;
    m.gravity = {0.4f, 0.3f, 0.1f};
}

void make_steam(Scene& s, Entity root) {
    auto& m = emitter(s, child(s, root, "Steam"));
    m.rate = 30;
    m.max_particles = 128;
    m.shape = Shape::Cone;
    m.radius = 0.05f;
    m.angle = 8;
    m.speed_min = 1.6f;
    m.speed_max = 2.4f;
    m.gravity = {0, 0.8f, 0};
    m.drag = 1.6f;
    m.lifetime_min = 1.2f;
    m.lifetime_max = 1.8f;
    m.size_start = 0.12f;
    m.size_over_life = {{0, 0.5f}, {1, 6}};
    m.color_over_life = {{0, {0.9f, 0.92f, 0.95f, 0}}, {0.1f, {0.9f, 0.92f, 0.95f, 0.32f}}, {1, {0.95f, 0.95f, 0.95f, 0}}};
    m.spin_min = -40;
    m.spin_max = 40;
    m.turbulence = 0.8f;
    m.turbulence_frequency = 1;
    m.softness = 0.4f;
    m.lit = true;
    m.prewarm = true;
    smoke_texture(m);
}

void make_ground_mist(Scene& s, Entity root) {
    auto& m = emitter(s, child(s, root, "Mist", {0, 0.3f, 0}));
    m.rate = 6;
    m.max_particles = 96;
    m.shape = Shape::Box;
    m.box = {10, 0.2f, 10};
    m.angle = 80;
    m.speed_min = 0.05f;
    m.speed_max = 0.2f;
    m.lifetime_min = 8;
    m.lifetime_max = 12;
    m.size_start = 3;
    m.size_over_life = {{0, 0.8f}, {1, 1.3f}};
    m.color_over_life = {{0, {0.7f, 0.72f, 0.75f, 0}}, {0.3f, {0.7f, 0.72f, 0.75f, 0.16f}}, {0.7f, {0.7f, 0.72f, 0.75f, 0.16f}}, {1, {0.7f, 0.72f, 0.75f, 0}}};
    m.spin_min = -6;
    m.spin_max = 6;
    m.turbulence = 0.08f;
    m.turbulence_frequency = 0.1f;
    m.turbulence_speed = 0.2f;
    m.softness = 1.5f;
    m.lit = true;
    m.prewarm = true;
}

void spark_shower(ParticleEmitterComponent& p) {
    p.blend = Blend::Additive;
    p.max_particles = 512;
    p.shape = Shape::Point;
    p.angle = 40;
    p.speed_min = 2.5f;
    p.speed_max = 6;
    p.gravity = {0, -9.81f, 0};
    p.drag = 0.4f;
    p.lifetime_min = 0.5f;
    p.lifetime_max = 1.2f;
    p.size_start = 0.025f;
    p.size_end = 0.008f;
    p.color_start = {1, 0.85f, 0.55f, 1};
    p.color_end = {1, 0.35f, 0.05f, 0};
    p.tint_min = {1, 1, 1, 1};
    p.tint_max = {1, 0.75f, 0.5f, 1};
    p.intensity = 14;
    p.velocity_stretch = 0.035f;
    p.collision = true;
    p.bounce = 0.35f;
    p.friction = 0.3f;
    p.collision_life_loss = 0.3f;
}

void make_sparks(Scene& s, Entity root) {
    auto& p = emitter(s, child(s, root, "Sparks"));
    spark_shower(p);
    p.rate = 70;
    p.lights = 0.05f;
    p.light_max = 3;
    p.light_range = 2.5f;
    p.light_intensity = 3;
    light(s, root, {0, 0.05f, 0}, {1, 0.8f, 0.55f, 1}, 3, 3);
}

void make_explosion(Scene& s, Entity root) {
    auto& flash = emitter(s, child(s, root, "Flash"));
    flash.blend = Blend::Additive;
    flash.loop = false;
    flash.duration = 0.2f;
    flash.rate = 0;
    flash.burst = 1;
    flash.max_particles = 1;
    flash.shape = Shape::Point;
    flash.speed_min = flash.speed_max = 0;
    flash.lifetime_min = flash.lifetime_max = 0.18f;
    flash.size_start = 5;
    flash.size_end = 7;
    flash.color_start = {1, 0.85f, 0.6f, 1};
    flash.color_end = {1, 0.5f, 0.2f, 0};
    flash.intensity = 6;
    flash.lights = 1;
    flash.light_max = 1;
    flash.light_range = 18;
    flash.light_intensity = 60;
    flash.light_particle_color = false;
    flash.light_color = {1, 0.7f, 0.4f, 1};

    auto& ball = emitter(s, child(s, root, "Fireball"));
    ball.blend = Blend::Additive;
    ball.loop = false;
    ball.duration = 1;
    ball.rate = 0;
    ball.burst = 48;
    ball.max_particles = 64;
    ball.shape = Shape::Sphere;
    ball.radius = 0.4f;
    ball.speed_min = 2;
    ball.speed_max = 5;
    ball.drag = 3.5f;
    ball.gravity = {0, 2, 0};
    ball.lifetime_min = 0.6f;
    ball.lifetime_max = 1.1f;
    ball.size_start = 1.4f;
    ball.size_variation = 0.4f;
    ball.size_over_life = {{0, 0.5f}, {0.2f, 1.1f}, {1, 1.6f}};
    ball.color_over_life = {{0, {1, 0.9f, 0.6f, 1}}, {0.25f, {1, 0.5f, 0.12f, 0.9f}}, {0.6f, {0.6f, 0.12f, 0.03f, 0.5f}}, {1, {0.1f, 0.03f, 0.01f, 0}}};
    ball.intensity = 4;
    ball.spin_min = -60;
    ball.spin_max = 60;
    smoke_texture(ball); // billowing fireball rather than a flat glow
    ball.turbulence = 2;
    ball.turbulence_frequency = 0.8f;
    ball.lights = 0.1f;
    ball.light_max = 3;
    ball.light_range = 10;
    ball.light_intensity = 12;

    auto& debris = emitter(s, child(s, root, "Debris Sparks"));
    spark_shower(debris);
    debris.loop = false;
    debris.duration = 2;
    debris.rate = 0;
    debris.burst = 120;
    debris.shape = Shape::Sphere;
    debris.radius = 0.3f;
    debris.speed_min = 5;
    debris.speed_max = 14;
    debris.lifetime_min = 0.8f;
    debris.lifetime_max = 2.0f;
    debris.size_start = 0.05f;

    auto& ring = emitter(s, child(s, root, "Shockwave", {0, 0.1f, 0}));
    ring.loop = false;
    ring.duration = 1;
    ring.rate = 0;
    ring.burst = 90;
    ring.max_particles = 96;
    ring.shape = Shape::Ring;
    ring.ring_outward = true;
    ring.radius = 0.6f;
    ring.angle = 4;
    ring.speed_min = 9;
    ring.speed_max = 11;
    ring.drag = 2.5f;
    ring.lifetime_min = 0.7f;
    ring.lifetime_max = 0.9f;
    ring.size_start = 0.9f;
    ring.size_over_life = {{0, 0.6f}, {1, 2.2f}};
    ring.color_over_life = {{0, {0.55f, 0.5f, 0.45f, 0.5f}}, {1, {0.5f, 0.48f, 0.45f, 0}}};
    ring.lit = true;
    ring.softness = 0.5f;

    auto& smoke = emitter(s, child(s, root, "Smoke"));
    smoke.loop = false;
    smoke.duration = 6;
    smoke.start_delay = 0.12f;
    smoke.rate = 0;
    smoke.burst = 36;
    smoke.max_particles = 48;
    smoke.shape = Shape::Hemisphere;
    smoke.radius = 1;
    smoke.speed_min = 0.8f;
    smoke.speed_max = 2.5f;
    smoke.drag = 1.2f;
    smoke.gravity = {0.2f, 0.7f, 0};
    smoke.lifetime_min = 3.5f;
    smoke.lifetime_max = 5.5f;
    smoke.size_start = 1.6f;
    smoke.size_over_life = {{0, 0.7f}, {1, 2.6f}};
    smoke.color_over_life = {{0, {0.1f, 0.09f, 0.08f, 0.8f}}, {0.4f, {0.17f, 0.16f, 0.15f, 0.55f}}, {1, {0.3f, 0.3f, 0.3f, 0}}};
    smoke.spin_min = -20;
    smoke.spin_max = 20;
    smoke.turbulence = 0.6f;
    smoke.turbulence_frequency = 0.3f;
    smoke.lit = true;
    smoke.softness = 0.8f;
    smoke_texture(smoke);
}

void make_impact_dust(Scene& s, Entity root) {
    auto& d = emitter(s, child(s, root, "Dust"));
    d.loop = false;
    d.duration = 3;
    d.rate = 0;
    d.burst = 18;
    d.max_particles = 24;
    d.shape = Shape::Hemisphere;
    d.radius = 0.15f;
    d.speed_min = 0.8f;
    d.speed_max = 2.2f;
    d.drag = 3;
    d.gravity = {0, 0.15f, 0};
    d.lifetime_min = 1.2f;
    d.lifetime_max = 2.2f;
    d.size_start = 0.35f;
    d.size_over_life = {{0, 0.5f}, {1, 2.4f}};
    d.color_over_life = {{0, {0.48f, 0.42f, 0.34f, 0.6f}}, {1, {0.5f, 0.46f, 0.4f, 0}}};
    d.spin_min = -40;
    d.spin_max = 40;
    d.lit = true;
    d.softness = 0.3f;
    smoke_texture(d);
    auto& g = emitter(s, child(s, root, "Grit"));
    g.loop = false;
    g.duration = 2;
    g.rate = 0;
    g.burst = 24;
    g.max_particles = 32;
    g.shape = Shape::Point;
    g.angle = 50;
    g.speed_min = 2;
    g.speed_max = 4.5f;
    g.gravity = {0, -9.81f, 0};
    g.lifetime_min = 0.5f;
    g.lifetime_max = 0.9f;
    g.size_start = g.size_end = 0.025f;
    g.color_start = {0.3f, 0.26f, 0.2f, 1};
    g.color_end = {0.3f, 0.26f, 0.2f, 1};
    g.lit = true;
}

void make_blood(Scene& s, Entity root) {
    auto& b = emitter(s, child(s, root, "Spray"));
    b.loop = false;
    b.duration = 2;
    b.rate = 0;
    b.burst = 80;
    b.max_particles = 96;
    b.shape = Shape::Point;
    b.angle = 28;
    b.speed_min = 1.5f;
    b.speed_max = 4.5f;
    b.gravity = {0, -9.81f, 0};
    b.drag = 0.5f;
    b.lifetime_min = 0.6f;
    b.lifetime_max = 1.2f;
    b.size_start = 0.07f;
    b.size_end = 0.035f;
    b.size_variation = 0.6f;
    b.color_start = {0.32f, 0.01f, 0.01f, 1};
    b.color_end = {0.22f, 0.0f, 0.0f, 0.9f};
    b.tint_min = {1, 1, 1, 1};
    b.tint_max = {0.6f, 0.6f, 0.6f, 1};
    b.velocity_stretch = 0.02f;
    b.lit = true;
    b.collision = true;
    b.collision_kill = true;
    auto& mist = emitter(s, child(s, root, "Mist"));
    mist.loop = false;
    mist.duration = 1;
    mist.rate = 0;
    mist.burst = 8;
    mist.max_particles = 8;
    mist.shape = Shape::Point;
    mist.angle = 35;
    mist.speed_min = 0.4f;
    mist.speed_max = 1;
    mist.drag = 3;
    mist.lifetime_min = 0.4f;
    mist.lifetime_max = 0.7f;
    mist.size_start = 0.35f;
    mist.size_over_life = {{0, 0.5f}, {1, 1.8f}};
    mist.color_over_life = {{0, {0.4f, 0.02f, 0.02f, 0.5f}}, {1, {0.3f, 0.01f, 0.01f, 0}}};
    mist.lit = true;
}

void make_rain(Scene& s, Entity root) {
    auto& r = emitter(s, child(s, root, "Rain", {0, 9, 0}));
    r.rate = 1000;
    r.max_particles = 2048;
    r.shape = Shape::Box;
    r.box = {12, 0.1f, 12};
    r.angle = 0;
    r.speed_min = r.speed_max = 0;
    r.gravity = {0.4f, -30, 0};
    r.drag = 3; // terminal velocity ~10 m/s
    r.lifetime_min = r.lifetime_max = 1.4f;
    r.size_start = r.size_end = 0.02f;
    r.color_start = r.color_end = {0.8f, 0.84f, 0.9f, 0.5f};
    r.velocity_stretch = 0.07f;
    r.lit = true;
    r.collision = true;
    r.collision_kill = true;
    r.prewarm = true;
}

void make_snow(Scene& s, Entity root) {
    auto& n = emitter(s, child(s, root, "Snow", {0, 7, 0}));
    n.rate = 280;
    n.max_particles = 3072;
    n.shape = Shape::Box;
    n.box = {12, 0.1f, 12};
    n.angle = 0;
    n.speed_min = n.speed_max = 0;
    n.gravity = {0.15f, -1.2f, 0};
    n.drag = 1.2f;
    n.lifetime_min = n.lifetime_max = 8;
    n.size_start = n.size_end = 0.065f;
    n.size_variation = 0.5f;
    n.color_over_life = {{0, {0.95f, 0.96f, 1, 0}}, {0.05f, {0.95f, 0.96f, 1, 0.9f}}, {0.95f, {0.95f, 0.96f, 1, 0.9f}}, {1, {0.95f, 0.96f, 1, 0}}};
    n.turbulence = 0.6f;
    n.turbulence_frequency = 0.4f;
    n.turbulence_speed = 0.5f;
    n.lit = true;
    n.prewarm = true;
}

void make_leaves(Scene& s, Entity root) {
    auto& l = emitter(s, child(s, root, "Leaves", {0, 5, 0}));
    l.rate = 8;
    l.max_particles = 64;
    l.shape = Shape::Box;
    l.box = {4, 0.5f, 4};
    l.angle = 0;
    l.speed_min = l.speed_max = 0;
    l.gravity = {0.3f, -2.5f, 0};
    l.drag = 2.2f;
    l.lifetime_min = 4;
    l.lifetime_max = 6;
    l.mesh_primitive = "plane";
    l.size_start = l.size_end = 0.15f;
    l.size_variation = 0.4f;
    l.color_start = l.color_end = {0.72f, 0.34f, 0.08f, 1};
    l.spin_min = -200;
    l.spin_max = 200;
    l.turbulence = 1.4f;
    l.turbulence_frequency = 0.6f;
    l.prewarm = true;
}

void make_dust_motes(Scene& s, Entity root) {
    auto& d = emitter(s, child(s, root, "Motes", {0, 1.5f, 0}));
    d.blend = Blend::Additive;
    d.rate = 40;
    d.max_particles = 256;
    d.shape = Shape::Box;
    d.box = {4, 3, 4};
    d.angle = 180;
    d.speed_min = 0;
    d.speed_max = 0.05f;
    d.lifetime_min = 6;
    d.lifetime_max = 10;
    d.size_start = d.size_end = 0.022f;
    d.size_variation = 0.5f;
    d.color_over_life = {{0, {1, 0.96f, 0.88f, 0}}, {0.2f, {1, 0.96f, 0.88f, 0.6f}}, {0.8f, {1, 0.96f, 0.88f, 0.6f}}, {1, {1, 0.96f, 0.88f, 0}}};
    d.intensity = 2.5f;
    d.turbulence = 0.08f;
    d.turbulence_frequency = 0.5f;
    d.turbulence_speed = 0.3f;
    d.prewarm = true;
}

void make_fireflies(Scene& s, Entity root) {
    auto& f = emitter(s, child(s, root, "Fireflies", {0, 0.8f, 0}));
    f.blend = Blend::Additive;
    f.rate = 4;
    f.max_particles = 48;
    f.shape = Shape::Box;
    f.box = {8, 1.2f, 8};
    f.angle = 180;
    f.speed_min = 0.05f;
    f.speed_max = 0.3f;
    f.drag = 0.6f;
    f.lifetime_min = 6;
    f.lifetime_max = 10;
    f.size_start = 0.05f;
    f.size_over_life = {{0, 0}, {0.15f, 1}, {0.3f, 0.3f}, {0.45f, 1}, {0.6f, 0.4f}, {0.8f, 1}, {1, 0}};
    f.color_start = {0.75f, 1, 0.3f, 1};
    f.color_end = {0.75f, 1, 0.3f, 1};
    f.tint_min = {1, 1, 1, 1};
    f.tint_max = {1, 0.85f, 0.6f, 1};
    f.intensity = 12;
    f.turbulence = 0.5f;
    f.turbulence_frequency = 0.4f;
    f.turbulence_speed = 0.6f;
    f.lights = 0.3f;
    f.light_max = 6;
    f.light_range = 1.5f;
    f.light_intensity = 0.8f;
    f.light_size_range = true;
    f.prewarm = true;
}

void make_fountain(Scene& s, Entity root) {
    auto& w = emitter(s, child(s, root, "Jet"));
    w.rate = 260;
    w.max_particles = 1024;
    w.shape = Shape::Cone;
    w.radius = 0.04f;
    w.angle = 5;
    w.speed_min = 5.6f;
    w.speed_max = 6.2f;
    w.gravity = {0, -9.81f, 0};
    w.lifetime_min = w.lifetime_max = 1.25f;
    w.size_start = 0.05f;
    w.size_end = 0.09f;
    w.color_start = {0.75f, 0.85f, 0.95f, 0.5f};
    w.color_end = {0.8f, 0.88f, 0.95f, 0.15f};
    w.velocity_stretch = 0.03f;
    w.lit = true;
    w.prewarm = true;
    auto& sp = emitter(s, child(s, root, "Spray"));
    sp.rate = 30;
    sp.max_particles = 128;
    sp.shape = Shape::Ring;
    sp.radius = 0.9f;
    sp.angle = 30;
    sp.speed_min = 0.3f;
    sp.speed_max = 0.8f;
    sp.drag = 2;
    sp.lifetime_min = 0.8f;
    sp.lifetime_max = 1.4f;
    sp.size_start = 0.2f;
    sp.size_over_life = {{0, 0.5f}, {1, 2}};
    sp.color_over_life = {{0, {0.9f, 0.93f, 0.96f, 0.25f}}, {1, {0.9f, 0.93f, 0.96f, 0}}};
    sp.lit = true;
    sp.prewarm = true;
}

void magic_motes(ParticleEmitterComponent& m, Color a, Color b) {
    m.blend = Blend::Additive;
    m.max_particles = 512;
    m.lifetime_min = 1.5f;
    m.lifetime_max = 2.5f;
    m.size_start = 0.06f;
    m.size_end = 0.0f;
    m.color_start = {1, 1, 1, 1};
    m.color_end = {1, 1, 1, 0};
    m.tint_min = a;
    m.tint_max = b;
    m.intensity = 8;
    m.trail_lifetime = 0.35f;
    m.trail_min_distance = 0.04f;
    m.trail_max_points = 12;
    m.trail_width = 0.6f;
    m.prewarm = true;
}

void make_magic_swirl(Scene& s, Entity root) {
    auto& m = emitter(s, child(s, root, "Motes", {0, 0.2f, 0}));
    magic_motes(m, {0.55f, 0.35f, 1, 1}, {0.2f, 0.8f, 1, 1});
    m.rate = 50;
    m.shape = Shape::Ring;
    m.radius = 0.8f;
    m.angle = 10;
    m.speed_min = 0.6f;
    m.speed_max = 1.2f;
    m.drag = 0.6f;
    m.lights = 0.05f;
    m.light_max = 3;
    m.light_range = 2.5f;
    m.light_intensity = 1.5f;
    field(s, root, "Vortex", {}, ForceFieldKind::Vortex, 6, 2.5f, 3);
}

void make_portal(Scene& s, Entity root) {
    // The ring and its fields are tilted upright: their +Y faces the portal's local +Z.
    const Entity tilt = child(s, root, "Ring", {0, 1.4f, 0});
    s.world().get<scene::Transform>(tilt)->rotation = math::Quat::axis_angle({1, 0, 0}, math::kPi * 0.5f);
    auto& m = emitter(s, child(s, tilt, "Energy"));
    magic_motes(m, {1, 0.35f, 0.9f, 1}, {0.45f, 0.3f, 1, 1});
    m.rate = 140;
    m.shape = Shape::Ring;
    m.radius = 1.2f;
    m.angle = 5;
    m.speed_min = 0;
    m.speed_max = 0.2f;
    m.lifetime_min = 1;
    m.lifetime_max = 1.6f;
    m.drag = 1;
    m.lights = 0.03f;
    m.light_max = 4;
    m.light_range = 3;
    m.light_intensity = 2;
    field(s, tilt, "Swirl", {}, ForceFieldKind::Vortex, 4, 2, 1.2f);
    field(s, tilt, "Pull", {}, ForceFieldKind::Attract, 1.5f, 2);
    light(s, root, {0, 1.4f, 0.2f}, {0.7f, 0.35f, 1, 1}, 6, 6);
}

void make_healing(Scene& s, Entity root) {
    auto& m = emitter(s, child(s, root, "Motes", {0, 0.05f, 0}));
    magic_motes(m, {0.4f, 1, 0.5f, 1}, {0.8f, 1, 0.6f, 1});
    m.rate = 35;
    m.shape = Shape::Ring;
    m.radius = 0.6f;
    m.angle = 5;
    m.speed_min = 0.6f;
    m.speed_max = 1.2f;
    m.drag = 0.5f;
    m.world_space = false; // follows the character
    m.trail_lifetime = 0.25f;
    m.turbulence = 0.6f;
    m.turbulence_frequency = 1;
    light(s, root, {0, 0.6f, 0}, {0.45f, 1, 0.55f, 1}, 2, 3);
}

void make_confetti(Scene& s, Entity root) {
    auto& c = emitter(s, child(s, root, "Confetti"));
    c.loop = false;
    c.duration = 6;
    c.rate = 0;
    c.burst = 220;
    c.max_particles = 256;
    c.shape = Shape::Point;
    c.angle = 30;
    c.speed_min = 5;
    c.speed_max = 9;
    c.gravity = {0, -4, 0};
    c.drag = 1.8f;
    c.lifetime_min = 3;
    c.lifetime_max = 5;
    c.mesh_primitive = "plane";
    c.size_start = c.size_end = 0.06f;
    c.color_start = c.color_end = {1, 1, 1, 1};
    c.spin_min = -600;
    c.spin_max = 600;
    c.turbulence = 2;
    c.turbulence_frequency = 0.8f;
    // Mesh particles share one material tinted by color_start, so confetti uses three emitters.
    const std::array<Color, 3> colours{{{1, 0.2f, 0.35f, 1}, {0.2f, 0.6f, 1, 1}, {1, 0.85f, 0.1f, 1}}};
    c.color_start = c.color_end = colours[0];
    const ParticleEmitterComponent copy = c; // `c` may move when other entities get components
    for (std::size_t i = 1; i < colours.size(); ++i) {
        auto& k = emitter(s, child(s, root, i == 1 ? "Confetti Blue" : "Confetti Gold"));
        k = copy;
        k.color_start = k.color_end = colours[i];
        k.seed = 977u * static_cast<std::uint32_t>(i);
    }
}

} // namespace

float effect_duration(Scene& scene, Entity root) {
    float longest = 0;
    bool loops = false;
    const auto visit = [&](auto&& self, Entity e) -> void {
        if (const auto* c = scene.world().get<ParticleEmitterComponent>(e)) {
            if (c->emitting && (c->loop || c->duration <= 0)) loops = true;
            const float life = std::max(c->lifetime_min, c->lifetime_max);
            longest = std::max(longest, std::max(0.0f, c->start_delay) + std::max(0.0f, c->duration) + life);
        }
        for (Entity k : scene.children(e)) self(self, k);
    };
    visit(visit, root);
    return loops ? 0.0f : longest;
}

std::span<const EffectPreset> effect_presets() noexcept { return kPresets; }

const EffectPreset* find_effect_preset(std::string_view id) noexcept {
    for (const EffectPreset& p : kPresets)
        if (p.id == id) return &p;
    return nullptr;
}

Result<Entity> create_effect(Scene& scene, std::string_view id, Entity parent, Vec3 position) {
    const EffectPreset* preset = find_effect_preset(id);
    if (!preset) return make_error(ErrorCode::NotFound, "no particle effect called '" + std::string(id) + "'");
    const Entity root = scene.create(preset->name, parent);
    scene.world().get<scene::Transform>(root)->position = position;
    using Builder = void (*)(Scene&, Entity);
    static constexpr std::array<std::pair<std::string_view, Builder>, kPresets.size()> kBuilders{{
        {"fire", make_fire},
        {"torch", make_torch},
        {"embers", make_embers},
        {"smoke", make_smoke},
        {"steam", make_steam},
        {"ground_mist", make_ground_mist},
        {"sparks", make_sparks},
        {"explosion", make_explosion},
        {"impact_dust", make_impact_dust},
        {"blood", make_blood},
        {"rain", make_rain},
        {"snow", make_snow},
        {"falling_leaves", make_leaves},
        {"dust_motes", make_dust_motes},
        {"fireflies", make_fireflies},
        {"fountain", make_fountain},
        {"magic_swirl", make_magic_swirl},
        {"portal", make_portal},
        {"healing", make_healing},
        {"confetti", make_confetti},
    }};
    for (const auto& [key, build] : kBuilders)
        if (key == id) build(scene, root);
    return root;
}

} // namespace gamut::particles
