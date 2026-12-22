// SPDX-License-Identifier: Apache-2.0
// MIMIC generated humans as cooked models (ADR-0425; face units ADR-0427). Node layout, joint frames and sockets follow
// the starter characters (tools/characters/build_characters.py): a "Rig" root holding the body
// mesh node, Socket.Root and the 60-joint Humanoid skeleton, so validate_character, the shared
// controller and the clip library treat a generated human like Mannequin M or Mannequin F.
#include "gamut/assets/human_model.hpp"

#include "gamut/render/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <unordered_map>

namespace gamut::assets {

using math::Quat;
using math::Vec3;

namespace {

// Smooth normals per base position (area weighted, Newell's method), unnormalised.
std::vector<Vec3> position_normals(const human::BaseMesh& mesh, std::span<const std::uint32_t> faces,
                                   std::span<const Vec3> pos) {
    std::vector<Vec3> nrm(pos.size(), Vec3{});
    for (auto f : faces) {
        const auto& face = mesh.faces[f];
        Vec3 n{};
        for (std::uint32_t k = 0; k < face.count; ++k) {
            const Vec3 a = pos[mesh.corners[face.first + k].position];
            const Vec3 b = pos[mesh.corners[face.first + (k + 1) % face.count].position];
            n = n + Vec3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
        }
        for (std::uint32_t k = 0; k < face.count; ++k) {
            auto& acc = nrm[mesh.corners[face.first + k].position];
            acc = acc + n;
        }
    }
    return nrm;
}

Vec3 unit_or_up(Vec3 n) {
    const float l = math::length(n);
    return l > 0 ? n / l : Vec3{0, 1, 0};
}

// One render mesh from polygon faces of `mesh` (fan-triangulated), with positions `pos` (one per
// base position) and per-position skin. Corners are split by UV; normals are smooth per base
// position so UV seams do not show. `source` receives the base position of each vertex.
render::MeshData polygon_mesh(const human::BaseMesh& mesh, std::span<const std::uint32_t> faces, std::span<const Vec3> pos,
                              std::span<const std::array<std::uint16_t, 4>> joints,
                              std::span<const std::array<float, 4>> weights, std::vector<std::uint32_t>* source = nullptr) {
    const std::vector<Vec3> nrm = position_normals(mesh, faces, pos);
    render::MeshData out;
    std::map<std::pair<std::uint32_t, std::int32_t>, std::uint32_t> index;
    const auto vertex = [&](const human::BaseMesh::Corner& c) {
        const auto key = std::pair{c.position, c.uv};
        if (const auto it = index.find(key); it != index.end()) return it->second;
        render::Vertex3D v;
        v.position = pos[c.position];
        v.normal = unit_or_up(nrm[c.position]);
        if (c.uv >= 0 && static_cast<std::size_t>(c.uv) < mesh.uvs.size()) {
            const math::Vec2 uv = mesh.uvs[static_cast<std::size_t>(c.uv)];
            v.uv = {uv.x, 1.0f - uv.y}; // OBJ V up -> glTF V down
        }
        const auto id = static_cast<std::uint32_t>(out.vertices.size());
        out.vertices.push_back(v);
        if (source) source->push_back(c.position);
        if (!joints.empty()) {
            render::SkinVertex s;
            for (int q = 0; q < 4; ++q) {
                s.joints[q] = joints[c.position][static_cast<std::size_t>(q)];
                s.weights[q] = weights[c.position][static_cast<std::size_t>(q)];
            }
            out.skin.push_back(s);
        }
        index.emplace(key, id);
        return id;
    };
    for (auto f : faces) {
        const auto& face = mesh.faces[f];
        if (face.count < 3) continue;
        const std::uint32_t a = vertex(mesh.corners[face.first]);
        for (std::uint32_t k = 1; k + 1 < face.count; ++k) {
            const std::uint32_t b = vertex(mesh.corners[face.first + k]), c = vertex(mesh.corners[face.first + k + 1]);
            out.indices.insert(out.indices.end(), {a, b, c});
        }
    }
    render::compute_tangents(out);
    return out;
}

std::vector<std::uint32_t> all_faces(const human::BaseMesh& m) {
    std::vector<std::uint32_t> f(m.faces.size());
    for (std::uint32_t i = 0; i < f.size(); ++i) f[i] = i;
    return f;
}

Quat quat_from_basis(Vec3 x, Vec3 y, Vec3 z) {
    math::Mat4 m;
    m.c[0] = {x, 0};
    m.c[1] = {y, 0};
    m.c[2] = {z, 0};
    Vec3 t, s;
    Quat q;
    math::decompose(m, t, q, s);
    return math::normalize(q);
}

// ARKit-style names come as "mouthSmileLeft" or "mouthSmile_L"; split into base and side.
std::pair<std::string, char> shape_key(std::string_view n) {
    const auto ends = [&](std::string_view s) { return n.size() > s.size() && n.substr(n.size() - s.size()) == s; };
    if (ends("Left")) return {std::string(n.substr(0, n.size() - 4)), 'L'};
    if (ends("Right")) return {std::string(n.substr(0, n.size() - 5)), 'R'};
    if (ends("_L")) return {std::string(n.substr(0, n.size() - 2)), 'L'};
    if (ends("_R")) return {std::string(n.substr(0, n.size() - 2)), 'R'};
    return {std::string(n), 0};
}

// For each name in `ours`, the index in `theirs` that drives it: same base and side, else the
// unsided shape for a sided one ("mouthUpperUp" -> "mouthUpperUpLeft"), else the left shape for an
// unsided one ("browInnerUp_L" -> "browInnerUp"); -1 when none.
std::vector<std::int32_t> match_shapes(std::span<const std::string> ours, std::span<const std::string> theirs) {
    std::vector<std::int32_t> out;
    for (const auto& o : ours) {
        const auto [base, side] = shape_key(o);
        std::int32_t exact = -1, fallback = -1;
        for (std::size_t i = 0; i < theirs.size(); ++i) {
            const auto [b, s] = shape_key(theirs[i]);
            if (b != base) continue;
            if (s == side) exact = static_cast<std::int32_t>(i);
            else if ((side != 0 && s == 0) || (side == 0 && s == 'L')) fallback = static_cast<std::int32_t>(i);
        }
        out.push_back(exact >= 0 ? exact : fallback);
    }
    return out;
}

} // namespace

fs::Path find_makehuman_dir(const fs::Path& exe_dir, std::string_view env, const fs::Path& source_dir) {
    const auto has_data = [](const fs::Path& d) {
        std::error_code ec;
        return !d.empty() && (std::filesystem::is_regular_file(d / "base.obj", ec) ||
                              std::filesystem::is_regular_file(d / "base.obj.gz", ec));
    };
    if (!env.empty()) return has_data(fs::Path(env)) ? fs::Path(env) : fs::Path{};
    if (!exe_dir.empty())
        for (const fs::Path& c : {exe_dir.parent_path() / "data" / "makehuman", exe_dir / "data" / "makehuman"})
            if (has_data(c)) return c;
    return has_data(source_dir) ? source_dir : fs::Path{};
}

fs::Path default_makehuman_dir() {
    const char* env = std::getenv("GAMUT_MAKEHUMAN_DIR");
    fs::Path source;
#ifdef GAMUT_MAKEHUMAN_SOURCE_DIR
    source = GAMUT_MAKEHUMAN_SOURCE_DIR;
#endif
    return find_makehuman_dir(fs::executable_dir(), env ? env : "", source);
}

Result<CookedModel> import_mhm(const fs::Path& mhm, const fs::Path& makehuman_dir) {
    if (makehuman_dir.empty())
        return make_error(ErrorCode::NotFound, "the MakeHuman character data is not installed (data/makehuman beside the "
                                               "Studio's bin folder, or set GAMUT_MAKEHUMAN_DIR)");
    auto text = fs::read_text(mhm, 4u << 20);
    if (!text) return std::move(text).error();
    auto spec = human::parse_mhm(text.value());
    if (!spec) return std::move(spec).error();
    HumanModelOptions o;
    o.name = mhm.stem().string();
    if (o.name.empty()) o.name = "Human";
    return build_human_model(spec.value(), makehuman_dir, o);
}

math::Color human_skin_color(const human::Phenotype& p) noexcept {
    // Linear RGB averages of MakeHuman's litsphere skin tones.
    constexpr Vec3 kAfrican{0.180f, 0.090f, 0.055f}, kAsian{0.600f, 0.400f, 0.280f}, kCaucasian{0.700f, 0.450f, 0.360f};
    const auto ok = [](float v) { return std::isfinite(v) && v > 0 ? v : 0.0f; };
    const float a = ok(p.african), s = ok(p.asian), c = ok(p.caucasian);
    const float sum = a + s + c;
    const Vec3 rgb = sum > 0 ? (kAfrican * a + kAsian * s + kCaucasian * c) / sum : (kAfrican + kAsian + kCaucasian) / 3.0f;
    return {rgb.x, rgb.y, rgb.z, 1.0f};
}

math::Color human_skin_color(const human::HumanSpec& spec) noexcept {
    const math::Color base = human_skin_color(spec.phenotype);
    const Vec3 rgb = human::apply_complexion({base.r, base.g, base.b}, spec.skin);
    return {rgb.x, rgb.y, rgb.z, 1.0f};
}

Result<CookedModel> build_human_model(const human::HumanSpec& spec, const fs::Path& dir, const HumanModelOptions& options) {
    auto base = human::read_obj(dir / "base.obj");
    if (!base) return std::move(base).error();
    auto mods_text = fs::read_text(dir / "modeling_modifiers.json");
    if (!mods_text) return std::move(mods_text).error();
    auto mods = human::parse_modifiers(mods_text.value());
    if (!mods) return std::move(mods).error();
    human::TargetLibrary library(dir / "targets");
    auto shaped = human::apply_targets(base->positions, library, human::spec_targets(spec, mods.value()));
    if (!shaped) return std::move(shaped).error();
    auto rig = human::read_rig(dir);
    if (!rig) return std::move(rig).error();
    human::RigOptions ro;
    ro.height = options.height;
    auto rigged = human::rig_human(shaped.value(), base.value(), rig.value(), ro);
    if (!rigged) return std::move(rigged).error();
    const human::RiggedHuman& h = rigged.value();

    CookedModel model;
    // Materials: skin, then eyes.
    ModelMaterial skin;
    skin.name = options.name + "_Skin";
    skin.base_color = human_skin_color(spec);
    skin.metallic = 0.0f;
    skin.roughness = 0.55f;
    skin.subsurface_color[0] = 0.32f; // the starter characters' diffuse transmission
    skin.subsurface_color[1] = 0.32f * 0.36f;
    skin.subsurface_color[2] = 0.32f * 0.24f;
    skin.subsurface_skin = true; // curvature- and colour-dependent terminator (ADR-0587)
    model.materials.push_back(skin);

    ModelMesh body;
    body.name = options.name + "_Body";
    const std::vector<std::uint32_t> body_faces = base->faces_in("body");
    std::vector<std::uint32_t> source;
    body.data = polygon_mesh(base.value(), body_faces, h.positions, h.skin_joints, h.skin_weights, &source);
    body.material = 0;
    if (options.face_units) {
        // Faceunits 01 deltas act on the head, which the A-pose leaves in place, so they carry over
        // scaled like the body (rig_human's conversion is a uniform scale plus a ground offset).
        auto units = human::read_face_units(dir);
        if (!units) return std::move(units).error();
        const std::vector<Vec3> n0 = position_normals(base.value(), body_faces, h.positions);
        std::vector<Vec3> moved = h.positions;
        std::vector<std::int32_t> slot(h.positions.size(), -1);
        for (const auto& unit : units.value()) {
            const auto& t = unit.target;
            for (std::size_t k = 0; k < t.index.size(); ++k)
                if (t.index[k] < moved.size()) {
                    moved[t.index[k]] = h.positions[t.index[k]] + t.delta[k] * h.scale;
                    slot[t.index[k]] = static_cast<std::int32_t>(k);
                }
            const std::vector<Vec3> n1 = position_normals(base.value(), body_faces, moved);
            render::MorphTarget m;
            m.name = unit.name;
            for (std::uint32_t v = 0; v < source.size(); ++v) {
                const std::uint32_t p = source[v];
                const Vec3 dp = slot[p] >= 0 ? t.delta[static_cast<std::size_t>(slot[p])] * h.scale : Vec3{};
                const Vec3 dn = unit_or_up(n1[p]) - unit_or_up(n0[p]);
                if (slot[p] < 0 && math::length(dn) < 1e-4f) continue;
                m.vertices.push_back(v);
                m.positions.push_back(dp);
                m.normals.push_back(dn);
            }
            for (auto i : t.index)
                if (i < moved.size()) moved[i] = h.positions[i], slot[i] = -1;
            body.data.morphs.push_back(std::move(m));
        }
        body.data.morph_weights.assign(body.data.morphs.size(), 0.0f);
    }
    model.meshes.push_back(std::move(body));

    if (options.eyes) {
        auto clo_text = human::read_text_maybe_gz(dir / "high-poly.mhclo");
        if (!clo_text) return std::move(clo_text).error();
        auto clo = human::parse_mhclo(clo_text.value());
        if (!clo) return std::move(clo).error();
        auto eye_obj = human::read_obj(dir / "high-poly.obj");
        if (!eye_obj) return std::move(eye_obj).error();
        auto eye_pos = human::fit_proxy(clo.value(), h.positions);
        if (!eye_pos) return std::move(eye_pos).error();
        if (eye_pos->size() != eye_obj->positions.size())
            return make_error(ErrorCode::ParseError, "high-poly eyes: proxy and mesh vertex counts differ");
        // Each eyeball follows its eye joint rigidly (joints 58 and 59 of the Humanoid layout).
        const auto layout = human::humanoid_layout();
        std::uint16_t eye_l = 0, eye_r = 0;
        for (std::size_t j = 0; j < layout.size(); ++j) {
            if (layout[j].first == "Eye.L") eye_l = static_cast<std::uint16_t>(j);
            if (layout[j].first == "Eye.R") eye_r = static_cast<std::uint16_t>(j);
        }
        std::vector<std::array<std::uint16_t, 4>> ej(eye_pos->size());
        std::vector<std::array<float, 4>> ew(eye_pos->size(), {1, 0, 0, 0});
        for (std::size_t i = 0; i < ej.size(); ++i) ej[i] = {(*eye_pos)[i].x > 0 ? eye_l : eye_r, 0, 0, 0};
        ModelMaterial eye;
        eye.name = options.name + "_Eye";
        eye.base_color = {0.80f, 0.78f, 0.75f, 1.0f};
        eye.metallic = 0.0f;
        eye.roughness = 0.25f;
        eye.clearcoat = 1.0f;
        model.materials.push_back(eye);
        ModelMesh eyes;
        eyes.name = options.name + "_Eyes";
        eyes.data = polygon_mesh(eye_obj.value(), all_faces(eye_obj.value()), eye_pos.value(), ej, ew);
        eyes.material = 1;
        model.meshes.push_back(std::move(eyes));
    }

    // Nodes: Rig, body (all meshes, skin 0), Socket.Root, then the joints.
    model.nodes.push_back({.name = "Rig"});
    ModelNode body_node;
    body_node.name = options.name + "_Body";
    body_node.parent = 0;
    for (std::uint32_t m = 0; m < model.meshes.size(); ++m) body_node.meshes.push_back(m);
    body_node.skin = 0;
    model.nodes.push_back(body_node);
    model.nodes.push_back({.name = "Socket.Root", .parent = 0});
    const auto first_joint = static_cast<std::uint32_t>(model.nodes.size());
    ModelSkin sk;
    sk.name = options.name + "_Skeleton";
    for (std::size_t j = 0; j < h.joints.size(); ++j) {
        const auto& jt = h.joints[j];
        ModelNode n;
        n.name = jt.name;
        if (jt.parent < 0) {
            n.parent = 0;
            n.translation = jt.head;
            n.rotation = jt.rest;
        } else {
            const auto& p = h.joints[static_cast<std::size_t>(jt.parent)];
            n.parent = static_cast<std::int32_t>(first_joint) + jt.parent;
            n.rotation = math::normalize(p.rest.conjugate() * jt.rest);
            n.translation = p.rest.conjugate().rotate(jt.head - p.head);
        }
        model.nodes.push_back(n);
        sk.joints.push_back(first_joint + static_cast<std::uint32_t>(j));
        sk.inverse_bind.push_back(math::inverse(math::Mat4::trs(jt.head, jt.rest, {1, 1, 1})));
    }
    model.skins.push_back(std::move(sk));

    // Sockets (docs/CHARACTERS.md#sockets), placed on the bare body.
    std::unordered_map<std::string, std::size_t> J;
    for (std::size_t j = 0; j < h.joints.size(); ++j) J[h.joints[j].name] = j;
    const auto socket = [&](const char* name, const char* joint, Vec3 pos, Quat world = {}) {
        const auto& jt = h.joints[J.at(joint)];
        ModelNode n;
        n.name = name;
        n.parent = static_cast<std::int32_t>(first_joint + J.at(joint));
        n.translation = jt.rest.conjugate().rotate(pos - jt.head);
        n.rotation = math::normalize(jt.rest.conjugate() * world);
        model.nodes.push_back(n);
    };
    const std::vector<std::uint32_t> bv = human::face_vertices(base.value(), base->faces_in("body"));
    const Vec3 head = h.joints[J.at("Head")].head;
    float top = 0;
    for (auto i : bv)
        if (std::abs(h.positions[i].x) < 0.02f) top = std::max(top, h.positions[i].y);
    socket("Socket.Head", "Head", {0, top, head.z});
    const Vec3 eye_mid = (h.joints[J.at("Eye.L")].head + h.joints[J.at("Eye.R")].head) * 0.5f;
    socket("Socket.Face", "Head", eye_mid + Vec3{0, 0, 0.03f});
    const float chest_y = h.joints[J.at("Chest")].head.y + 0.08f;
    float back_z = 1e9f;
    for (auto i : bv) {
        const Vec3 p = h.positions[i];
        if (std::abs(p.y - chest_y) < 0.02f && std::abs(p.x) < 0.05f) back_z = std::min(back_z, p.z);
    }
    if (back_z > 1e8f) back_z = h.joints[J.at("Chest")].head.z - 0.1f;
    socket("Socket.Back", "Chest", {0, chest_y, back_z - 0.02f});
    const Vec3 hips = h.joints[J.at("Hips")].head;
    for (char t : {'L', 'R'}) {
        const float sd = t == 'L' ? 1.0f : -1.0f;
        const std::string sfx = std::string(".") + t;
        const Vec3 wr = h.joints[J.at("Hand" + sfx)].head, m1 = h.joints[J.at("Middle1" + sfx)].head;
        const Vec3 along = math::normalize(m1 - wr);
        // The palm faces the thigh in the A-pose: across the knuckles x along, pointing inward.
        const Vec3 across = h.joints[J.at("Index1" + sfx)].head - h.joints[J.at("Pinky1" + sfx)].head;
        Vec3 palm = math::normalize(math::cross(across, along));
        if (palm.x * sd > 0) palm = -palm;
        palm = math::normalize(palm - along * math::dot(palm, along));
        const Vec3 grip = wr + (m1 - wr) * 0.75f + palm * 0.025f;
        socket(t == 'L' ? "Socket.Hand.L" : "Socket.Hand.R", ("Hand" + sfx).c_str(), grip,
               quat_from_basis(math::cross(along, palm), along, palm));
        float hx = 0.1f;
        for (auto i : bv) {
            const Vec3 p = h.positions[i];
            if (std::abs(p.y - (hips.y - 0.02f)) < 0.015f && std::abs(p.x) < 0.25f) hx = std::max(hx, std::abs(p.x));
        }
        socket(t == 'L' ? "Socket.Hip.L" : "Socket.Hip.R", "Hips", {sd * (hx + 0.01f), hips.y - 0.02f, hips.z});
    }

    // Shared clips, retargeted by joint name.
    if (options.clips_from) {
        const CookedModel& src = *options.clips_from;
        std::unordered_map<std::string, std::uint32_t> mine;
        for (std::uint32_t i = 0; i < model.nodes.size(); ++i) mine.emplace(model.nodes[i].name, i);
        float src_hips = 0;
        for (const auto& n : src.nodes)
            if (n.name == "Hips") src_hips = n.translation.y;
        const float hip_scale = src_hips > 0 ? model.nodes[first_joint].translation.y / src_hips : 1.0f;
        for (const animation::Clip& clip : src.animations) {
            animation::Clip c;
            c.name = clip.name;
            c.duration = clip.duration;
            c.markers = clip.markers;
            c.loop = clip.loop;
            for (const animation::Channel& ch : clip.channels) {
                if (ch.node >= src.nodes.size()) continue;
                if (ch.path == animation::Path::Weights) {
                    // Face clips drive the source's blend shapes; map them onto the face units.
                    const auto& sn = src.nodes[ch.node];
                    if (sn.meshes.empty() || sn.skin < 0 || model.meshes[0].data.morphs.empty()) continue;
                    std::vector<std::string> theirs, ours;
                    for (const auto& mt : src.meshes[sn.meshes[0]].data.morphs) theirs.push_back(mt.name);
                    for (const auto& mt : model.meshes[0].data.morphs) ours.push_back(mt.name);
                    if (theirs.size() != ch.width || ch.width == 0) continue;
                    const auto map = match_shapes(ours, theirs);
                    animation::Channel out = ch;
                    out.node = 1; // the body node
                    out.width = static_cast<std::uint32_t>(ours.size());
                    const std::size_t keys = ch.values.size() / ch.width; // cubic splines carry tangents too
                    out.values.assign(keys * ours.size(), 0.0f);
                    for (std::size_t k = 0; k < keys; ++k)
                        for (std::size_t o = 0; o < ours.size(); ++o)
                            if (map[o] >= 0) out.values[k * ours.size() + o] = ch.values[k * ch.width + static_cast<std::size_t>(map[o])];
                    c.channels.push_back(std::move(out));
                    continue;
                }
                const auto it = mine.find(src.nodes[ch.node].name);
                if (it == mine.end()) continue;
                animation::Channel out = ch;
                out.node = it->second;
                if (ch.path == animation::Path::Translation) {
                    const Vec3 from = src.nodes[ch.node].translation, to = model.nodes[it->second].translation;
                    const bool root = src.nodes[ch.node].name == "Hips";
                    for (std::size_t k = 0; k + 2 < out.values.size(); k += 3) {
                        Vec3 v{out.values[k], out.values[k + 1], out.values[k + 2]};
                        v = root ? v * hip_scale : v - from + to;
                        out.values[k] = v.x;
                        out.values[k + 1] = v.y;
                        out.values[k + 2] = v.z;
                    }
                }
                c.channels.push_back(std::move(out));
            }
            if (!c.channels.empty()) model.animations.push_back(std::move(c));
        }
    }
    if (Status s = validate_model(model); !s) return std::move(s).error();
    return model;
}

} // namespace gamut::assets
