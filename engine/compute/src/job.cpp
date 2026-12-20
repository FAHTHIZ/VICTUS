// SPDX-License-Identifier: Apache-2.0
// Job manifests, content hashing and job IDs (ADR-0508).
#include "victus/compute/compute.hpp"

#include <monocypher.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>

namespace victus::compute {
namespace {
std::string to_hex(const std::uint8_t* d, std::size_t n) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s(n * 2, '0');
    for (std::size_t i = 0; i < n; ++i) {
        s[2 * i] = kHex[d[i] >> 4];
        s[2 * i + 1] = kHex[d[i] & 15];
    }
    return s;
}

bool safe_input_name(std::string_view n) {
    if (n.empty() || n == "." || n == ".." || n.size() > 200) return false;
    for (const char c : n)
        if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20 || c == '"') return false;
    return true;
}
} // namespace

std::string blake2b_hex(std::span<const std::uint8_t> bytes) {
    std::uint8_t h[32];
    crypto_blake2b(h, sizeof h, bytes.data(), bytes.size());
    return to_hex(h, sizeof h);
}

std::string blake2b_hex(std::string_view text) {
    return blake2b_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

Result<std::string> hash_file(const fs::Path& path) {
    std::FILE* f = std::fopen(path.string().c_str(), "rb");
    if (!f) return make_error(ErrorCode::NotFound, "compute: cannot read " + path.string());
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, 32);
    std::vector<std::uint8_t> buf(1 << 20);
    std::size_t n = 0;
    while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0) crypto_blake2b_update(&ctx, buf.data(), n);
    const bool err = std::ferror(f) != 0;
    std::fclose(f);
    if (err) return make_error(ErrorCode::IoError, "compute: read error in " + path.string());
    std::uint8_t h[32];
    crypto_blake2b_final(&ctx, h);
    return to_hex(h, sizeof h);
}

const char* to_string(JobState s) noexcept {
    switch (s) {
    case JobState::Queued: return "queued";
    case JobState::Running: return "running";
    case JobState::Succeeded: return "succeeded";
    case JobState::Failed: return "failed";
    case JobState::Cancelled: return "cancelled";
    }
    return "queued";
}

std::optional<JobState> job_state_from(std::string_view s) noexcept {
    for (auto st : {JobState::Queued, JobState::Running, JobState::Succeeded, JobState::Failed, JobState::Cancelled})
        if (s == to_string(st)) return st;
    return std::nullopt;
}

bool is_recoverable(ErrorCode code) noexcept {
    return code == ErrorCode::NetworkError || code == ErrorCode::Pending || code == ErrorCode::Cancelled;
}

Status add_input(JobSpec& spec, const fs::Path& path, std::string name) {
    if (name.empty()) name = path.filename().string();
    if (!safe_input_name(name)) return make_error(ErrorCode::InvalidArgument, "compute: invalid input name '" + name + "'");
    for (const JobInput& in : spec.inputs)
        if (in.name == name) return make_error(ErrorCode::AlreadyExists, "compute: two inputs are named " + name);
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return make_error(ErrorCode::NotFound, "compute: cannot read " + path.string());
    auto h = hash_file(path);
    if (!h) return h.error();
    spec.inputs.push_back({std::move(name), path, std::move(*h), size});
    return {};
}

namespace {
json::Value requirements_json(const Requirements& r) {
    json::Value v{json::Object{}};
    v.set("gpu", r.gpu);
    v.set("min_gpus", r.min_gpus);
    v.set("min_vram_mb", r.min_vram_mb);
    v.set("internet", r.internet);
    v.set("max_runtime_s", r.max_runtime_s);
    return v;
}

json::Value inputs_json(const std::vector<JobInput>& inputs, bool with_source) {
    json::Value a{json::Array{}};
    for (const JobInput& in : inputs) {
        json::Value o{json::Object{}};
        o.set("name", in.name);
        o.set("hash", in.hash);
        o.set("size", in.size);
        if (with_source) o.set("source", in.source.generic_string());
        a.push(std::move(o));
    }
    return a;
}
} // namespace

std::string job_id(const JobSpec& spec) {
    json::Value key{json::Object{}};
    key.set("protocol", kWorkerProtocol);
    key.set("workload", spec.workload);
    key.set("params", spec.params);
    key.set("inputs", inputs_json(spec.inputs, false));
    key.set("requirements", requirements_json(spec.requirements));
    return blake2b_hex(json::stringify(key, false)).substr(0, 24);
}

json::Value to_json(const Job& job) {
    const JobSpec& s = job.spec;
    json::Value v{json::Object{}};
    v.set("protocol", kWorkerProtocol);
    v.set("id", job.id);
    v.set("workload", s.workload);
    v.set("label", s.label);
    v.set("params", s.params);
    v.set("inputs", inputs_json(s.inputs, true));
    v.set("requirements", requirements_json(s.requirements));
    v.set("priority", s.priority);
    v.set("idempotent", s.idempotent);
    v.set("max_attempts", s.max_attempts);
    v.set("provider_request", s.provider);
    v.set("allow_local_fallback", s.allow_local_fallback);
    v.set("state", to_string(job.state));
    v.set("provider", job.provider);
    v.set("remote_ref", job.remote_ref);
    v.set("attempts", job.attempts);
    v.set("error", job.error);
    v.set("recoverable", job.recoverable);
    v.set("created", job.created_unix);
    v.set("updated", job.updated_unix);
    v.set("started", job.started_unix);
    v.set("finished", job.finished_unix);
    v.set("retry_at", job.retry_at_unix);
    json::Value outs{json::Array{}};
    for (const JobOutput& o : job.outputs) {
        json::Value e{json::Object{}};
        e.set("name", o.name);
        e.set("hash", o.hash);
        e.set("size", o.size);
        outs.push(std::move(e));
    }
    v.set("outputs", std::move(outs));
    v.set("metrics", job.metrics);
    return v;
}

Result<Job> job_from_json(const json::Value& v) {
    if (!v.is_object()) return make_error(ErrorCode::ParseError, "compute: job manifest is not an object");
    if (v["protocol"].as_int() != kWorkerProtocol)
        return make_error(ErrorCode::VersionMismatch, std::format("compute: job protocol {} (expected {})", v["protocol"].as_int(), kWorkerProtocol));
    Job j;
    j.id = v["id"].as_string_or("");
    JobSpec& s = j.spec;
    s.workload = v["workload"].as_string_or("");
    s.label = v["label"].as_string_or("");
    s.params = v["params"].is_object() ? v["params"] : json::Value{json::Object{}};
    if (v["inputs"].is_array())
        for (const json::Value& in : v["inputs"].as_array()) {
            JobInput i{in["name"].as_string_or(""), fs::Path(in["source"].as_string_or("")), in["hash"].as_string_or(""),
                       static_cast<std::uint64_t>(in["size"].as_int())};
            if (!safe_input_name(i.name) || i.hash.size() != 64) return make_error(ErrorCode::ParseError, "compute: bad input entry");
            s.inputs.push_back(std::move(i));
        }
    const json::Value& r = v["requirements"];
    s.requirements.gpu = r["gpu"].as_bool();
    s.requirements.min_gpus = static_cast<std::uint32_t>(r["min_gpus"].as_int());
    s.requirements.min_vram_mb = static_cast<std::uint32_t>(r["min_vram_mb"].as_int());
    s.requirements.internet = r["internet"].as_bool();
    s.requirements.max_runtime_s = static_cast<std::uint32_t>(r["max_runtime_s"].as_int(3600));
    s.priority = static_cast<int>(v["priority"].as_int());
    s.idempotent = v["idempotent"].as_bool(true);
    s.max_attempts = static_cast<std::uint32_t>(v["max_attempts"].as_int(3));
    s.provider = v["provider_request"].as_string_or("");
    s.allow_local_fallback = v["allow_local_fallback"].as_bool(true);
    const auto st = job_state_from(v["state"].as_string_or("queued"));
    if (!st) return make_error(ErrorCode::ParseError, "compute: unknown job state");
    j.state = *st;
    j.provider = v["provider"].as_string_or("");
    j.remote_ref = v["remote_ref"].as_string_or("");
    j.attempts = static_cast<std::uint32_t>(v["attempts"].as_int());
    j.error = v["error"].as_string_or("");
    j.recoverable = v["recoverable"].as_bool();
    j.created_unix = v["created"].as_int();
    j.updated_unix = v["updated"].as_int();
    j.started_unix = v["started"].as_int();
    j.finished_unix = v["finished"].as_int();
    j.retry_at_unix = v["retry_at"].as_int();
    if (v["outputs"].is_array())
        for (const json::Value& o : v["outputs"].as_array())
            j.outputs.push_back({o["name"].as_string_or(""), o["hash"].as_string_or(""), static_cast<std::uint64_t>(o["size"].as_int())});
    j.metrics = v["metrics"].is_object() ? v["metrics"] : json::Value{json::Object{}};
    if (j.id.empty() || j.id != job_id(s)) return make_error(ErrorCode::ParseError, "compute: job ID does not match its manifest");
    return j;
}

bool can_run(const Capabilities& caps, const JobSpec& spec, std::string* why) {
    const auto fail = [&](std::string m) {
        if (why) *why = std::move(m);
        return false;
    };
    if (!caps.available) return fail(caps.provider + " is not available: " + caps.reason);
    bool known = false;
    for (const auto& w : caps.workloads) known = known || w == spec.workload;
    if (!known) return fail(caps.provider + " has no '" + spec.workload + "' workload");
    const Requirements& r = spec.requirements;
    if (r.gpu) {
        if (!caps.cuda || caps.gpus.empty()) return fail(caps.provider + " has no CUDA GPU");
        if (caps.gpus.size() < std::max<std::uint32_t>(1, r.min_gpus))
            return fail(std::format("{} has {} GPU(s), the job needs {}", caps.provider, caps.gpus.size(), r.min_gpus));
        for (const GpuInfo& g : caps.gpus)
            if (g.vram_mb && g.vram_mb < r.min_vram_mb) return fail(std::format("{} GPUs have {} MB, the job needs {}", caps.provider, g.vram_mb, r.min_vram_mb));
        if (caps.quota_seconds_left >= 0 && caps.quota_seconds_left < 60) return fail(caps.provider + " GPU quota is used up until " + caps.quota_resets);
    }
    return true;
}

} // namespace victus::compute
