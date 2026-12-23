// SPDX-License-Identifier: Apache-2.0
// Tape measurements of a generated body (Humanoit's Measure tab): each circumference slices the
// mesh with a plane, keeps the cross-section loop around the landmark, and takes the perimeter
// of its convex hull, which is what a tape pulled around the body reads.
#include "gamut/anatomy/anatomy.hpp"
#include "measure_internal.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>

namespace gamut::anatomy {

namespace {

struct V3 {
    double x, y, z;
};
V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 add(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 mul(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) {
    const double l = len(a);
    return l > 1e-12 ? mul(a, 1.0 / l) : V3{0, 1, 0};
}
V3 of(math::Vec3 v) { return {v.x, v.y, v.z}; }
V3 lerp(V3 a, V3 b, double t) { return add(a, mul(sub(b, a), t)); }

// Andrew's monotone chain; counter-clockwise, no repeated end point.
std::vector<std::array<double, 2>> convex_hull(std::vector<std::array<double, 2>> p) {
    std::sort(p.begin(), p.end());
    p.erase(std::unique(p.begin(), p.end()), p.end());
    if (p.size() < 3) return p;
    std::vector<std::array<double, 2>> h(2 * p.size());
    std::size_t k = 0;
    const auto turn = [](const auto& a, const auto& b, const auto& c) {
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    };
    for (std::size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && turn(h[k - 2], h[k - 1], p[i]) <= 0) --k;
        h[k++] = p[i];
    }
    for (std::size_t i = p.size() - 1, lower = k + 1; i-- > 0;) {
        while (k >= lower && turn(h[k - 2], h[k - 1], p[i]) <= 0) --k;
        h[k++] = p[i];
    }
    h.resize(k - 1);
    return h;
}

struct Slicer {
    const Body& body;
    std::vector<std::uint32_t> weld; // vertex -> welded id (UV seams split positions)
    std::size_t skin_end;            // indices [0, skin_end) are the skin; eyes and other parts are not measured

    Slicer(const Body& b, std::span<const std::uint32_t> given)
        : body(b), skin_end(b.parts.empty() ? b.indices.size() : std::min(b.indices.size(), std::size_t(b.parts[0].index_count))) {
        // A given weld may cover only the leading (skin) vertices; appended parts weld to themselves.
        if (!given.empty() && given.size() <= b.positions.size()) {
            weld.assign(given.begin(), given.end());
            for (std::uint32_t i = std::uint32_t(given.size()); i < b.positions.size(); ++i) weld.push_back(i);
            return;
        }
        weld.resize(b.positions.size());
        std::unordered_map<std::uint64_t, std::uint32_t> seen;
        seen.reserve(b.positions.size());
        for (std::uint32_t i = 0; i < b.positions.size(); ++i) {
            const auto q = [](float v) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(v * 1e5f)) & 0x1FFFFF); };
            const math::Vec3 p = b.positions[i];
            const std::uint64_t key = q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
            weld[i] = seen.try_emplace(key, i).first->second;
        }
    }

    // Perimeter (metres) of the convex hull of the cross-section loop through the plane
    // (point o, normal n) that encloses `o`; 0 when no loop does.
    // `tris` limits the slice to candidate triangles (first-index offsets); null = all.
    // `proj` (optional) holds dot(position, n) per vertex for this n, computed once per band.
    double girth(V3 o, V3 n, const std::vector<std::uint32_t>* tris = nullptr, const std::vector<double>* proj = nullptr) const {
        n = norm(n);
        const double on = dot(o, n);
        const V3 helper = std::abs(n.y) < 0.9 ? V3{0, 1, 0} : V3{1, 0, 0};
        const V3 u = norm(cross(helper, n)), w = cross(n, u);
        // Each crossing edge is a node; a triangle joins its two crossing edges. Edges are keyed
        // by their welded end points; a stable sort keeps each edge's first occurrence, so the
        // node points are the ones a first-seen hash lookup would make.
        struct Cross {
            std::uint64_t key;
            std::uint32_t a, b;
            double da, db;
        };
        std::vector<Cross> cross;
        std::vector<std::array<std::uint32_t, 2>> links; // per crossing triangle: its two entries in `cross`
        const std::size_t count = tris ? tris->size() : skin_end / 3;
        for (std::size_t c = 0; c < count; ++c) {
            const std::size_t t = tris ? (*tris)[c] : c * 3;
            const std::uint32_t v[3] = {body.indices[t], body.indices[t + 1], body.indices[t + 2]};
            double d[3];
            for (int k = 0; k < 3; ++k) d[k] = proj ? (*proj)[v[k]] - on : dot(sub(of(body.positions[v[k]]), o), n);
            std::uint32_t hit[2];
            int h = 0;
            for (int k = 0; k < 3 && h < 2; ++k) {
                const int k2 = (k + 1) % 3;
                if ((d[k] < 0) != (d[k2] < 0)) {
                    const std::uint32_t wa = weld[v[k]], wb = weld[v[k2]];
                    hit[h++] = std::uint32_t(cross.size());
                    cross.push_back({(std::uint64_t(std::min(wa, wb)) << 32) | std::max(wa, wb), v[k], v[k2], d[k], d[k2]});
                }
            }
            if (h == 2) links.push_back({hit[0], hit[1]});
        }
        std::vector<std::uint32_t> order(cross.size());
        for (std::uint32_t i = 0; i < order.size(); ++i) order[i] = i;
        std::ranges::stable_sort(order, [&](std::uint32_t x, std::uint32_t y) { return cross[x].key < cross[y].key; });
        std::vector<int> node(cross.size()), parent;
        std::vector<std::array<double, 2>> pts;
        for (std::size_t i = 0; i < order.size(); ++i) {
            const Cross& e = cross[order[i]];
            if (i == 0 || e.key != cross[order[i - 1]].key) {
                const double t = e.da / (e.da - e.db);
                const V3 r = sub(lerp(of(body.positions[e.a]), of(body.positions[e.b]), t), o);
                parent.push_back(int(pts.size()));
                pts.push_back({dot(r, u), dot(r, w)});
            }
            node[order[i]] = int(pts.size()) - 1;
        }
        const auto find = [&](int x) {
            while (parent[std::size_t(x)] != x) x = parent[std::size_t(x)] = parent[std::size_t(parent[std::size_t(x)])];
            return x;
        };
        for (const auto& [x, y] : links) {
            const int ra = find(node[x]), rb = find(node[y]);
            if (ra != rb) parent[std::size_t(ra)] = rb;
        }
        if (pts.size() < 3) return 0;
        // Hull of every loop; keep the largest loop that encloses the landmark (the origin).
        // Slices with no enclosing loop (open seams, near misses) return 0 and are skipped.
        std::unordered_map<int, std::vector<std::array<double, 2>>> loops;
        for (int i = 0; i < int(pts.size()); ++i) loops[find(i)].push_back(pts[std::size_t(i)]);
        double best_enclosing = 0;
        for (auto& [_, l] : loops) {
            if (l.size() < 3) continue;
            const std::vector<std::array<double, 2>> hull = convex_hull(l);
            double per = 0;
            bool inside = hull.size() >= 3;
            for (std::size_t i = 0; i < hull.size(); ++i) {
                const auto& a = hull[i];
                const auto& b = hull[(i + 1) % hull.size()];
                per += std::hypot(b[0] - a[0], b[1] - a[1]);
                // Counter-clockwise hull: the origin is inside when it is left of every edge.
                if ((b[0] - a[0]) * (0 - a[1]) - (b[1] - a[1]) * (0 - a[0]) < 0) inside = false;
            }
            if (inside) best_enclosing = std::max(best_enclosing, per);
        }
        return best_enclosing;
    }

    // Joint whose skin weight dominates vertex v.
    [[nodiscard]] int dominant(std::uint32_t v) const {
        if (v >= body.skin_joints.size()) return -1;
        const auto& w = body.skin_weights[v];
        const std::size_t k = std::size_t(std::max_element(w.begin(), w.end()) - w.begin());
        return body.skin_joints[v][k];
    }

    // Largest (or smallest) girth across `steps` planes between a and b, perpendicular to `n`.
    // `limb` (joint indices) keeps only triangles with a vertex skinned mainly to one of them,
    // so a limb's loop cannot merge with the torso where they touch (armpit, groin).
    double extreme(V3 a, V3 b, V3 n, bool largest, int steps = 10, const std::vector<int>* limb = nullptr) const {
        // Only triangles spanning part of the band can cross any of its planes.
        n = norm(n);
        const double da = dot(a, n), db = dot(b, n), lo = std::min(da, db), hi = std::max(da, db);
        std::vector<double> proj(body.positions.size());
        for (std::size_t v = 0; v < proj.size(); ++v) proj[v] = dot(of(body.positions[v]), n);
        std::vector<std::uint32_t> tris;
        tris.reserve(skin_end / 12);
        for (std::size_t t = 0; t + 2 < skin_end; t += 3) {
            const double d0 = proj[body.indices[t]], d1 = proj[body.indices[t + 1]], d2 = proj[body.indices[t + 2]];
            if (!(std::max({d0, d1, d2}) >= lo && std::min({d0, d1, d2}) <= hi)) continue;
            if (limb) {
                bool on = true;
                for (int k = 0; k < 3 && on; ++k)
                    on = std::ranges::find(*limb, dominant(body.indices[t + std::size_t(k)])) != limb->end();
                if (!on) continue;
            }
            tris.push_back(std::uint32_t(t));
        }
        // Bucket the band's triangles by the slices they cross, with girth()'s own predicate
        // (some vertex below the plane, some on or above it), keeping triangle order.
        const V3 gn = norm(n); // the normal girth() uses
        std::vector<double> plane(std::size_t(steps) + 1);
        for (int i = 0; i <= steps; ++i) plane[std::size_t(i)] = dot(lerp(a, b, double(i) / steps), gn);
        std::vector<std::vector<std::uint32_t>> bucket(plane.size());
        for (const std::uint32_t t : tris) {
            const double d0 = proj[body.indices[t]], d1 = proj[body.indices[t + 1]], d2 = proj[body.indices[t + 2]];
            const double mn = std::min({d0, d1, d2}), mx = std::max({d0, d1, d2});
            for (std::size_t i = 0; i < plane.size(); ++i)
                if (mn - plane[i] < 0 && mx - plane[i] >= 0) bucket[i].push_back(t);
        }
        double best = largest ? 0.0 : 1e30;
        for (int i = 0; i <= steps; ++i) {
            const double g = girth(lerp(a, b, double(i) / steps), n, &bucket[std::size_t(i)], &proj);
            if (g <= 0) continue;
            best = largest ? std::max(best, g) : std::min(best, g);
        }
        return best >= 1e29 ? 0.0 : best;
    }
};

} // namespace

Measurements detail::measure_rows(const Body& body, std::uint32_t mask, std::span<const std::uint32_t> weld) {
    Measurements m;
    if (mask & 1u) m.height_cm = body.height_m * 100.0f;
    if (body.positions.empty() || body.joints.empty()) return m;
    const auto want = [&](int row) { return (mask >> row) & 1u; };
    const auto J = [&](std::string_view name) -> V3 {
        for (const Joint& j : body.joints)
            if (j.name == name) return of(j.world_position);
        return {0, 0, 0};
    };
    const Slicer s(body, weld);
    const V3 up{0, 1, 0};
    const V3 hips = J("Hips"), chest = J("Chest"), neck = J("Neck"), head = J("Head");
    const V3 spine_axis{0, 0, (hips.z + chest.z) * 0.5}; // torso loops are centred near x = 0
    const auto on_axis = [&](double y) { return V3{0, y, spine_axis.z}; };
    const double cm = 100.0;

    // Chest girth at its widest between the chest joint and 0.42 of the way to the neck. The band's
    // top must not fall on the nipples (ADR-0646): at 0.45 it met the mean body's nipple line, so the
    // reading jumped by 0.4 cm when a slider moved them across it; above about 0.5 the loop reaches
    // the armpits.
    if (want(1))
        m.chest_cm = float(s.extreme(on_axis(chest.y), on_axis(chest.y + (neck.y - chest.y) * 0.42), up, true) * cm);
    if (want(2)) m.waist_cm = float(s.extreme(on_axis(hips.y + (chest.y - hips.y) * 0.35), on_axis(chest.y), up, false) * cm);
    const V3 leg_l = J("UpperLeg.L");
    if (want(3)) m.hips_cm = float(s.extreme(on_axis(leg_l.y - 0.02), on_axis(hips.y + 0.02), up, true) * cm);
    if (want(4)) m.neck_cm = float(s.extreme(lerp(neck, head, 0.2), lerp(neck, head, 0.8), sub(head, neck), false, 6) * cm);

    const auto joints_of = [&](std::initializer_list<std::string_view> names) {
        std::vector<int> v;
        for (std::size_t i = 0; i < body.joints.size(); ++i)
            for (const std::string_view n : names)
                if (body.joints[i].name == n) v.push_back(int(i));
        return v;
    };
    const std::vector<int> thigh_j = joints_of({"UpperLeg.L", "UpperLegTwist.L"});
    const std::vector<int> shin_j = joints_of({"LowerLeg.L", "Foot.L"});
    const std::vector<int> arm_j = joints_of({"UpperArm.L", "UpperArmTwist.L"});
    const std::vector<int> forearm_j = joints_of({"LowerArm.L", "LowerArmTwist.L", "Hand.L"});
    const V3 knee = J("LowerLeg.L"), ankle = J("Foot.L");
    if (want(8)) m.thigh_cm = float(s.extreme(lerp(leg_l, knee, 0.3), lerp(leg_l, knee, 0.55), sub(knee, leg_l), true, 6, &thigh_j) * cm);
    if (want(9)) m.calf_cm = float(s.extreme(lerp(knee, ankle, 0.15), lerp(knee, ankle, 0.5), sub(ankle, knee), true, 6, &shin_j) * cm);
    if (want(10)) m.ankle_cm = float(s.extreme(lerp(knee, ankle, 0.78), lerp(knee, ankle, 0.95), sub(ankle, knee), false, 6, &shin_j) * cm);

    const V3 shoulder = J("UpperArm.L"), elbow = J("LowerArm.L"), wrist = J("Hand.L");
    if (want(6)) m.upper_arm_cm = float(s.extreme(lerp(shoulder, elbow, 0.3), lerp(shoulder, elbow, 0.7), sub(elbow, shoulder), true, 6, &arm_j) * cm);
    if (want(7)) m.wrist_cm = float(s.extreme(lerp(elbow, wrist, 0.85), lerp(elbow, wrist, 0.97), sub(wrist, elbow), false, 4, &forearm_j) * cm);

    if (want(5)) m.shoulder_width_cm = float(len(sub(J("UpperArm.R"), shoulder)) * cm);
    if (want(11)) m.arm_length_cm = float((len(sub(elbow, shoulder)) + len(sub(wrist, elbow))) * cm);
    if (want(12)) m.inside_leg_cm = float(leg_l.y * cm);
    if (want(13)) m.torso_length_cm = float((neck.y - hips.y) * cm);
    return m;
}

Measurements measure(const Body& body) { return detail::measure_rows(body, detail::kAllMeasurements); }

std::string measurements_csv(const Measurements& m) {
    std::string out = "measurement,cm\n";
    for (const auto& [name, v] : m.rows()) out += std::format("{},{:.1f}\n", name, v);
    return out;
}

std::vector<std::pair<std::string_view, float>> Measurements::rows() const {
    return {{"height", height_cm},
            {"chest", chest_cm},
            {"waist", waist_cm},
            {"hips", hips_cm},
            {"neck", neck_cm},
            {"shoulder_width", shoulder_width_cm},
            {"upper_arm", upper_arm_cm},
            {"wrist", wrist_cm},
            {"thigh", thigh_cm},
            {"calf", calf_cm},
            {"ankle", ankle_cm},
            {"arm_length", arm_length_cm},
            {"inside_leg", inside_leg_cm},
            {"torso_length", torso_length_cm}};
}

} // namespace gamut::anatomy
