// SPDX-License-Identifier: Apache-2.0
// Remote profiling (ADR-0964): a running Player publishes its rolling frame report
// (profiler::FrameReport: frame-time percentiles, per-scope CPU timings, GPU passes, counters)
// to Studio's Profiler over a reliable transport. Messages are JSON on the reliable channel:
//   server -> viewer  {"type":"hello","version":1,"target":"<name>"} once per connection
//   server -> viewer  {"type":"report","report":{...report_value()...}} every `interval` seconds
//   viewer -> server  {"type":"reset"} clears the server's window (the caller does it on reset())
// Remote inspector (ADR-1069), answered when the server's update() is given the live scene:
//   viewer -> server  {"type":"scene_request"}
//   server -> viewer  {"type":"scene","scene":{...scene_tree_value()...}}
//   viewer -> server  {"type":"entity_request","id":"<uuid>"}
//   server -> viewer  {"type":"entity","entity":{...entity_value()...}}
// Older players ignore the requests, so the link version stays 1.
// Reports larger than the transport's payload limit drop their smallest scopes to fit.
// Password (ADR-1226): when the server has one, the whole link runs inside with_encryption()
// (X25519 handshake, XChaCha20-Poly1305, password checked after the channel is encrypted). The
// server uses a fresh key per process, so the viewer does not pin it: the password is what keeps
// strangers out. A viewer without the right password is disconnected with "wrong password"; a
// viewer that speaks the plain link to an encrypted player times out.
#pragma once
#include "gamut/core/profiler.hpp"
#include "gamut/core/result.hpp"
#include "gamut/net/net.hpp"
#include "gamut/scene/scene.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gamut::net {

inline constexpr std::uint16_t kDefaultProfilePort = 27961;
inline constexpr int kProfileLinkVersion = 1;

// The live scene as {"entities":[{"id","name","parent","components":[...]}...],"total":N,
// "truncated":bool}: hierarchy order (parents before children, "parent" is an index into the
// list or -1), at most `limit` entities, component names from the reflected schemas.
[[nodiscard]] json::Value scene_tree_value(const scene::Scene& scene, std::size_t limit = 4000);
// One entity's reflected components: {"id","name","found":bool,"components":{"<name>":{fields}}}.
[[nodiscard]] json::Value entity_value(const scene::Scene& scene, const Uuid& id);

struct ProfileServerOptions {
    std::uint16_t port{kDefaultProfilePort};
    std::string target;     // shown in Studio, e.g. "MyGame (Linux, Vulkan)"
    double interval{0.5};   // seconds between reports while a viewer is connected
    // Non-empty: encrypt the link and require this password from viewers (ADR-1226). Empty: the
    // GAMUT_PROFILE_PASSWORD environment variable, if set; otherwise the plain, open link.
    std::string password;
};

// GAMUT_PROFILE_PASSWORD, or "" when unset.
[[nodiscard]] std::string profile_password_from_env();

class ProfileServer {
public:
    // Listens on UDP `port`, or uses `transport` (tests: a MemoryNetwork endpoint) when given.
    [[nodiscard]] static Result<std::unique_ptr<ProfileServer>> listen(const ProfileServerOptions& options,
                                                                      std::unique_ptr<Transport> transport = nullptr);
    // Handles connections and, every interval while someone watches, sends make()'s report.
    // `now` is seconds on any monotonic clock. make() is not called without viewers.
    void update(double now, const std::function<profiler::FrameReport()>& make);
    // As above, also answering remote inspector requests from `scene` (ADR-1069; null: ignored).
    void update(double now, const std::function<profiler::FrameReport()>& make, const scene::Scene* scene);
    [[nodiscard]] std::size_t viewers() const noexcept { return viewers_.size(); }
    [[nodiscard]] std::uint64_t reports_sent() const noexcept { return sent_; }
    // True when viewers need the password and the link is encrypted.
    [[nodiscard]] bool encrypted() const noexcept { return transport_ && transport_->encrypted(); }
    // A viewer asked for a fresh window since the last call (the caller resets its profiler).
    [[nodiscard]] bool take_reset_request() noexcept {
        const bool r = reset_requested_;
        reset_requested_ = false;
        return r;
    }

private:
    ProfileServerOptions options_;
    std::unique_ptr<Transport> transport_;
    std::vector<PeerId> viewers_;
    std::vector<TransportEvent> events_;
    double last_sent_{-1e9};
    std::uint64_t sent_{0};
    bool reset_requested_{false};
    std::vector<PeerId> scene_requests_;
    std::vector<std::pair<PeerId, Uuid>> entity_requests_;
};

class ProfileClient {
public:
    // Connects to host:port over UDP, or through `transport` when given (connect("memory", port)).
    // A password (or GAMUT_PROFILE_PASSWORD when `password` is empty) encrypts the link and is sent
    // to a player that requires one (ADR-1226).
    [[nodiscard]] static Result<std::unique_ptr<ProfileClient>> connect(std::string_view host, std::uint16_t port,
                                                                       std::unique_ptr<Transport> transport = nullptr,
                                                                       std::string password = {});
    // True when the link is encrypted (a password was given).
    [[nodiscard]] bool encrypted() const noexcept { return encrypted_; }
    void update(double now);
    [[nodiscard]] bool connected() const noexcept { return connected_; }
    // Why the link closed ("" while connecting or connected).
    [[nodiscard]] const std::string& status() const noexcept { return status_; }
    [[nodiscard]] const std::string& target() const noexcept { return target_; }
    [[nodiscard]] const std::optional<profiler::FrameReport>& latest() const noexcept { return latest_; }
    // Frame times of the reports so far (their last_ms), oldest first, at most 600.
    [[nodiscard]] const std::vector<float>& history() const noexcept { return history_; }
    [[nodiscard]] std::uint64_t reports_received() const noexcept { return received_; }
    void request_reset();
    // Remote inspector (ADR-1069): ask for the live scene tree or one entity's components; the
    // answers replace scene() / entity() when they arrive. False while not connected.
    bool request_scene();
    bool request_entity(const Uuid& id);
    [[nodiscard]] const std::optional<json::Value>& scene() const noexcept { return scene_; }
    [[nodiscard]] const std::optional<json::Value>& entity() const noexcept { return entity_; }
    [[nodiscard]] std::uint64_t scenes_received() const noexcept { return scenes_received_; }
    // The address given to connect(), "host:port".
    [[nodiscard]] const std::string& address() const noexcept { return address_; }

private:
    std::unique_ptr<Transport> transport_;
    std::vector<TransportEvent> events_;
    PeerId server_{0};
    bool connected_{false};
    bool closed_{false};
    bool encrypted_{false};
    bool hello_{false}; // the player's hello arrived (an encrypted player sends none to a plain viewer)
    std::string status_, target_, address_;
    std::optional<profiler::FrameReport> latest_;
    std::vector<float> history_;
    std::uint64_t received_{0};
    std::optional<json::Value> scene_, entity_;
    std::uint64_t scenes_received_{0};
};

} // namespace gamut::net
