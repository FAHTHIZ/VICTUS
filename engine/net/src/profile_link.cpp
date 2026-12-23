// SPDX-License-Identifier: Apache-2.0
// Remote profiling link (ADR-0964); see profile_link.hpp for the protocol.
#include "gamut/net/profile_link.hpp"

#include "gamut/core/json.hpp"
#include "gamut/core/log.hpp"

#include <algorithm>
#include <format>
#include <span>

namespace gamut::net {

namespace {

std::span<const std::uint8_t> bytes(const std::string& s) { return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}; }

// The report message, dropping the cheapest scopes until it fits `limit` bytes.
std::string report_message(profiler::FrameReport report, std::size_t limit) {
    for (;;) {
        json::Value msg = json::Value::object();
        msg.set("type", "report");
        msg.set("report", profiler::report_value(report));
        std::string text = json::stringify(msg, false);
        if (text.size() <= limit || (report.scopes.empty() && report.gpu_passes.empty() && report.custom.empty())) return text;
        // scopes are sorted by mean time: drop the tail half
        if (!report.scopes.empty()) report.scopes.resize(report.scopes.size() / 2);
        else if (!report.custom.empty()) report.custom.resize(report.custom.size() / 2);
        else report.gpu_passes.resize(report.gpu_passes.size() / 2);
    }
}

} // namespace

Result<std::unique_ptr<ProfileServer>> ProfileServer::listen(const ProfileServerOptions& options, std::unique_ptr<Transport> transport) {
    auto server = std::unique_ptr<ProfileServer>(new ProfileServer());
    server->options_ = options;
    if (!transport) {
        UdpOptions udp;
        udp.port = options.port;
        udp.max_peers = 4;
        auto t = create_udp_transport(udp);
        if (!t) return make_error(t.error().code, std::format("profile server on port {}: {}", options.port, t.error().message));
        transport = std::move(t).value();
    }
    server->transport_ = std::move(transport);
    return server;
}

void ProfileServer::update(double now, const std::function<profiler::FrameReport()>& make) {
    events_.clear();
    transport_->poll(now, events_);
    for (TransportEvent& e : events_) {
        if (e.type == TransportEvent::Type::Connected) {
            viewers_.push_back(e.peer);
            json::Value hello = json::Value::object();
            hello.set("type", "hello");
            hello.set("version", static_cast<double>(kProfileLinkVersion));
            hello.set("target", options_.target);
            transport_->send(e.peer, Channel::Reliable, bytes(json::stringify(hello, false)));
            last_sent_ = -1e9; // the first report goes out right away
            GAMUT_LOG_INFO("profile", "a profiler connected ({} watching)", viewers_.size());
        } else if (e.type == TransportEvent::Type::Disconnected) {
            std::erase(viewers_, e.peer);
        } else if (e.type == TransportEvent::Type::Received) {
            auto v = json::parse(std::string_view(reinterpret_cast<const char*>(e.data.data()), e.data.size()));
            if (v && v->find("type") && v->find("type")->as_string_or("") == "reset") reset_requested_ = true;
        }
    }
    if (viewers_.empty() || !make || now - last_sent_ < options_.interval) return;
    last_sent_ = now;
    const std::string msg = report_message(make(), transport_->max_payload());
    for (const PeerId p : viewers_) transport_->send(p, Channel::Reliable, bytes(msg));
    transport_->poll(now, events_); // flush now rather than a frame later
    ++sent_;
}

Result<std::unique_ptr<ProfileClient>> ProfileClient::connect(std::string_view host, std::uint16_t port, std::unique_ptr<Transport> transport) {
    auto client = std::unique_ptr<ProfileClient>(new ProfileClient());
    if (!transport) {
        auto t = create_udp_transport(UdpOptions{});
        if (!t) return std::move(t).error();
        transport = std::move(t).value();
    }
    auto peer = transport->connect(host, port);
    if (!peer) return std::move(peer).error();
    client->server_ = *peer;
    client->transport_ = std::move(transport);
    client->address_ = std::format("{}:{}", host, port);
    return client;
}

void ProfileClient::update(double now) {
    if (closed_) return;
    events_.clear();
    transport_->poll(now, events_);
    for (TransportEvent& e : events_) {
        if (e.peer != server_) continue;
        if (e.type == TransportEvent::Type::Connected) {
            connected_ = true;
            status_.clear();
        } else if (e.type == TransportEvent::Type::Disconnected) {
            status_ = connected_ ? "the player closed the connection" : "could not reach a player at " + address_;
            if (!e.reason.empty()) status_ += " (" + e.reason + ")";
            connected_ = false;
            closed_ = true;
        } else if (e.type == TransportEvent::Type::Received) {
            auto v = json::parse(std::string_view(reinterpret_cast<const char*>(e.data.data()), e.data.size()));
            if (!v || !v->find("type")) continue;
            const std::string type = v->find("type")->as_string_or("");
            if (type == "hello") {
                if (const json::Value* t = v->find("target")) target_ = t->as_string_or("");
                const json::Value* ver = v->find("version");
                if (ver && static_cast<int>(ver->as_number()) != kProfileLinkVersion)
                    status_ = std::format("the player speaks profile link version {}, Studio {}", static_cast<int>(ver->as_number()),
                                          kProfileLinkVersion);
            } else if (type == "report") {
                if (const json::Value* r = v->find("report")) {
                    latest_ = profiler::report_from_value(*r);
                    history_.push_back(static_cast<float>(latest_->last_ms));
                    if (history_.size() > 600) history_.erase(history_.begin());
                    ++received_;
                }
            }
        }
    }
}

void ProfileClient::request_reset() {
    if (!connected_) return;
    json::Value msg = json::Value::object();
    msg.set("type", "reset");
    transport_->send(server_, Channel::Reliable, bytes(json::stringify(msg, false)));
    history_.clear();
}

} // namespace gamut::net
