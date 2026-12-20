// SPDX-License-Identifier: Apache-2.0
// Kaggle Kernels provider (ADR-0508). Talks to the Kaggle API's RPC endpoints over HTTPS through
// victus::library::HttpClient (the system curl).
#include "victus/compute/compute.hpp"
#include "victus/core/hash.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <mutex>

#include "victus_worker_embed.hpp" // generated: kVictusWorker[], kVictusWorkerSize

namespace victus::compute {

std::string_view worker_source() noexcept {
    return {reinterpret_cast<const char*>(kVictusWorker), kVictusWorkerSize};
}

namespace {
std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string{};
}

fs::Path kaggle_dir() {
    if (auto d = env("KAGGLE_CONFIG_DIR"); !d.empty()) return d;
#if defined(_WIN32)
    const std::string home = env("USERPROFILE");
#else
    const std::string home = env("HOME");
#endif
    return fs::Path(home) / ".kaggle";
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

// Authorization header value, or "" (an HTTPS proxy may add it). Never logged.
std::string auth_header() {
    if (auto t = trim(env("KAGGLE_API_TOKEN")); !t.empty()) return "Bearer " + t;
    if (auto t = fs::read_text(kaggle_dir() / "access_token", 4096); t && !trim(*t).empty()) return "Bearer " + trim(*t);
    std::string user = env("KAGGLE_USERNAME"), key = env("KAGGLE_KEY");
    if (user.empty() || key.empty())
        if (auto t = fs::read_text(kaggle_dir() / "kaggle.json", 4096); t)
            if (auto v = json::parse(*t); v && v->is_object()) {
                user = (*v)["username"].as_string_or("");
                key = (*v)["key"].as_string_or("");
            }
    if (!user.empty() && !key.empty()) {
        const std::string pair = user + ":" + key;
        return "Basic " + base64_encode(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(pair.data()), pair.size()));
    }
    return {};
}

// "698.656944400s" -> 698.66
double seconds_of(const json::Value& v) {
    const std::string s = v.as_string_or("0s");
    return std::atof(s.c_str());
}

bool safe_output_name(std::string_view n) {
    return !n.empty() && n.size() < 200 && n != "." && n != ".." && n.find_first_of("/\\:") == std::string_view::npos;
}
} // namespace

struct KaggleProvider::Impl {
    HttpTransport& http;
    KaggleOptions options;
    std::mutex mutex;
    std::string username;
    Capabilities caps;
    bool have_caps{false};

    Impl(HttpTransport& h, KaggleOptions o) : http(h), options(std::move(o)) {}

    HttpRequest request(std::string url) const {
        HttpRequest r;
        r.url = std::move(url);
        r.timeout_seconds = 120;
        r.max_bytes = 64ull << 20;
        if (auto a = auth_header(); !a.empty()) r.headers.emplace_back("Authorization", a);
        return r;
    }

    // POST {api_base}/kernels.KernelsApiService/<method>; maps API errors onto ErrorCodes.
    Result<json::Value> rpc(std::string_view method, const json::Value& body) {
        auto r = request(std::format("{}/kernels.KernelsApiService/{}", options.api_base, method));
        auto text = http.post(r, "application/json", json::stringify(body, false));
        if (!text) {
            const std::string& m = text.error().message;
            if (m.find("401") != std::string::npos || m.find("403") != std::string::npos)
                return make_error(ErrorCode::InvalidArgument, "kaggle: not authorised (set KAGGLE_API_TOKEN or ~/.kaggle/access_token)");
            return text.error();
        }
        auto v = json::parse(*text);
        if (!v) return make_error(ErrorCode::NetworkError, "kaggle: unexpected response to " + std::string(method));
        if (const auto* e = v->find("error"); e && e->is_string() && !e->as_string().empty()) {
            const std::string& m = e->as_string();
            const bool busy = m.find("session count") != std::string::npos || m.find("quota") != std::string::npos ||
                              m.find("Quota") != std::string::npos || m.find("rate") != std::string::npos;
            return make_error(busy ? ErrorCode::Pending : ErrorCode::InvalidArgument, "kaggle: " + m);
        }
        return v;
    }

    Result<std::string> user() {
        if (!options.username.empty()) return options.username;
        if (!username.empty()) return username;
        auto text = http.get(request(options.api_base + "/hello"));
        if (!text) return text.error();
        auto v = json::parse(*text);
        if (!v || (*v)["userName"].as_string_or("").empty())
            return make_error(ErrorCode::InvalidArgument, "kaggle: not authorised (set KAGGLE_API_TOKEN or ~/.kaggle/access_token)");
        username = (*v)["userName"].as_string();
        return username;
    }
};

KaggleProvider::KaggleProvider(HttpTransport& http, KaggleOptions options)
    : impl_(std::make_unique<Impl>(http, std::move(options))) {}
KaggleProvider::~KaggleProvider() = default;

Capabilities KaggleProvider::capabilities(bool refresh) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->have_caps && !refresh) return impl_->caps;
    Capabilities c;
    c.provider = "kaggle";
    c.remote = true;
    c.max_concurrent = impl_->options.max_concurrent;
    c.workloads = {"probe", "texture.upscale"};
    auto u = impl_->user();
    if (!u) {
        c.available = false;
        c.reason = u.error().message;
    } else {
        // GPU T4 x2: two 16 GB Tesla T4 (about 15 GB usable each), separate memory. Declared by
        // Kaggle's machine shape; the probe workload reports what a session really has.
        c.gpus = {{"Tesla T4", 15360}, {"Tesla T4", 15360}};
        c.cuda = true;
        c.available = true;
        c.reason = "signed in as " + *u;
        if (auto q = impl_->rpc("GetAcceleratorQuotaStatistics", json::Value{json::Object{}}); q) {
            const json::Value& g = (*q)["gpuQuota"];
            c.quota_seconds_left = std::max(0.0, seconds_of(g["totalTimeAllowed"]) - seconds_of(g["timeUsed"]) - seconds_of(g["timeReserved"]));
            c.quota_resets = (*q)["quotaRefreshTime"].as_string_or("");
        }
    }
    impl_->caps = c;
    impl_->have_caps = true;
    return c;
}

Result<std::string> KaggleProvider::kernel_source(const Job& job, const JobStore& store) const {
    // Only what the worker needs: no local paths, labels or scheduling state leave the machine.
    const json::Value full = to_json(job);
    json::Value manifest{json::Object{}};
    for (const char* k : {"protocol", "id", "workload", "params", "requirements"}) manifest.set(k, full[k]);
    json::Value ins{json::Array{}};
    for (const JobInput& in : job.spec.inputs) {
        json::Value o{json::Object{}};
        o.set("name", in.name);
        o.set("hash", in.hash);
        o.set("size", in.size);
        ins.push(std::move(o));
    }
    manifest.set("inputs", std::move(ins));
    std::string inputs;
    std::uint64_t total = 0;
    for (const JobInput& in : job.spec.inputs) {
        total += in.size;
        if (total > impl_->options.max_inline_bytes)
            return make_error(ErrorCode::LimitExceeded,
                              std::format("kaggle: inputs exceed {} MB (larger jobs need dataset uploads, not implemented yet)",
                                          impl_->options.max_inline_bytes >> 20));
        auto bytes = fs::read_binary(store.inputs_dir(job.id) / in.name, impl_->options.max_inline_bytes);
        if (!bytes) return bytes.error();
        inputs += std::format("    \"{}\": \"{}\",\n", in.name, base64_encode(*bytes));
    }
    const std::string m = json::stringify(manifest, false);
    std::string src = std::format(
        "# VICTUS compute job {} ({}). Generated by victus::compute::KaggleProvider; do not edit.\n"
        "VICTUS_EMBEDDED = True\n"
        "VICTUS_JOB_B64 = \"{}\"\n"
        "VICTUS_INPUTS_B64 = {{\n{}}}\n\n",
        job.id, job.spec.workload,
        base64_encode(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(m.data()), m.size())), inputs);
    src += worker_source();
    src += "\n\nrun_embedded(VICTUS_JOB_B64, VICTUS_INPUTS_B64)\n";
    return src;
}

Result<std::string> KaggleProvider::submit(const Job& job, const JobStore& store) {
    std::lock_guard lock(impl_->mutex);
    auto u = impl_->user();
    if (!u) return u.error();
    auto src = kernel_source(job, store);
    if (!src) return src.error();
    const std::string slug = "victus-job-" + job.id;
    json::Value body{json::Object{}};
    body.set("slug", *u + "/" + slug);
    body.set("newTitle", slug);
    body.set("text", *src);
    body.set("language", "python");
    body.set("kernelType", "script");
    body.set("isPrivate", true);
    body.set("enableGpu", job.spec.requirements.gpu);
    body.set("enableInternet", job.spec.requirements.internet);
    if (job.spec.requirements.gpu) body.set("machineShape", "NvidiaTeslaT4");
    // Caps the GPU time a lost or runaway session can spend.
    body.set("sessionTimeoutSeconds", static_cast<std::uint64_t>(std::max<std::uint32_t>(job.spec.requirements.max_runtime_s, 300)));
    for (const char* k : {"datasetDataSources", "kernelDataSources", "competitionDataSources", "modelDataSources", "categoryIds"})
        body.set(k, json::Value{json::Array{}});
    auto r = impl_->rpc("SaveKernel", body);
    if (!r) return r.error();
    store.append_log(job.id, std::format("kaggle: pushed {} version {}", slug, (*r)["versionNumber"].as_int()));
    impl_->have_caps = false; // quota changes
    return slug;
}

Result<PollResult> KaggleProvider::poll(const Job& job, const JobStore&) {
    std::lock_guard lock(impl_->mutex);
    auto u = impl_->user();
    if (!u) return u.error();
    json::Value body{json::Object{}};
    body.set("userName", *u);
    body.set("kernelSlug", job.remote_ref);
    auto r = impl_->rpc("GetKernelSessionStatus", body);
    if (!r) return r.error();
    const std::string st = (*r)["status"].as_string_or("");
    const std::string msg = (*r)["failureMessage"].as_string_or("");
    if (st == "COMPLETE") return PollResult{JobState::Succeeded, {}, false};
    // ERROR is the session itself failing (worker errors still complete with result.json):
    // lost machines, timeouts, image problems. Retryable for idempotent jobs.
    if (st == "ERROR") return PollResult{JobState::Failed, msg.empty() ? "the Kaggle session failed" : msg, true};
    if (st == "CANCEL_REQUESTED" || st == "CANCEL_ACKNOWLEDGED") return PollResult{JobState::Cancelled, "cancelled on Kaggle", false};
    return PollResult{JobState::Running, st.empty() ? "QUEUED" : st, false};
}

Status KaggleProvider::cancel(const Job& job) {
    // The public API has no supported way to stop a batch session by slug; the session's
    // sessionTimeoutSeconds bounds its cost. We stop tracking it here.
    (void)job;
    return make_error(ErrorCode::Unsupported, "kaggle: sessions cannot be stopped through the API; it ends at its time limit");
}

Status KaggleProvider::fetch(const Job& job, const JobStore& store) {
    std::lock_guard lock(impl_->mutex);
    auto u = impl_->user();
    if (!u) return u.error();
    const fs::Path out = store.outputs_dir(job.id);
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    std::string token;
    std::size_t files = 0;
    for (int page = 0; page < 50; ++page) {
        json::Value body{json::Object{}};
        body.set("userName", *u);
        body.set("kernelSlug", job.remote_ref);
        body.set("pageSize", 100);
        if (!token.empty()) body.set("pageToken", token);
        auto r = impl_->rpc("ListKernelSessionOutput", body);
        if (!r) return r.error();
        if (page == 0)
            if (const auto* log = r->find("log"); log && log->is_string() && !log->as_string().empty())
                (void)fs::write_text_atomic(store.dir(job.id) / "remote_log.json", log->as_string());
        if ((*r)["files"].is_array())
            for (const json::Value& f : (*r)["files"].as_array()) {
                const std::string name = f["fileName"].as_string_or("");
                const std::string url = f["url"].as_string_or("");
                if (!safe_output_name(name)) continue; // nested or odd paths are not ours
                HttpRequest req;
                req.url = url;
                req.max_bytes = 2ull << 30;
                req.timeout_seconds = 1800;
                req.no_proxy = impl_->options.direct_downloads;
                if (url.rfind(impl_->options.api_base.substr(0, impl_->options.api_base.find("/api")), 0) == 0)
                    if (auto a = auth_header(); !a.empty()) req.headers.emplace_back("Authorization", a);
                if (auto st = impl_->http.download(req, out / name); !st)
                    return make_error(ErrorCode::NetworkError, "kaggle: downloading " + name + ": " + st.error().message);
                ++files;
            }
        token = (*r)["nextPageToken"].as_string_or("");
        if (token.empty()) break;
    }
    store.append_log(job.id, std::format("kaggle: downloaded {} output file(s)", files));
    if (files == 0) return make_error(ErrorCode::NetworkError, "kaggle: the session has no output files yet");
    return {};
}

} // namespace victus::compute
