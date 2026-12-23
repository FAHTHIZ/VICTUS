// SPDX-License-Identifier: Apache-2.0
// Remote profiling (ADR-0964): a running Player publishes its rolling frame report
// (profiler::FrameReport: frame-time percentiles, per-scope CPU timings, GPU passes, counters)
// to Studio's Profiler over a reliable transport. Messages are JSON on the reliable channel:
//   server -> viewer  {"type":"hello","version":1,"target":"<name>"} once per connection
//   server -> viewer  {"type":"report","report":{...report_value()...}} every `interval` seconds
//   viewer -> server  {"type":"reset"} clears the server's window (the caller does it on reset())
// Reports larger than the transport's payload limit drop their smallest scopes to fit.
#pragma once
#include "gamut/core/profiler.hpp"
#include "gamut/core/result.hpp"
#include "gamut/net/net.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gamut::net {

inline constexpr std::uint16_t kDefaultProfilePort = 27961;
inline constexpr int kProfileLinkVersion = 1;

struct ProfileServerOptions {
    std::uint16_t port{kDefaultProfilePort};
    std::string target;     // shown in Studio, e.g. "MyGame (Linux, Vulkan)"
    double interval{0.5};   // seconds between reports while a viewer is connected
};

class ProfileServer {
public:
    // Listens on UDP `port`, or uses `transport` (tests: a MemoryNetwork endpoint) when given.
    [[nodiscard]] static Result<std::unique_ptr<ProfileServer>> listen(const ProfileServerOptions& options,
                                                                      std::unique_ptr<Transport> transport = nullptr);
    // Handles connections and, every interval while someone watches, sends make()'s report.
    // `now` is seconds on any monotonic clock. make() is not called without viewers.
    void update(double now, const std::function<profiler::FrameReport()>& make);
    [[nodiscard]] std::size_t viewers() const noexcept { return viewers_.size(); }
    [[nodiscard]] std::uint64_t reports_sent() const noexcept { return sent_; }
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
};

class ProfileClient {
public:
    // Connects to host:port over UDP, or through `transport` when given (connect("memory", port)).
    [[nodiscard]] static Result<std::unique_ptr<ProfileClient>> connect(std::string_view host, std::uint16_t port,
                                                                       std::unique_ptr<Transport> transport = nullptr);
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
    // The address given to connect(), "host:port".
    [[nodiscard]] const std::string& address() const noexcept { return address_; }

private:
    std::unique_ptr<Transport> transport_;
    std::vector<TransportEvent> events_;
    PeerId server_{0};
    bool connected_{false};
    bool closed_{false};
    std::string status_, target_, address_;
    std::optional<profiler::FrameReport> latest_;
    std::vector<float> history_;
    std::uint64_t received_{0};
};

} // namespace gamut::net
